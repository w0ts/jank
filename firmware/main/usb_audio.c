/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB audio speaker's receive path (usb_audio.h): TinyUSB's audio class calls tud_audio_rx_done_isr for each 1 ms packet,
 * which mixes it to mono int16 into a ring the tracker task drains, and keeps the offset between the sample count and the
 * local clock: off = arrival time - samples / 44100, smoothed, so that a sample's local time is off + s / 44100 whatever the
 * packets' jitter. The computer's clock is the stream's; ours drifts against it a little, which the smoothing follows.
 * The LINE IN (linein.c) feeds the same ring when it is the source (AUDIO > SOURCE), with sample-stamped times: the tracker,
 * beat_latency and AUTO BAR see one kind of stream either way. */
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "app.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "jank_usbrole.h"
#include "tusb.h"
#include "usb_audio.h"

#define RING_PSRAM 8192u                /* mono samples, a power of two: 186 ms, in PSRAM (uac_ring_start) ... */
#define RING_INTERNAL 4096u             /* ... or 93 ms in internal RAM on a board without it. A burst of network work above the tracker
                                         * (bridge 20 %, Wi-Fi 17 % of core 0 with WI-FI + JANK, measured 2026-12-04) held it up to 60 ms
                                         * a step, several in a row: 93 ms overflowed */
#define ZEROS_MAX 44100u                /* 1 s of dropped audio owed as silence: past it, the tracker restarts as before */
#define SMOOTH_SHIFT 6                  /* the offset moves 1/64 of the way to each packet's value ... */
#define FAST_PACKETS 64u                /* ... and 1/8 for the first packets */
#define GAP_SLACK_US 500           /* 44 samples (998 us) + this = the 1.5 ms a missing 1 ms packet shows as */

/* The ring: PSRAM is safe here. Its writers are the USB interrupt (TinyUSB's dcd, ESP_INTR_FLAG_LOWMED, not IRAM: held off while the
 * flash is written, so it never runs with the cache off), the USB host task and the LINE IN task. NULL until uac_ring_start: feed drops */
static int16_t *s_ring;
static uint32_t s_ring_n;                   /* its size in samples, a power of two */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
/* all below under s_mux */
static uint32_t s_head, s_tail, s_base;     /* samples ever written, read, and the head when the stream's sample 0 arrived */
static uint32_t s_zeros;                    /* the oldest samples a full ring dropped: the tracker gets silence in their place, so its
                                             * sample count (and every beat time) stays exact and it does not restart (2026-12-04) */
static int64_t s_off_us;
static int64_t s_last_us;
static uint8_t s_have_off;
static uint32_t s_seen;                     /* packets since the offset started */
static struct uac_stats s_st;
static volatile uint32_t s_epoch;
static uint8_t s_stream;                    /* a stream is open: the computer's (alt 1) or the hosted device's */
static uint8_t s_line;                      /* the LINE IN path runs (linein.c) */
static uint8_t s_src = JUR_AUDIO_USB;       /* what the tracker hears (enum jur_audio, usbrole.c): the other's samples are dropped */

static int64_t sample_us(uint32_t samples) { return (int64_t)samples * 10000 / 441; }

/* the stream as the tracker sees it: the chosen source's, and open. Any change restarts the tracker: open or closed, a new
 * USB stream, or another source (USB and LINE IN are two clocks: one's sample count does not continue the other's) */
static void set_state(int stream, int line, int src)
{
    uint8_t open;
    portENTER_CRITICAL_SAFE(&s_mux);
    if (stream >= 0)
        s_stream = (uint8_t)stream;
    if (line >= 0)
        s_line = (uint8_t)line;
    if (src >= 0 && (uint8_t)src != s_src) {
        s_src = (uint8_t)src;
        s_epoch++;
    }
    open = (uint8_t)((s_src == JUR_AUDIO_USB && s_stream) || (s_src == JUR_AUDIO_LINE && s_line));
    if (s_st.open != open || (stream > 0 && s_src == JUR_AUDIO_USB)) {
        s_st.open = open;
        s_epoch++;
    }
    portEXIT_CRITICAL_SAFE(&s_mux);
}

static void set_stream(int stream) { set_state(stream, -1, -1); }

/* the host's side of the descriptor: which alternate setting is on */
bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;
    if ((p_request->wValue & 0xFFu) != 0u)
        set_stream(1);
    return true;
}

