/* SPDX-License-Identifier: GPL-3.0-only */
/* The device's own UI on the firmware (uiscreen.h): core/jank_oled.h's screens and buttons fed from the firmware's state,
 * their setters carried out through the control line's own `set` (jk_ctl_line on a copy of the settings, then
 * app_cfg_set: saved at once while stopped, once stopped while playing), so the device, the control line and the
 * control page always agree. Everything runs in the ui task (core 0); the Digitone's page (uis_dn2.c) is made here from the same state.
 *
 * What the firmware has and what it does not (the screens show both the same way):
 *   AUTO BAR, SOURCE, USB, GROUP, NETWORK JANK / CLIENT (a restart), its SSID and passkey, MIDI OUT 1's offset (`offset`),
 *   AUDIO IN (`beat_latency`, not stored: as over the control line), LINK TRANSPORT (IGNORE = `transport auto`, FOLLOW and
 *   FOLLOW+LEAD = `transport link`), LINK tempo and start / stop (`tempo`, `play` / `stop`): the real settings.
 *   BRIGHTNESS, SCREEN OFF: this file's own, stored under "ui1".
 *   LEVEL, LOW CONFIDENCE, THRESHOLD, MIDI OUT 2 and CLK OUT offsets, CLK RATE: stored under "ui1" and shown, nothing in
 *   the firmware uses them yet (no gain stage, no confidence gate, no second UART or CLK output on this branch).
 *   AUDIO mode: the tracker owns the tempo and the transport (bridge_play answers -2): UP / DOWN / YES say TRACKER LEADS,
 *   as the emulator does for the XIAO; NUDGE MS works (AUDIO IN), NUDGE BEAT says TRACKER LEADS (no bar shift yet).
 *   LINK AP, SETUP and the network scan are not in the firmware: picking them says so; the scan list is empty. */
#include "uiscreen.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "esp_mac.h"
#include "app.h"
#include "board.h"
#include "driver/temperature_sensor.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "jank_oled_int.h"
#include "jank_oled_text.h"
#include "jank_prefs.h"
#include "jank_usbrole.h"
#include "nvs.h"
#include "oled.h"
#include "usb_host_mode.h"

void app_reboot(void);

#define FRAME_MS 100u                   /* 10 frames a second; the driver sends the changed pages only */
#define FRAME_MIN_MS 30u                /* a button's frame comes at once, but not more often than this */
#define REBOOT_MS 800u
#define TEMPO_MIN 90                    /* the emulator's tempo range for UP / DOWN */
#define TEMPO_MAX 180
#define METER_EVERY_MS 250u
#define METER_SPAN 12                   /* 3 s of the meter's steps */
#define METER_FLOOR_DB (-120.0)
#define SYS_EVERY_MS 2000u              /* the ABOUT numbers are sampled at most this often */
#define TEMP_MIN_C (-10)                /* the sensor's measuring range */
#define TEMP_MAX_C 80
#define BAR_CONF_FULL 2.0               /* the downbeat estimator's commit level: the line is full here */

static const char *TAG = "uiscreen";

/* the preferences stored apart ("ui1"): the screen's own and the settings nothing uses yet (core/jank_prefs.h) */
static struct jk_prefs s_prefs;
static struct jk_prefs_save s_prefs_save;

static int s_screen;
static uint32_t s_last_frame, s_reboot_at;   /* (no boot logo: the screen starts on its page, the User 2026-12-04) */
static uint8_t s_want_frame, s_reboot, s_boot;
static temperature_sensor_handle_t s_tsens;
static uint8_t s_tsens_ok;
static struct jo_ui s_ui;
static struct jo_input s_in;
static struct jo_ctx s_ctx;
static struct jk_snapshot s_snap;
static struct jk_nets *s_nets_view;    /* the saved networks for s_snap in ctl_set (PSRAM, app_nets_view) */
/* the frame drawn: on the colour screen lcd.c's (9.6 KB, in PSRAM with its frames and ink planes), on an OLED our own 1 KB
 * from the heap once the screen is found (the driver keeps its own copy) */
static uint8_t *s_oled_fb;
#define FRAME_BYTES ((size_t)(BOARD_LCD ? JO_LCD2_FB_BYTES : JO_FB_BYTES))
#define s_fb (BOARD_LCD ? lcd_frame() : s_oled_fb)
static char s_ap_name[JO_SSID_MAX + 1] = "Jank", s_ap_pass[JO_TEXT_MAX + 1] = "";

struct meter_step {
    uint32_t t;
    double db;
};
static struct {
    uint32_t at;
    double bar, lo, hi;
    struct meter_step hist[METER_SPAN];
    int n;
} s_meter = {0, METER_FLOOR_DB, METER_FLOOR_DB, METER_FLOOR_DB, {{0, 0}}, 0};

static void prefs_load(void)
{
    nvs_handle_t h;
    uint8_t b[JK_PREFS_SIZE + 1u];
    size_t n = sizeof b;
    jk_prefs_defaults(&s_prefs);
    if (nvs_open("jank", NVS_READONLY, &h) != ESP_OK)
        return;
    if (nvs_get_blob(h, "ui1", b, &n) == ESP_OK)
        jk_prefs_unpack(&s_prefs, b, n);
    nvs_close(h);
}

