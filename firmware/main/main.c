/* SPDX-License-Identifier: GPL-3.0-only */
/* jank: start-up, and the settings' one owner. */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"
#include "board.h"
#include "jank_panic.h"
#include "usb_host_mode.h"

static const char *TAG = "jank";

/* app_main's checks: a failure aborts with "main:<line> <error>", which the crash record keeps (panic_info.c, `diag`): the
 * chip has no console, so this is how a start that fails names its step */
static char s_why[JK_PANIC_MSG];
#define MUST(x) must((x), __LINE__)
/* at most 999: three digits, so the crash text below always fits its 40 bytes; kib999 for bytes as KiB */
static unsigned cap999(size_t v) { return v > 999u ? 999u : (unsigned)v; }
static unsigned kib999(size_t bytes) { return cap999(bytes >> 10); }
static void must(esp_err_t e, int line)
{
    if (e == ESP_OK)
        return;
    if (e == ESP_ERR_NO_MEM)               /* which memory ran out: internal and DMA free / largest block in KiB, ui_start's step */
        snprintf(s_why, sizeof s_why, "main:%u NOMEM u%u I%u/%u D%u/%u", cap999((size_t)line), cap999((size_t)ui_start_step()),
                 kib999(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), kib999(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                 kib999(heap_caps_get_free_size(MALLOC_CAP_DMA)), kib999(heap_caps_get_largest_free_block(MALLOC_CAP_DMA)));
    else
        snprintf(s_why, sizeof s_why, "main:%d %s", line, esp_err_to_name(e));
    esp_system_abort(s_why);
}
static SemaphoreHandle_t s_cfg_lock;
static SemaphoreHandle_t s_set_lock;   /* app_cfg_set and app_cfg_flush: one save at a time, in order */
static struct jk_cfg s_cfg;
static struct jk_nets *s_nets;         /* the saved Wi-Fi networks (s_cfg_lock), in PSRAM (app_nets_alloc) */
static struct jk_nets *s_nets_work;    /* a copy to change or save (s_set_lock) */
static uint8_t s_save_pending;         /* a change made while playing, not saved yet (s_set_lock) */

void app_cfg_get(struct jk_cfg *c)
{
    xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
    *c = s_cfg;
    xSemaphoreGive(s_cfg_lock);
}

struct jk_nets *app_nets_alloc(void)
{
    struct jk_nets *s = heap_caps_malloc(sizeof *s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s)
        jk_nets_init(s);
    return s;
}

const struct jk_nets *app_nets_view(struct jk_nets **view)
{
    if (!*view)
        *view = app_nets_alloc();
    if (*view)
        app_nets_get(*view);
    return *view;
}

void app_nets_get(struct jk_nets *s)
{
    xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
    *s = *s_nets;
    xSemaphoreGive(s_cfg_lock);
}

static void nets_publish(const struct jk_nets *s)
{
    xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
    *s_nets = *s;
    xSemaphoreGive(s_cfg_lock);
}

static void save_nets(void)            /* (s_set_lock) */
{
    esp_err_t e;
    app_nets_get(s_nets_work);
    e = store_save_nets(s_nets_work);
    if (e != ESP_OK)
        ESP_LOGE(TAG, "saved networks not saved: %s", esp_err_to_name(e));
}

/* the settings, and the saved networks with them (the network of ssid / pass is in the list by then: app_cfg_set) */
static void save(const struct jk_cfg *c)
{
    esp_err_t e = store_save(c);
    if (e != ESP_OK)
        ESP_LOGE(TAG, "settings not saved: %s", esp_err_to_name(e));
    save_nets();
}

/* Saved FIRST, then published: a change of USB DEVICE / HOST makes usbrole.c restart as soon as it sees it, and the
 * setting has to be in flash by then. While the session or the MIDI clock plays, the save waits until it stops
 * (app_cfg_flush), unless a restart follows (jk_save_on_change). s_set_lock keeps two setters' saves in order; s_cfg_lock
 * stays short, so app_cfg_get never waits for flash. */
static void cfg_set_locked(const struct jk_cfg *c)   /* (s_set_lock) */
{
    struct jk_cfg old;
    enum jk_save d;
    app_cfg_get(&old);
    app_nets_get(s_nets_work);
    if (jk_nets_take_cfg(s_nets_work, c))        /* `set ssid` / `set pass`: that network is saved (or its new password) */
        nets_publish(s_nets_work);
    d = jk_save_on_change(&s_save_pending, jk_cfg_stored_differs(&old, c), bridge_is_playing(), c->usb != old.usb);
    if (d == JK_SAVE_NOW)
        save(c);
    xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
    s_cfg = *c;
    xSemaphoreGive(s_cfg_lock);
}

void app_cfg_set(const struct jk_cfg *c)
{
    xSemaphoreTake(s_set_lock, portMAX_DELAY);
    cfg_set_locked(c);
    xSemaphoreGive(s_set_lock);
    bridge_apply(c);
    usb_midi_clock(c->usbmidi);
}

int app_nets_forget(const char *ssid)
{
    struct jk_cfg c;
    int changed;
    xSemaphoreTake(s_set_lock, portMAX_DELAY);
    app_nets_get(s_nets_work);
    if (jk_nets_forget(s_nets_work, ssid)) {
        xSemaphoreGive(s_set_lock);
        return -1;
    }
    nets_publish(s_nets_work);
    app_cfg_get(&c);
    changed = jk_cfg_after_forget(&c, s_nets_work);
    if (changed)
        cfg_set_locked(&c);            /* ssid / pass were the forgotten one's: the first saved one now, saved with the list */
    else if (bridge_is_playing())
        s_save_pending = 1;            /* no flash write while playing: app_cfg_flush saves the settings and the list once stopped */
    else
        save_nets();
    xSemaphoreGive(s_set_lock);
    if (changed) {
        bridge_apply(&c);
        usb_midi_clock(c.usbmidi);
    }
    return 0;
}

/* the deferred save, once stopped (the control task, every pass); force: a restart follows, save whatever plays */
void app_cfg_flush(int force)
{
    struct jk_cfg c;
    if (!s_save_pending)               /* (a byte: read without the lock, taken below before it counts) */
        return;
    xSemaphoreTake(s_set_lock, portMAX_DELAY);
    if (jk_save_due(&s_save_pending, force ? 0 : bridge_is_playing())) {
        app_cfg_get(&c);
        save(&c);
    }
    xSemaphoreGive(s_set_lock);
}

/* every esp_restart (the reboot command, MODE switch, USB role, updates, rollback): a deferred save first */
static void flush_at_restart(void) { app_cfg_flush(1); }

void app_reboot(void)
{
    restart_why_default("app_reboot");   /* a caller that knows better said so before */
    esp_restart();
}

void app_bootloader(void)
{
    usb_to_rom_download();
}

/* What this start did to the settings, for `diag` (nvs=): the only two cases in which they are erased by themselves. A flash install
 * (a drive copy, an update over MIDI, esptool's app write) never touches them. */
static const char *s_nvs_note = "ok";

static esp_err_t nvs_up(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        s_nvs_note = e == ESP_ERR_NVS_NO_FREE_PAGES ? "erased:no_free_pages" : "erased:new_version";
        ESP_LOGW(TAG, "NVS erased: %s", esp_err_to_name(e));
        e = nvs_flash_erase();
        if (e == ESP_OK)
            e = nvs_flash_init();
    }
    return e;
}