bool tud_audio_set_itf_close_ep_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;
    (void)p_request;
    set_stream(0);
    return true;
}

void uac_host_stream(int open) { set_stream(open ? 1 : 0); }

void uac_source(uint8_t audio) { set_state(-1, -1, audio); }

void uac_line_running(int on) { set_state(-1, on ? 1 : 0, -1); }

uint8_t uac_source_now(void) { return s_src; }   /* (one byte: read without the lock) */

int uac_stream_open(void) { return s_stream; }

/* GET CUR / RANGE of the clock source: 44.1 kHz and nothing else; the clock is valid */
bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *rq)
{
    uint8_t entity = TU_U16_HIGH(rq->wIndex);
    uint8_t control = TU_U16_HIGH(rq->wValue);
    if (entity != UAC_CLOCK_ID)
        return false;
    if (control == AUDIO20_CS_CTRL_SAM_FREQ && rq->bRequest == AUDIO20_CS_REQ_CUR) {
        uint32_t hz = UAC_RATE;
        return tud_audio_buffer_and_schedule_control_xfer(rhport, rq, &hz, sizeof hz);
    }
    if (control == AUDIO20_CS_CTRL_SAM_FREQ && rq->bRequest == AUDIO20_CS_REQ_RANGE) {
        struct __attribute__((packed)) {
            uint16_t n;
            uint32_t min, max, res;
        } range = {1, UAC_RATE, UAC_RATE, 0};
        return tud_audio_buffer_and_schedule_control_xfer(rhport, rq, &range, sizeof range);
    }
    if (control == AUDIO20_CS_CTRL_CLK_VALID && rq->bRequest == AUDIO20_CS_REQ_CUR) {
        uint8_t valid = 1;
        return tud_audio_buffer_and_schedule_control_xfer(rhport, rq, &valid, sizeof valid);
    }
    return false;
}

/* a computer that sets the (fixed) rate gets 44.1 kHz anyway */
bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *rq, uint8_t *buf)
{
    (void)rhport;
    (void)buf;
    return TU_U16_HIGH(rq->wIndex) == UAC_CLOCK_ID;
}

/* mono samples from src that arrived at `now` (local us): into the ring when src is what the tracker hears, and the offset
 * updated. USB: the USB interrupt (device) or the USB host client's task (host, usb_uac_host.c), `now` the arrival.
 * LINE IN: linein.c's task, `now` the sample-stamped time just after the last sample, so the offset is exact and stays. */
static void feed(uint8_t src, const int16_t *pk, uint32_t frames, int64_t now)
{
    if (!frames)
        return;
    portENTER_CRITICAL_SAFE(&s_mux);
    if (src != s_src || !s_ring) {
        /* the tracker hears the other source (or there is no tracker): nothing of this goes to it */
    } else if (s_ring_n - (s_head - s_tail) < frames && (frames > s_ring_n || s_zeros + frames > ZEROS_MAX)) {
        s_st.overflows++;
        s_epoch++;                      /* far behind (over ZEROS_MAX of silence owed): the tracker starts again from here */
    } else {
        if (s_ring_n - (s_head - s_tail) < frames) {
            /* a late tracker step (WI-FI + JANK at 160 MHz: one took 103 ms, the ring holds 93): the oldest unread samples
             * make room and become silence at their place in the stream, instead of a restart from zero (measured: 864
             * overflows, 97 restarts in 2 min, never a lock) */
            const uint32_t drop = frames - (s_ring_n - (s_head - s_tail));
            s_tail += drop;
            s_zeros += drop;
            s_st.overflows++;
        }
        for (uint32_t i = 0; i < frames; i++)
            s_ring[(s_head + i) & (s_ring_n - 1u)] = pk[i];
        s_head += frames;
        {
            int64_t x = now - sample_us(s_head - s_base);
            if (!s_have_off) {
                s_off_us = x;
                s_have_off = 1;
            } else {
                s_off_us += (x - s_off_us) >> (s_seen < FAST_PACKETS ? 3 : SMOOTH_SHIFT);
            }
            /* a gap: longer since the last feed than this feed's own audio and half a millisecond (device: 1 ms packets, so
             * over 1.5 ms; host: a transfer of a few packets at a time) */
            if (s_last_us && now - s_last_us > sample_us(frames) + GAP_SLACK_US) {
                uint32_t len = (uint32_t)((now - s_last_us - sample_us(frames) + GAP_SLACK_US) / 1000);
                s_st.gaps += len;
                memmove(s_st.gap_at_ms, s_st.gap_at_ms + 1, sizeof s_st.gap_at_ms - sizeof s_st.gap_at_ms[0]);
                memmove(s_st.gap_len_ms, s_st.gap_len_ms + 1, sizeof s_st.gap_len_ms - sizeof s_st.gap_len_ms[0]);
                s_st.gap_at_ms[5] = (uint32_t)(esp_timer_get_time() / 1000);   /* (`now` is the Link host clock: its own origin) */
                s_st.gap_len_ms[5] = len;
            }
            s_last_us = now;
            s_seen++;
        }
        s_st.packets++;
    }
    portEXIT_CRITICAL_SAFE(&s_mux);
}