static void prefs_save(void)
{
    nvs_handle_t h;
    uint8_t b[JK_PREFS_SIZE];
    esp_err_t e = nvs_open("jank", NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_blob(h, "ui1", b, jk_prefs_pack(&s_prefs, b, sizeof b));
        if (e == ESP_OK)
            e = nvs_commit(h);
        nvs_close(h);
    }
    if (e != ESP_OK)
        ESP_LOGE(TAG, "screen settings not saved: %s", esp_err_to_name(e));
}

static volatile int8_t s_play_req = -1;   /* the user's Start / Stop (bridge_play) the ui task has not stored yet: 1 / 0, -1 none */
static volatile int8_t s_sleep_req = -1;  /* a `set sleep` / `set bright` the ui task has not applied yet: -1 none */
static volatile int16_t s_bright_req = -1;
static volatile int8_t s_lead_req = -1;   /* a `set lead` the ui task has not applied yet: 0 / 1, -1 none */

/* the flash rule of the settings (jank_core.h jk_save_due): not while playing; and once the edits have settled (JK_PREFS_SETTLE_MS) */
static void prefs_step(uint32_t now)
{
    int8_t req = s_lead_req;
    if (req >= 0) {                      /* `set lead` from the control task: applied here, so the ui task alone changes the preferences */
        s_lead_req = -1;
        if (s_prefs.lead != (uint8_t)req) {
            s_prefs.lead = (uint8_t)req;
            jk_prefs_changed(&s_prefs_save, now);
        }
    }
    req = s_play_req;
    if (req >= 0) {                      /* the user's Start / Stop: stored with the other preferences (the gate's and the silence's holds never come here) */
        s_play_req = -1;
        if (s_prefs.started != (uint8_t)req) {
            s_prefs.started = (uint8_t)req;
            jk_prefs_changed(&s_prefs_save, now);
        }
    }
    int8_t sl = s_sleep_req;
    int16_t br = s_bright_req;
    if (sl >= 0) {                       /* `set sleep` / `set bright`: the same preferences the menu writes (s_prefs.sleep / bright; the started bit is kept apart) */
        s_sleep_req = -1;
        if (s_prefs.sleep != (uint8_t)sl) {
            s_prefs.sleep = (uint8_t)sl;
            jk_prefs_changed(&s_prefs_save, now);
        }
    }
    if (br >= 0) {
        s_bright_req = -1;
        if (s_prefs.bright != (uint8_t)br) {
            s_prefs.bright = (uint8_t)br;
            jk_prefs_changed(&s_prefs_save, now);
        }
    }
    if (jk_prefs_due(&s_prefs_save, now, bridge_is_playing(), 0))
        prefs_save();
}

/* every esp_restart: a preference still waiting goes out first (the settings' own flush is in main.c) */
static void prefs_flush_at_restart(void)
{
    if (jk_prefs_due(&s_prefs_save, bridge_ms(), 0, 1))
        prefs_save();
}

/* a setting through the control line's `set`: 0 changed (and published, saved by the usual rule) */
static int ctl_set(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int ctl_set(const char *fmt, ...)
{
    char line[96], out[64];
    struct jk_cfg cfg;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    app_cfg_get(&cfg);
    s_snap.nets = app_nets_view(&s_nets_view);   /* (`set ssid` refuses an 11th network) */
    if (jk_ctl_line(line, &cfg, &s_snap, bridge_ms(), out, sizeof out) != JK_CTL_CFG_CHANGED) {
        ESP_LOGW(TAG, "%s: %s", line, out);
        return -1;
    }
    app_cfg_set(&cfg);
    return 0;
}

/* the input meter as the emulator's: a step every 250 ms, the bar easing toward the level, the min / max lines toward
 * the extremes of the last 3 s */
static void meter_step(uint32_t now, int audio, double level_db)
{
    double dt, db, lo, hi;
    if (s_meter.at && now - s_meter.at < METER_EVERY_MS)
        return;
    dt = s_meter.at ? (now - s_meter.at) / 1000.0 : 1e9;
    s_meter.at = now;
    db = audio ? fmin(0.0, level_db + s_prefs.gain) : METER_FLOOR_DB;
    if (s_meter.n == METER_SPAN)
        memmove(s_meter.hist, s_meter.hist + 1, (METER_SPAN - 1) * sizeof s_meter.hist[0]);
    else
        s_meter.n++;
    s_meter.hist[s_meter.n - 1] = (struct meter_step){now, db};
    lo = hi = db;
    for (int i = 0; i < s_meter.n; i++) {
        lo = fmin(lo, s_meter.hist[i].db);
        hi = fmax(hi, s_meter.hist[i].db);
    }
    s_meter.bar += (db - s_meter.bar) * (1.0 - exp(-dt / 0.6));
    s_meter.lo += (lo - s_meter.lo) * (1.0 - exp(-dt / 0.5));
    s_meter.hi += (hi - s_meter.hi) * (1.0 - exp(-dt / 0.5));
}

static void ip_text(uint32_t ip, char *out, size_t cap)
{
    snprintf(out, cap, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255u), (unsigned)(ip >> 8 & 255u), (unsigned)(ip & 255u));
}

