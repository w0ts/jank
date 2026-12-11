/* SPDX-License-Identifier: GPL-3.0-only */
/* USB host mode's probe (core/jank_hostdiag.h): the host clients fill g_hostdiag as things happen; this task saves it to flash
 * when it has changed, and `diag` prints what was saved, so what a hosting unit saw can be read once the computer is plugged in
 * again (or, while hosting, live over Wi-Fi). Only a host start saves (hostdiag_start is called by usb_midi_host_start): a boot as
 * a device keeps the last record for `diag`. A flash write stalls the CPU for a moment, so none is made while the session or the
 * clock plays, and no two closer than MIN_GAP_MS. The record is read while it is written to (no lock: a torn read is a
 * diagnostic's worst case).
 *
 * A failed host start is kept apart (key "hostfail"): the unit restarts as a device after it (usbrole.c), and the reason has to
 * outlive that restart and the power cycle after it. A later successful host start clears it. */
#include <string.h>
#include <stdio.h>
#include "app.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "usb/usb_host.h"
#include "soc/usb_dwc_struct.h"
#include "jank_hostdiag.h"
#include "usb_host_mode.h"
#if JK_DN2_DAC
#include "dn2dac.h"
#endif

#define NS "hostdiag"
#define KEY "d"
#define KEY_FAIL "hostfail"
#define FAIL_BYTES 5u                  /* the step, then the esp_err_t, 4 bytes */
#define TASK_STACK 3072
#define TASK_PRIO 1
#define EVERY_MS 5000
#define MIN_GAP_MS 10000

static const char *TAG = "hostdiag";

struct jhd g_hostdiag;

/* the memory numbers: this is what tells whether the host start's allocations (task stacks, USB buffers) fit the internal heap */
static void sample_mem(struct jhd *d)
{
    d->heap_kb = (uint16_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024u);
    d->heap_min_kb = (uint16_t)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024u);
    d->heap_big_b = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    d->client_stack_free = usb_midi_host_stack_free();
    if (usb_hostlib_up()) {            /* the library's own count: a hub that enumerated counts, whether or not a client opened anything */
        usb_host_lib_info_t li;
        d->lib_devs = usb_host_lib_info(&li) == ESP_OK && li.num_devices < UINT8_MAX ? (uint8_t)li.num_devices : 0;
        d->hprt = USB_DWC.hprt_reg.val;    /* a plain read: only writes (write-1-to-clear bits) change this register */
    }
}

static esp_err_t save(const struct jhd *d)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK)
        return e;
    e = nvs_set_blob(h, KEY, d, sizeof *d);
    if (e == ESP_OK)
        e = nvs_commit(h);
    nvs_close(h);
    return e;
}

static uint32_t s_saves, s_saves_held;   /* this boot: records written, writes held while the DAC played (`diag` hostdiag_saves=) */

static void save_task(void *arg)
{
    static struct jhd snap, saved;     /* not on the stack */
    TickType_t last = 0;
    int have_saved = 0;
    (void)arg;
    for (;;) {
        uint16_t heap_now;
        uint32_t big_now;
        vTaskDelay(pdMS_TO_TICKS(EVERY_MS));
        sample_mem(&g_hostdiag);
        memcpy(&snap, &g_hostdiag, sizeof snap);
        heap_now = snap.heap_kb;
        big_now = snap.heap_big_b;
        snap.heap_kb = saved.heap_kb;  /* the free heap moves all the time: it alone is not a change worth a flash write */
        snap.heap_big_b = saved.heap_big_b;
        if (have_saved && !memcmp(&snap, &saved, sizeof snap))
            continue;
        snap.heap_kb = heap_now;
        snap.heap_big_b = big_now;
        if (bridge_is_playing())
            continue;
#if JK_DN2_DAC
        if (dn2dac_playing()) {        /* a flash write stalls both cores and PSRAM for longer than the DAC's 9 ms of buffer: held until the audio stops */
            s_saves_held++;
            continue;
        }
#endif
        if (have_saved && xTaskGetTickCount() - last < pdMS_TO_TICKS(MIN_GAP_MS))
            continue;
        if (save(&snap) == ESP_OK) {
            saved = snap;
            have_saved = 1;
            s_saves++;
            last = xTaskGetTickCount();
        } else {
            ESP_LOGW(TAG, "record not saved");
        }
    }
}

/* The devices the unit has learned to leave alone behind a hub (core/jank_hostfilter.h), kept apart from the record (key "skip"): it is what the
 * next start's enumeration filter reads, and it outlives a change of the record's layout. */
#define KEY_SKIP "skip"

esp_err_t hostdiag_skiplist_save(const struct jhf_set *s)
{
    uint8_t b[JHF_PACK_MAX];
    size_t n = jhf_pack(s, b);
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK)
        return e;
    e = nvs_set_blob(h, KEY_SKIP, b, n);
    if (e == ESP_OK)
        e = nvs_commit(h);
    nvs_close(h);
    return e;
}

/* empty on any failure: no list, an unreadable one */
static void skiplist_load(struct jhf_set *s)
{
    uint8_t b[JHF_PACK_MAX];
    size_t n = sizeof b;
    nvs_handle_t h;
    memset(s, 0, sizeof *s);
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK)
        return;
    if (nvs_get_blob(h, KEY_SKIP, b, &n) != ESP_OK || !jhf_unpack(s, b, n))
        memset(s, 0, sizeof *s);
    nvs_close(h);
}