void uac_feed(const int16_t *pk, uint32_t frames, int64_t now) { feed(JUR_AUDIO_USB, pk, frames, now); }

esp_err_t uac_ring_start(void)
{
    uint32_t n = RING_PSRAM;
    int16_t *r = heap_caps_calloc(n, sizeof *r, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!r) {
        n = RING_INTERNAL;
        r = heap_caps_calloc(n, sizeof *r, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!r)
        return ESP_ERR_NO_MEM;
    portENTER_CRITICAL(&s_mux);
    s_ring = r;
    s_ring_n = n;
    s_tail = s_head;
    s_zeros = 0;
    s_epoch++;
    portEXIT_CRITICAL(&s_mux);
    ESP_LOGI("uac", "audio ring %u samples (%u ms) in %s", (unsigned)n, (unsigned)(n * 1000u / 44100u), n == RING_PSRAM ? "PSRAM" : "internal RAM");
    return ESP_OK;
}

void uac_line_feed(const int16_t *mono, uint32_t frames, int64_t now) { feed(JUR_AUDIO_LINE, mono, frames, now); }

/* each packet of the computer's stream: mono already. In the USB interrupt. */
bool tud_audio_rx_done_isr(uint8_t rhport, uint16_t n_bytes_received, uint8_t func_id, uint8_t ep_out, uint8_t cur_alt_setting)
{
    int16_t pk[UAC_EP_SIZE / 2u + 2u];
    uint16_t got = tud_audio_read(pk, sizeof pk);
    (void)rhport, (void)n_bytes_received, (void)func_id, (void)ep_out, (void)cur_alt_setting;
    uac_feed(pk, got / 2u, midi_now_us());
    return true;
}

uint32_t uac_epoch(void) { return s_epoch; }

void uac_restart(void)
{
    portENTER_CRITICAL(&s_mux);
    s_tail = s_head;
    s_base = s_head;
    s_zeros = 0;
    s_have_off = 0;
    s_seen = 0;
    s_last_us = 0;
    s_st.resets++;
    portEXIT_CRITICAL(&s_mux);
}

size_t uac_pull(int16_t *dst, size_t max)
{
    size_t z, n;
    /* under the lock: feed (the USB interrupt) may move the tail when the ring is full; max is one hop (441 samples) */
    portENTER_CRITICAL(&s_mux);
    z = s_zeros < max ? s_zeros : max;     /* the dropped samples come first: they are the oldest */
    s_zeros -= (uint32_t)z;
    n = s_head - s_tail;
    if (n > max - z)
        n = max - z;
    for (size_t i = 0; i < z; i++)
        dst[i] = 0;
    for (size_t i = 0; i < n; i++)
        dst[z + i] = s_ring[(s_tail + i) & (s_ring_n - 1u)];
    s_tail += (uint32_t)n;
    portEXIT_CRITICAL(&s_mux);
    return z + n;
}

int uac_sample_time(int64_t s, int64_t *us)
{
    int ok;
    int64_t off;
    portENTER_CRITICAL(&s_mux);
    ok = s_have_off;
    off = s_off_us;
    portEXIT_CRITICAL(&s_mux);
    if (!ok)
        return 0;
    *us = off + s * 10000 / 441;
    return 1;
}

void uac_stats(struct uac_stats *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_st;
    portEXIT_CRITICAL(&s_mux);
}

int32_t uac_offset_us(void)
{
    int64_t off;
    portENTER_CRITICAL(&s_mux);
    off = s_off_us;
    portEXIT_CRITICAL(&s_mux);
    return (int32_t)off;      /* (the timer started at boot: hours of it fit) */
}