/* MODE JANK's air over the last 10 s window of the peers' frames (jank_core.h jk_win_summary) */
static void air_ctx(struct jo_ctx *c, uint32_t now)
{
    struct jk_airsum a;
    jk_win_summary(&s_snap.b.win, now, &a);
    c->has_air_lost = a.lost_pct >= 0;
    c->air_lost = a.lost_pct;
    c->has_air_retry = a.retry_pct >= 0;
    c->air_retry = a.retry_pct;
    c->rssi_min = a.rssi_min;
    c->rssi_max = a.rssi_max;
}

static void net_ctx(struct jo_ctx *c, const struct jk_cfg *cfg, uint32_t now)
{
    struct jo_net *n = &c->net;
    int rssi = cfg->wifi_on ? (s_snap.wifi_up ? s_snap.wifi_rssi : 0) : jk_best_rssi(&s_snap.b, now);
    c->has_rssi = 1;                    /* 0: none heard (jank: the best peer's, Wi-Fi client: the router's) */
    c->rssi = rssi;
    n->mode = cfg->wifi_on ? JO_NET_CLIENT : JO_NET_JANK;
    n->prev = n->mode;
    n->jank_known = 1;
    n->jank_on = cfg->jank_on != 0;
    n->usbnet_off = cfg->usbnet == 0;           /* USB ETH: the switch, and what the card does (the RESTART state says a change is not applied yet) */
    n->usbnet_state = s_snap.usbnet_state == JK_USBNET_UP ? JO_USBNET_UP : s_snap.usbnet_state == JK_USBNET_HOST ? JO_USBNET_HOST
                      : s_snap.usbnet_state == JK_USBNET_RESTART ? JO_USBNET_RESTART : JO_USBNET_WAITING;
    if (s_snap.usbnet_state == JK_USBNET_UP && s_snap.link_ip)
        ip_text(s_snap.link_ip, n->usbnet_ip, sizeof n->usbnet_ip);
    else
        n->usbnet_ip[0] = 0;
    n->jank_wait = s_snap.jank_wait;
    n->lock_ch = s_snap.lock_ch;
    n->group = cfg->group;
    snprintf(n->ssid, sizeof n->ssid, "%s", cfg->ssid);
    snprintf(n->pass, sizeof n->pass, "%s", cfg->pass);
    snprintf(n->appass, sizeof n->appass, "%s", s_ap_pass);
    snprintf(n->ap_name, sizeof n->ap_name, "%s", s_ap_name);
    snprintf(n->status, sizeof n->status, "%s", !cfg->ssid[0] ? "NO NETWORK" : s_snap.wifi_up && s_snap.wifi_ip ? "CONNECTED" : "CONNECTING");
    if (s_snap.wifi_ip)
        ip_text(s_snap.wifi_ip, n->ip, sizeof n->ip);
    else
        snprintf(n->ip, sizeof n->ip, "-");
    n->ap_clients = 0;
    n->nscan = 0;                       /* no scan for networks in the firmware yet */
    n->setup_name[0] = 0;
    c->wifi = rssi == 0 ? JO_WIFI_NONE : rssi < -75 ? JO_WIFI_WEAK : JO_WIFI_GOOD;
    c->has_wifiq = cfg->jank_on != 0 && !(cfg->wifi_on && !s_snap.wifi_up);   /* (JANK waits for the router: no air to count) */   /* MODE JANK's air: its signal at 1 Mbit/s; no retry / lost counts kept */
    c->wifiq = (struct jo_wifiq){rssi, 1000.0, 0, 0, 0};
    c->group_peers = (int)jk_peers_heard(&s_snap.b, now);
    air_ctx(c, now);
}