void hostdiag_start(void)
{
    jhd_init(&g_hostdiag);
    g_hostdiag.stack = JHD_STACK_HOST;
    skiplist_load(&g_hostdiag.filter.deny);    /* before the library installs: its enumeration filter reads it */
    sample_mem(&g_hostdiag);
}

/* The saver task is made once the start-up is through (usb.c usb_host_boot_done): its 3 KB stack is not worth a failed start in a heap this
 * small, and without it the live record still reads over Wi-Fi. A failure to make it is only logged. */
void hostdiag_flush(void)
{
    if (g_hostdiag.stack != JHD_STACK_HOST)
        return;
    sample_mem(&g_hostdiag);
    if (save(&g_hostdiag) == ESP_OK)
        s_saves++;
    else
        ESP_LOGW(TAG, "record not saved at the restart");
}

void hostdiag_start_saver(void)
{
    if (xTaskCreate(save_task, "hostdiag", TASK_STACK, NULL, TASK_PRIO, NULL) != pdPASS)
        ESP_LOGW(TAG, "no task: the record is not saved");
}

/* The internal heap at each stage of a host start, in RTC memory: it survives the panic or restart a failed start ends in, so `diag` can
 * say, after the restart as a device, how much was left when it failed. Written in host mode only; a power cycle clears it. */
#define TRACE_MAGIC 0x4A485443u
static RTC_NOINIT_ATTR uint32_t s_trace_magic, s_trace_n;
static RTC_NOINIT_ATTR struct jhd_mark s_trace[JHD_TRACE_MAX];

void hostdiag_trace_reset(void)
{
    s_trace_magic = TRACE_MAGIC;
    s_trace_n = 0;
}

void hostdiag_mark(uint8_t step)
{
    if (!usb_is_host() || s_trace_magic != TRACE_MAGIC || s_trace_n >= JHD_TRACE_MAX)
        return;
    s_trace[s_trace_n].step = step;
    /* byte-addressable internal RAM: what a task stack can come from (the plain INTERNAL totals also count 32-bit-only IRAM heap) */
    s_trace[s_trace_n].free_b = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_trace[s_trace_n].largest_b = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_trace_n++;
}

static size_t trace_text(char *out, size_t cap)
{
    if (s_trace_magic != TRACE_MAGIC)
        return 0;
    return jhd_format_trace(s_trace, s_trace_n < JHD_TRACE_MAX ? (unsigned)s_trace_n : JHD_TRACE_MAX, out, cap);
}

/* A host start failed at `step` with `e`: kept in flash at once (the unit restarts right after, and the reason must outlive it) */
void hostdiag_fail(uint8_t step, esp_err_t e)
{
    uint8_t b[FAIL_BYTES];
    int32_t err = (int32_t)e;
    nvs_handle_t h;
    b[0] = step;
    memcpy(b + 1, &err, sizeof err);
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK)
        return;
    if (nvs_set_blob(h, KEY_FAIL, b, sizeof b) == ESP_OK)
        (void)nvs_commit(h);
    nvs_close(h);
}

/* a host start worked: an older failure is no longer news (a flash write only if there is one to clear) */
void hostdiag_clear_failure(void)
{
    uint8_t b[FAIL_BYTES];
    size_t n = sizeof b;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK)
        return;
    if (nvs_get_blob(h, KEY_FAIL, b, &n) == ESP_OK && nvs_erase_key(h, KEY_FAIL) == ESP_OK)
        (void)nvs_commit(h);
    nvs_close(h);
}

/* the kept failure as a line, when there is one */
static size_t failure_text(char *out, size_t cap)
{
    uint8_t b[FAIL_BYTES];
    size_t n = sizeof b;
    int32_t err;
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READONLY, &h);
    if (e != ESP_OK)
        return 0;
    e = nvs_get_blob(h, KEY_FAIL, b, &n);
    nvs_close(h);
    if (e != ESP_OK || n != sizeof b)
        return 0;
    memcpy(&err, b + 1, sizeof err);
    return jhd_format_failure(b[0], err, out, cap);
}

/* The record as text, for `diag` (the control task's, one at a time): while the host stack runs, the live one (a Wi-Fi request
 * sees it as it is now); otherwise what the last host session saved. Then, if a host start ever failed, why. */
size_t hostdiag_text(char *out, size_t cap)
{
    static struct jhd d;
    size_t n = sizeof d, len, head;
    nvs_handle_t h;
    esp_err_t e;
    if (!cap)
        return 0;
    {   /* first: the reply is cut at its end (the record is longer than a control reply) */
        int w = snprintf(out, cap, "hostdiag_saves=done:%lu,held:%lu\n", (unsigned long)s_saves, (unsigned long)s_saves_held);
        head = w > 0 && (size_t)w < cap ? (size_t)w : 0;
        out += head;
        cap -= head;
    }
    if (usb_is_host()) {
        sample_mem(&g_hostdiag);
        len = jhd_format(&g_hostdiag, out, cap);
    } else {
        e = nvs_open(NS, NVS_READONLY, &h);
        if (e == ESP_OK) {
            e = nvs_get_blob(h, KEY, &d, &n);
            nvs_close(h);
        }
        if (e != ESP_OK || !jhd_valid(&d, n)) {
            int w = snprintf(out, cap, "hostdiag=none\n");
            len = w > 0 && (size_t)w < cap ? (size_t)w : 0;
        } else {
            len = jhd_format(&d, out, cap);
        }
    }
    len += trace_text(out + len, cap - len);
    return head + len + failure_text(out + len, cap - len);
}