/* `wipe settings` (the USB control line only): every stored setting erased, then a restart with the defaults. The force option; nothing
 * else erases them but nvs_up's two cases. */
void app_wipe_settings(void)
{
    esp_err_t e = nvs_flash_erase();
    if (e != ESP_OK)
        ESP_LOGE(TAG, "wipe: %s", esp_err_to_name(e));
    app_reboot();
}

/* restarts since power-on and why the last one happened, for `diag` (RTC memory: survives a restart, not power-off) */
#define BOOTS_MAGIC 0x4A424F54u
static RTC_NOINIT_ATTR uint32_t s_boots_magic, s_boots;
static uint32_t s_boots_now;
static esp_reset_reason_t s_reason;

static void count_boot(void)
{
    s_reason = esp_reset_reason();
    if (s_boots_magic != BOOTS_MAGIC || s_reason == ESP_RST_POWERON) {
        s_boots_magic = BOOTS_MAGIC;
        s_boots = 0;
    }
    s_boots_now = ++s_boots;
}

void app_diag(char *out, size_t cap)
{
    static const char *const why[] = {"unknown", "poweron", "ext", "sw", "panic", "int_wdt", "task_wdt", "wdt", "deepsleep",
                                      "brownout", "sdio", "usb", "jtag", "efuse", "pwr_glitch", "cpu_lockup"};
    unsigned r = (unsigned)s_reason;
    const uint8_t *id = esp_app_get_description()->app_elf_sha256;     /* which image runs: its first 4 bytes (scripts/jankwifi.py compares them with the file it sent) */
    snprintf(out, cap, "image=%02x%02x%02x%02x\nboots=%lu\nreset=%s\nlast_restart=%s\nsave_pending=%u\nnvs=%s\n", id[0], id[1], id[2], id[3], (unsigned long)s_boots_now,
             r < sizeof why / sizeof why[0] ? why[r] : "?", restart_why_last(), (unsigned)s_save_pending, s_nvs_note);
    {
        size_t n = strnlen(out, cap);
        if (n < cap)
            board_sense_text(out + n, cap - n);
    }
}