/* ---- the ABOUT screen's system numbers: sampled at most every SYS_EVERY_MS in the ui task (never on the beat, MIDI clock or audio path) ---- */
struct sys {
    int temp_c, heap_kb, psram_kb, heap_min_kb, uptime_s, flash_kb, app_used_kb, app_kb;
    int clk_late_us, ui_loop_us, beat_loop_us;
};
static struct sys s_sys = {JO_TEMP_UNKNOWN, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
static uint32_t s_ui_step_max_us;                /* the longest uis_step since boot */

static const char *reset_name(void)
{
    static const char *const why[] = {"UNKNOWN", "POWERON", "EXT", "SW", "PANIC", "INT WDT", "TASK WDT", "WDT", "DEEPSLEEP",
                                      "BROWNOUT", "SDIO", "USB", "JTAG", "EFUSE", "PWR GLITCH", "CPU LOCKUP"};
    unsigned r = (unsigned)esp_reset_reason();
    return r < sizeof why / sizeof why[0] ? why[r] : "?";
}

/* the size of the running app's image in its partition (header, segments, checksum, hash), read once: -1 when it does not parse */
static int app_used_kb(const esp_partition_t *p)
{
    uint8_t h[24];
    uint32_t ofs = sizeof h, seg[2];
    if (esp_partition_read(p, 0, h, sizeof h) != ESP_OK || h[0] != 0xE9 || h[1] > 16)
        return -1;
    for (int i = 0; i < h[1]; i++) {
        if (ofs + sizeof seg > p->size || esp_partition_read(p, ofs, seg, sizeof seg) != ESP_OK)
            return -1;
        ofs += (uint32_t)sizeof seg + seg[1];
    }
    ofs = (ofs + 1u + 15u) & ~15u;
    if (h[23])
        ofs += 32u;
    return ofs <= p->size ? (int)((ofs + 1023u) / 1024u) : -1;
}

static void sys_once(void)
{
    uint32_t flash = 0;
    const esp_partition_t *run = esp_ota_get_running_partition();
    temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(TEMP_MIN_C, TEMP_MAX_C);
    if (temperature_sensor_install(&cfg, &s_tsens) == ESP_OK && temperature_sensor_enable(s_tsens) == ESP_OK)
        s_tsens_ok = 1;
    else
        ESP_LOGW(TAG, "chip temperature sensor not available");
    if (esp_flash_get_size(NULL, &flash) == ESP_OK)
        s_sys.flash_kb = (int)(flash / 1024u);
    if (run) {
        s_sys.app_kb = (int)(run->size / 1024u);
        s_sys.app_used_kb = app_used_kb(run);
    }
}

static void sys_sample(uint32_t now)
{
    static uint8_t once;
    static uint32_t at;
    float v;
    if (!once) {
        once = 1;
        sys_once();
    } else if (now - at < SYS_EVERY_MS)
        return;
    at = now;
    if (s_tsens_ok)
        s_sys.temp_c = temperature_sensor_get_celsius(s_tsens, &v) == ESP_OK ? (int)lroundf(v) : JO_TEMP_UNKNOWN;
    s_sys.heap_kb = (int)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024u);
    s_sys.psram_kb = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) ? (int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024u) : -1;
    s_sys.heap_min_kb = (int)(esp_get_minimum_free_heap_size() / 1024u);
    s_sys.uptime_s = (int)(esp_timer_get_time() / 1000000);
    s_sys.clk_late_us = (int)midi_late_max_us();
    s_sys.ui_loop_us = (int)s_ui_step_max_us;
    s_sys.beat_loop_us = (int)beat_loop_max_us();
}

/* the sampler's numbers for the control line's `about` (ctl.c, the control task): the same values the ABOUT screen shows, no second sampling */
void uis_sys(struct jk_sys *out)
{
    *out = (struct jk_sys){1, s_sys.temp_c, s_sys.heap_kb, s_sys.psram_kb, s_sys.heap_min_kb, s_sys.uptime_s, s_sys.flash_kb, s_sys.app_used_kb,
                           s_sys.app_kb, s_sys.clk_late_us, s_sys.ui_loop_us, s_sys.beat_loop_us, "", panic_info_brief()};
    snprintf(out->reset, sizeof out->reset, "%s", reset_name());
}

/* the sampler's own step, called every loop by the ui task whether or not it keeps a screen's state (UI_STATE in ui.c is false on the plain
 * XIAO, where uis_step never runs: the control line's `about` would answer all unknowns). Rate-limited inside; the same task as build_ctx's call */
void uis_sys_step(uint32_t now)
{
    sys_sample(now);
    linein_cell_step(now);               /* (lcd2: the cell by a oneshot read, every few seconds; elsewhere nothing) */
    prefs_step(now);                     /* (where uis_step never runs, a control line change is saved here, by the same 400 ms rule) */
}

/* FOLLOW+LEAD (1) or FOLLOW (0), the menu's own preference (s_prefs.lead, the 'ui1' blob): the control line's `get lead=` / `set lead` (control task) */
int uis_lead_get(void)
{
    int8_t req = s_lead_req;
    return req >= 0 ? req : s_prefs.lead;
}

void uis_lead_set(int on) { s_lead_req = on ? 1 : 0; }

int uis_sleep_get(void)
{
    int8_t req = s_sleep_req;
    return req >= 0 ? req : s_prefs.sleep;
}

int uis_bright_get(void)
{
    int16_t req = s_bright_req;
    return req >= 0 ? req : s_prefs.bright;
}

void uis_sleep_set(int v) { s_sleep_req = (int8_t)v; }
void uis_bright_set(int v) { s_bright_req = (int16_t)v; }

/* the Digitone's keys as the buttons are (uis_dn2.c brings them from the USB client task); a key also brings the UI out of SCREEN OFF first, so its press is not
 * spent on waking a screen the Digitone does not show */
static void dn2_keys_in(uint32_t now)
{
    enum jo_btn b;
    int down;
    while (uis_dn2_next_key(&b, &down)) {
        if (down)
            s_in.last_input = now;
        uis_button(b, down, now);
    }
}

/* the user's last Start (1) / Stop (0) of the outputs: read once at boot (bridge_start), written by every user press (bridge_play) */
int uis_started_get(void) { return s_prefs.started; }
void uis_started_set(int on) { s_play_req = on ? 1 : 0; }

static const struct jo_ctx *build_ctx(void *user, uint32_t now)
{
    struct jo_ctx *c = &s_ctx;
    struct jk_cfg cfg;
    const struct jk_beat *b = &s_snap.beat;
    int audio;
    (void)user;
    app_cfg_get(&cfg);
    bridge_snapshot(&s_snap);
    usbrole_snapshot(&s_snap.usb);
    audio = b->on && b->audio;
    meter_step(now, audio, b->level_db);
    memset(c, 0, sizeof *c);
    c->link = !audio;
    c->line_in = (uint8_t)audio;
    c->has_bpm = b->bpm_x100 > 0;
    c->bpm = b->bpm_x100 / 100.0;
    c->has_link_bpm = s_snap.mpb > 0;
    c->link_bpm = s_snap.mpb > 0 ? (double)((6000000000ull + (uint64_t)s_snap.mpb / 2u) / (uint32_t)s_snap.mpb) / 100.0 : 0.0;
    c->conf = audio ? b->conf_pct / 100.0 : 0.0;
    c->layout_lcd2 = BOARD_LCD || !s_screen;   /* a unit with no screen of its own: the colour layout's menus, all of jank's items (owner 2026-11-26, for the Digitone's page) */
    c->text_view = (uint8_t)uis_dn2_is_open();   /* the Digitone shows this state too: ABOUT pages by 6 rows */
    c->conf_unknown = !audio;
    c->has_peak = (uint8_t)audio;       /* the input's peak over the last second, as the input gives it (no LEVEL offset) */
    c->peak_db = b->peak_db;
    c->silent = audio ? b->silent : 0;
    c->gated = audio ? b->gated : 0;
    c->conf_hold = audio ? b->conf_hold : 0;
    c->conf_graded = audio ? b->conf_graded : 0;                                  /* the shown value is graded: the gate's own is what COAST, the colour and the LED judge */
    c->conf_gate = c->conf_graded ? b->conf_gate_pct / 100.0 : c->conf;
    c->fold_exp = audio ? b->fold_exp : 0;
    c->usb_midi = cfg.usbmidi ? 0 : 1;                                              /* ON, OFF */
    c->th = s_prefs.th;
    c->pause_db = cfg.pause_db;         /* PAUSE LEVEL: the INPUT bar's notch */
    c->gain = s_prefs.gain;
    c->conf_stop = s_prefs.conf_stop;
    c->level_db = s_meter.bar;
    c->level_min = s_meter.lo;
    c->level_max = s_meter.hi;
    c->armed = s_snap.armed;
    c->running = s_snap.playing && !s_snap.armed;
    c->held = s_snap.hold;
    c->tracker_leads = (uint8_t)audio;
    c->no_beat_nudge = 1;
    if (c->running && s_snap.mpb > 0) {
        int64_t beat = s_snap.beat_ub >= 0 ? s_snap.beat_ub / 1000000 : -((-s_snap.beat_ub + 999999) / 1000000);
        int64_t q = cfg.quantum ? cfg.quantum : 4;
        c->has_beat = 1;
        c->beat_n = (int)(((beat % q) + q) % q);
    }
    c->peers = (int)s_snap.link_peers;
    c->usb = (uint8_t)(s_snap.usb_up || s_snap.usb.vbus);
    c->fitted = s_snap.batt_pct >= 0;
    c->batt = s_snap.batt_pct >= 0 ? s_snap.batt_pct : 0;
    sys_sample(now);
    c->version = JK_VERSION;
    c->reset = reset_name();
    c->panic = panic_info_brief();
    c->temp_c = s_sys.temp_c;
    c->cpu_pct = jk_cpu_pct(b->core0_idle_x10);     /* core 0 (the beat, UI and radio core): what its idle task leaves, as beat.c measures it */
    c->cpu1_pct = jk_cpu1_pct(b->core1_busy_x10, b->core1_ok);   /* core 1: the MIDI clock interrupt's share (midi.c) */
    c->heap_kb = s_sys.heap_kb;
    c->psram_kb = s_sys.psram_kb;
    c->heap_min_kb = s_sys.heap_min_kb;
    c->uptime_s = s_sys.uptime_s;
    c->flash_kb = s_sys.flash_kb;
    c->app_used_kb = s_sys.app_used_kb;
    c->app_kb = s_sys.app_kb;
    c->clk_late_us = s_sys.clk_late_us;
    c->ui_loop_us = s_sys.ui_loop_us;
    c->beat_loop_us = s_sys.beat_loop_us;
    c->lt_mode = cfg.transport == JK_TRANSPORT_AUTO ? 0 : s_prefs.lead ? 2 : 1;
    c->in_src = cfg.source;
    c->usb_role = cfg.usb;
    c->auto_bar = cfg.autobar;
    c->has_bar = (uint8_t)audio;
    c->bar_state = b->bar & 3u;
    c->bar_conf = jo_clampd(b->bar_lead_x100 / 100.0 / BAR_CONF_FULL, 0.0, 1.0);
    c->in_off = jo_clampi(cfg.beat_latency_ms, -100, 100);
    c->offs[0] = jo_iround(cfg.offset_10us / 100.0);
    c->offs[1] = s_prefs.out1;
    c->offs[2] = s_prefs.out2;
    c->rate = s_prefs.rate;
    c->bright = s_prefs.bright;
    c->sleep = s_prefs.sleep;
    c->boot = s_boot;
    net_ctx(c, &cfg, now);
    return c;
}