/* The screen's and buttons' tasks. In host mode a failure is a host start that used the memory: kept, and a restart as a device, as the
 * host stack's own steps do (usbrole.c), rather than a crash at every boot. */
static void ui_up(void)
{
    esp_err_t e;
    if (usb_is_host())
        hostdiag_mark(JHD_STEP_UI);
    e = ui_start();
    if (e != ESP_OK && usb_is_host())
        usbrole_host_failed(JHD_STEP_UI, e);
    MUST(e);
}

void app_main(void)
{
    uint8_t efuse[6], mac[6], peer_mac[6];
    restart_why_boot();                  /* what the last restart said (restartwhy.c) */
    board_init();                        /* which board, before any pin is driven (board.c) */
    power_early_init();
    count_boot();
    panic_info_take();
    s_cfg_lock = xSemaphoreCreateMutex();
    s_set_lock = xSemaphoreCreateMutex();
    MUST(s_cfg_lock && s_set_lock ? ESP_OK : ESP_ERR_NO_MEM);
    MUST(esp_register_shutdown_handler(flush_at_restart));
    MUST(nvs_up());
    store_load(&s_cfg);
    s_nets = app_nets_alloc();
    s_nets_work = app_nets_alloc();
    MUST(s_nets && s_nets_work ? ESP_OK : ESP_ERR_NO_MEM);
    store_load_nets(s_nets);
    if (jk_nets_take_cfg(s_nets, &s_cfg))        /* a firmware without the list ran before: its network is the first saved one */
        if (store_save_nets(s_nets) != ESP_OK)
            ESP_LOGE(TAG, "saved networks not saved");   /* (kept in memory; saved with the next settings change) */
    usb_midi_clock(s_cfg.usbmidi);
    MUST(esp_efuse_mac_get_default(efuse));
    jk_mac_from_efuse(efuse, mac);
    memcpy(peer_mac, mac, 6);
    peer_mac[0] ^= 0x04u;                /* (stays unicast, locally administered) */
    MUST(ctl_start());
    MUST(ui_screen_early());  /* the screen's panel on while the radio is still off (the 2.42"'s rule) */
    MUST(bridge_start(&s_cfg, mac, peer_mac));
    ui_up();
    MUST(bridge_start_audio());          /* host mode: the tracker and LINE IN after the UI (bridge.c); device mode: started already */
    ota_validate_start();
}