static int tempo_step(void *user, int d, double *bpm)
{
    const struct jo_ctx *c = build_ctx(user, bridge_ms());
    int v;
    if (!c->has_link_bpm)
        return -1;
    v = jo_clampi(jo_iround(c->link_bpm) + d, TEMPO_MIN, TEMPO_MAX);
    if (bridge_tempo((int32_t)((60000000 + v / 2) / v)) != 0)
        return -1;
    *bpm = v;
    return 0;
}

static void say(const char *title, const char *value) { jo_show_overlay(&s_ui, bridge_ms(), title, value); }

/* the WI-FI and JANK switches: independent (both on = the group on the router's channel, docs/netsplit.md); the radio is set up at start-up, so a change
 * is a restart. No network saved: WI-FI cannot be turned on. Turning the last one off turns the other on (jk_cfg_set_wifi / set_jank) */
static void set_switch(int is_wifi, int on)
{
    struct jk_cfg cfg;
    app_cfg_get(&cfg);
    if ((is_wifi ? cfg.wifi_on : cfg.jank_on) == (on != 0))
        return;
    if (is_wifi && on && !cfg.ssid[0]) {
        say("WI-FI", "NO SSID");
        return;
    }
    if (ctl_set("set %s %s", is_wifi ? "wifi" : "jank", on ? "on" : "off") == 0) {
        say(is_wifi ? (on ? "WI-FI ON" : "WI-FI OFF") : (on ? "JANK ON" : "JANK OFF"), "RESTART");
        s_reboot = 1;
        s_reboot_at = bridge_ms() + REBOOT_MS;
    }
}

/* the USB ETH switch: the network card is in the USB description, so a change is a restart (the computer sees the unit leave and come back) */
static void set_usbnet(int on)
{
    struct jk_cfg cfg;
    app_cfg_get(&cfg);
    if ((cfg.usbnet != 0) == (on != 0))
        return;
    if (ctl_set("set usbnet %s", on ? "on" : "off") == 0) {
        say(on ? "USB ETH ON" : "USB ETH OFF", "RESTART");
        s_reboot = 1;
        s_reboot_at = bridge_ms() + REBOOT_MS;
    }
}

/* the WI-FI row: 0 OFF, 1 ROUTER (a client of the saved network); own network and SETUP are not in this firmware */
static void set_network(int v)
{
    if (v >= JO_NET_AP) {
        say(v == JO_NET_AP ? "AP AUTO" : "SETUP", "NOT YET");
        return;
    }
    set_switch(1, v == JO_NET_CLIENT);
}

static void set_field(void *user, enum jo_field f, int v)
{
    static const char *const SRC[] = {"auto", "line", "usb", "link"};
    static const char *const AUTOBAR[] = {"off", "start", "always"};
    (void)user;
    switch (f) {
    case JO_F_NETMODE: set_network(v); break;
    case JO_F_JANK: set_switch(0, v); break;
    case JO_F_USBNET: set_usbnet(v); break;
    case JO_F_INOFF: ctl_set("set beat_latency %d", v); break;
    case JO_F_OUT0: ctl_set("set offset %d", v); break;
    case JO_F_LTMODE:                   /* IGNORE: transport auto; FOLLOW / FOLLOW+LEAD: transport link, and the lead kept here */
        ctl_set("set transport %s", v == 0 ? "auto" : "link");
        if (v) {
            s_prefs.lead = v == 2;
            jk_prefs_changed(&s_prefs_save, bridge_ms());
        }
        break;
    case JO_F_GROUP: ctl_set("set group %d", v + 1); break;
    case JO_F_INSRC: ctl_set("set source %s", v >= 0 && v < 4 ? SRC[v] : "auto"); break;
    case JO_F_USBROLE: ctl_set("set usb %s", v ? "host" : "device"); break;
    case JO_F_AUTOBAR: ctl_set("set autobar %s", v >= 0 && v < 3 ? AUTOBAR[v] : "off"); break;
    case JO_F_USBMIDI: ctl_set("set usbmidi %s", v ? "off" : "on"); break;
    case JO_F_PAUSE: ctl_set("set pause_db %d", v); break;
    default:
        if (jk_prefs_set_field(&s_prefs, f, v)) {
            jk_prefs_changed(&s_prefs_save, bridge_ms());
            midi_set_clk_rate(s_prefs.rate);
        }
        break;
    }
}

static void set_text(void *user, enum jo_field f, const char *t)
{
    (void)user;
    if (f == JO_F_SSID)
        ctl_set("set ssid %s", t);
    else if (f == JO_F_PASS) {
        if (!t[0] ? ctl_set("set pass") : ctl_set("set pass %s", t))
            say("PASSKEY", "8+ CHARS");
    } else if (f == JO_F_APPASS)
        snprintf(s_ap_pass, sizeof s_ap_pass, "%s", t);
    else if (f == JO_F_APNAME)
        snprintf(s_ap_name, sizeof s_ap_name, "%s", t);
}

static void set_hold(void *user, int on)
{
    (void)user;
    (void)on;                           /* AUDIO mode: the tracker leads (never reached: tracker_leads) */
}

static void link_start_stop(void *user, int on)
{
    (void)user;
    if (bridge_play(on) == -1)
        say("LINK", "NO SESSION");
}

static const struct jo_ops OPS = {NULL, tempo_step, set_field, set_text, set_hold, link_start_stop, NULL};
static const struct jo_host HOST = {&OPS, build_ctx};

uint8_t uis_contrast(void) { return (uint8_t)((s_prefs.bright * 255u + 50u) / 100u); }

void uis_init(void)
{
    uis_dn2_init();
    {
        uint8_t mac[6] = {0};
        if (esp_efuse_mac_get_default(mac) == ESP_OK)      /* the AP name field starts as this unit's own, "Jank-6DE0" (usb.c's name) */
            snprintf(s_ap_name, sizeof s_ap_name, "Jank-%02X%02X", mac[4], mac[5]);
    }
    prefs_load();
    midi_set_clk_rate(s_prefs.rate);
    esp_register_shutdown_handler(prefs_flush_at_restart);
}

int uis_open_screen(void)
{
    s_screen = oled_open(uis_contrast());
    if (s_screen && !BOARD_LCD && !(s_oled_fb = heap_caps_calloc(1, JO_FB_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))) {
        ESP_LOGE(TAG, "no RAM for the frame: no screen");
        s_screen = 0;
    }
    return s_screen;
}

void uis_start(uint32_t now)
{
    jo_ui_init(&s_ui);
    jo_input_init(&s_in, now);
    s_want_frame = 1;
}

int uis_has_screen(void) { return s_screen; }

/* the mailbox from other tasks (the USB host task's Launchpad messages): one slot, the newest wins */
#define MSG_MAX 24
static char s_msg[MSG_MAX];
static uint8_t s_msg_ready;
static portMUX_TYPE s_msg_mux = portMUX_INITIALIZER_UNLOCKED;

void uis_message(const char *text)
{
    if (!s_screen || !text)
        return;
    portENTER_CRITICAL(&s_msg_mux);
    strncpy(s_msg, text, MSG_MAX - 1);
    s_msg[MSG_MAX - 1] = 0;
    s_msg_ready = 1;
    portEXIT_CRITICAL(&s_msg_mux);
}

/* the ui task: a posted message becomes the overlay box */
static void show_posted_message(uint32_t now)
{
    char m[MSG_MAX];
    int ready;
    portENTER_CRITICAL(&s_msg_mux);
    ready = s_msg_ready;
    if (ready) {
        memcpy(m, s_msg, MSG_MAX);
        s_msg_ready = 0;
    }
    portEXIT_CRITICAL(&s_msg_mux);
    if (ready) {
        jo_show_overlay(&s_ui, now, m, "");
        s_want_frame = 1;
    }
}

void uis_button(enum jo_btn b, int down, uint32_t now)
{
    if (down)
        jo_input_down(&s_in, &s_ui, b, now, &HOST);
    else
        jo_input_up(&s_in, &s_ui, b, now, &HOST);
    s_want_frame = 1;
}

#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
/* lab builds (sdkconfig.taskstats): the UI's time per frame, drawing and handing over, for `diag tasks` (2026-12-04: the LCD-2's
 * UI took 21 % of core 0) */
static uint64_t s_draw_us, s_show_us;
static uint32_t s_frames;
void uis_cost(uint64_t *draw_us, uint64_t *show_us, uint32_t *frames)
{
    *draw_us = s_draw_us;
    *show_us = s_show_us;
    *frames = s_frames;
}
#define UIS_T0() int64_t t0_ = esp_timer_get_time()
#define UIS_ADD(acc) ((acc) += (uint64_t)(esp_timer_get_time() - t0_))
#else
#define UIS_T0() ((void)0)
#define UIS_ADD(acc) ((void)0)
#endif

/* the frame into fb (and, on the colour screen, the ink plane lcd_ink() holds), and to the screen */
static void draw_frame(uint8_t *fb, const struct jo_ctx *c, uint32_t now)
{
    UIS_T0();
    if (BOARD_LCD)
        jo_draw_lcd2_kept(fb, lcd_ink(), &s_ui, c, now);   /* (the plane is the UI's alone: lcd_show copies it out, dark_frame only clears it) */
    else
        jo_draw(fb, &s_ui, c, now);
    UIS_ADD(s_draw_us);
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
    s_frames++;
#endif
}

static void dark_frame(uint8_t *fb)
{
    memset(fb, 0, FRAME_BYTES);
    if (BOARD_LCD)
        memset(lcd_ink(), 0, JO_LCD2_INK_BYTES);
}

static void show_frame(const uint8_t *fb, int light)
{
    UIS_T0();
    if (BOARD_LCD)
        lcd_show(fb, light);
    else
        oled_show(fb, uis_contrast());
    UIS_ADD(s_show_us);
}

/* SCREEN OFF on the LCD-2: one blue frame (lcd_show_flash: pure blue, pure yellow) that the panel keeps, the backlight off; it flashes on the
 * session's beat for a while (jk_screen_flash), yellow on the bar's 1 (jk_screen_flash_one: a yellow frame sent in the dark gap before it, the
 * blue again after it). Run every loop, before the frame rate's limit: the flashes are 80 ms */
enum { FLASH_NONE, FLASH_BLUE, FLASH_ONE };
static uint8_t s_flash_frame;           /* the frame the panel holds since the screen went dark */

static void flash_frame(uint8_t *fb, int one)
{
    memset(fb, 0xFF, FRAME_BYTES);
    memset(lcd_ink(), one ? JO_INK_BAD : JO_INK_NONE, JO_LCD2_INK_BYTES);
}

static int beat_blink_step(uint32_t now)
{
    const struct jo_ctx *c = &s_ctx;    /* the last frame's (build_ctx): SCREEN OFF and SETUP change only by a button or the control line */
    int64_t beat = 0;
    int32_t mpb = 0;
    int joined, on;
    uint8_t want;
    struct jk_cfg cfg;
    if (!BOARD_LCD || !s_screen || !jo_asleep(&s_in, c, now)) {
        if (s_flash_frame != FLASH_NONE)
            dark_frame(s_fb);              /* woken: the next frame is drawn on a clear one, not on the flash's */
        s_flash_frame = FLASH_NONE;
        return 0;
    }
    joined = bridge_beat(&beat, &mpb);
    on = jk_screen_flash(now - s_in.last_input, jo_sleep_ms(c), joined, beat, mpb);
    want = FLASH_BLUE;
    if (joined && !on && jk_screen_flash_time(now - s_in.last_input, jo_sleep_ms(c))) {
        app_cfg_get(&cfg);
        want = jk_screen_flash_one(beat, mpb, cfg.quantum) ? FLASH_ONE : FLASH_BLUE;
    } else if (on)
        want = s_flash_frame == FLASH_NONE ? FLASH_BLUE : s_flash_frame;   /* never a frame during a flash */
    if (want != s_flash_frame) {
        if (!lcd_light(0))                 /* the backlight off FIRST (the User saw tearing): a frame still going out, try again next loop */
            return 1;
        flash_frame(s_fb, want == FLASH_ONE);
        lcd_show_flash(s_fb);              /* the colour changes in the dark: never seen */
        s_flash_frame = want;
        return 1;
    }
    lcd_light(on);
    return 1;
}

void uis_boot_screen(void)
{
    s_boot = 1;
    if (!s_screen)
        return;
    draw_frame(s_fb, build_ctx(NULL, bridge_ms()), bridge_ms());
    show_frame(s_fb, 1);
}

static void step(uint32_t now, struct uis_led *led)
{
    uint8_t *fb = s_fb;
    const struct jo_ctx *c;
    dn2_keys_in(now);
    jo_input_tick(&s_in, &s_ui, now, &HOST);
    prefs_step(now);
    show_posted_message(now);
    if (s_reboot && (int32_t)(now - s_reboot_at) >= 0) {
        app_reboot();
        return;
    }
    beat_blink_step(now);
    if (uis_dn2_page_wanted())
        s_want_frame = 1;               /* an OPEN asks for a page: at once */
    if (!(s_want_frame && now - s_last_frame >= FRAME_MIN_MS) && now - s_last_frame < FRAME_MS)
        return;
    s_want_frame = 0;
    s_last_frame = now;
    c = build_ctx(NULL, now);
    led->armed = c->armed;
    led->running = c->running;
    led->joined = s_snap.mpb > 0;
    led->low_conf = !c->link && (c->conf_graded ? c->conf_gate : c->conf) * 100.0 < c->th;
    led->bar_locked = !c->link && c->bar_state == JO_BAR_LOCKED;
    led->batt_pct = s_snap.batt_pct;
    led->on_usb = c->usb;
    led->valid = 1;
    if (uis_dn2_is_open()) {           /* the Digitone's page of this state (uis_dn2.c sends it on when it changed) */
        struct jot_page page;
        jot_render(&page, &s_ui, c, now);
        uis_dn2_publish(&page);
    }
    if (!s_screen)
        return;
    if (jo_asleep(&s_in, c, now)) {
        if (BOARD_LCD)
            return;                       /* the blue / yellow frame and the beat flash: beat_blink_step */
        dark_frame(fb);                   /* SCREEN OFF: a dark frame; the panel stays on (the 2.42"'s power rule), the LCD-2's backlight goes off */
        show_frame(fb, 0);
        return;
    }
    draw_frame(fb, c, now);
    show_frame(fb, 1);
}

/* the ui task's step, timed for the ABOUT screen's UI LOOP row */
void uis_step(uint32_t now, struct uis_led *led)
{
    const int64_t t0 = esp_timer_get_time();
    int64_t us;
    step(now, led);
    us = esp_timer_get_time() - t0;
    if (us > (int64_t)s_ui_step_max_us)
        s_ui_step_max_us = (uint32_t)us;
}
