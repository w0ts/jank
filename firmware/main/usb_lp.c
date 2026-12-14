/* SPDX-License-Identifier: GPL-3.0-only */
/* USB host mode: a Launchpad (X, Mini MK3, MK2 or Pro: core/jank_lpx.h) plays a Digitone II (Note mode) through the Digitone's live control, SysEx only: no MIDI channel, and none of the Digitone's MIDI
 * is read. The logic is core/jank_lpapp.h's, core/jank_lpdn2.h's and core/jank_dn2live.h's (host-tested); this is the part that owns the one state, feeds it what the two devices
 * send and puts what it makes into their queues (usb_midi_host.c). Everything here runs in that file's client task (the USB Host Library's callbacks come from it), so the
 * state needs no lock; the queues take their own. Nothing here waits: the client task also serves the clock's transfers.
 *
 * The packets for the Digitone go through a FIFO (core/jank_lpout.h) that is drained as its queue has room, so a Note Off is
 * never lost to a full queue; the Launchpad's lights are only what changed (jlx_diff), a batch at a time.
 *
 * Not verified on hardware yet: the product names the roles are told apart by, that the Digitone's sequencer notes come out of
 * its USB port, its cable number (1: the Launchpad's "MIDI" port, measured), the Launchpad taking lights SETTLE_MS after the Programmer mode message. */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app.h"
#include "jank_dn2live.h"
#include "jank_lpapp.h"
#include "jank_lpdn2.h"
#include "jank_lpprefs.h"
#include "jank_prefs.h"
#include "nvs.h"
#include "jank_lpscales.h"
#include "jank_lpx.h"
#include "uiscreen.h"
#include "usb_host_mode.h"
#include "usb_lp_int.h"
#if JK_DN2_DAC
#include "dn2dac.h"
#include "jank_dacdbg.h"
#endif

/* The Launchpad X has ONE USB-MIDI streaming interface (diag: ifs:1) with TWO cables, the high nibble of every USB-MIDI packet: 0 is the "DAW" port, 1 the
 * "MIDI" port (a Mac lists them as "LPX DAW" and "LPX MIDI"). Programmer mode's lights, and its setup messages, take effect on cable 1. Measured
 * 2026-11-24: the unit sent everything on cable 0 and the LEDs stayed dark although the Launchpad answered, took the messages without an error and
 * reported Programmer mode; the same messages on the Mac's "LPX MIDI" port (cable 1) lit the pads. Each model's cable is in its jlx_model. */
#define RESERVE JLPD2_RESERVE          /* packets left free in a queue that also carries the clock: the clock must not wait */
#define BATCH JLPD2_BATCH              /* lights per call: what fits one bulk packet */
#define SETTLE_MS 400                  /* after the Launchpad's answer to the Programmer mode message, before the first lights: still a guess (it was 150,
                                          and the lights stayed dark: 2026-11-24, with the answer in and the packets right) */
#define REFRESH_MS 2000                /* every light again this often: the Launchpad may take none while it changes modes, and the diff would otherwise
                                          never send a light it believes delivered; the whole frame is about 330 bytes */
#define RETRY_MS 10                    /* the Programmer mode message waits for room this long between tries */
/* A Launchpad that was replugged stayed dark (measured 2026-11-24 over Wi-Fi diag: attached, claimed, answering the clock, no lights; the
 * message had gone out the moment it was claimed). The cause is not proven: a Launchpad whose firmware is not up yet may drop the message.
 * So: a wait before the first message, then the message again every ACK_WAIT_MS until the Launchpad answers it (it sends the same message
 * back: jlx_programmer_ack); lights wait for the answer. After ACK_TRIES messages with no answer the lights go anyway (a Launchpad that never
 * answers would otherwise stay dark for good). diag shows messages sent and answers. */
#define ATTACH_WAIT_MS 500
#define ACK_WAIT_MS 400
#define ACK_TRIES 4u
#define CIN_NOTE_OFF 0x8u
#define CIN_NOTE_ON 0x9u
#define CIN_CC 0xBu

static const char *TAG = "usb lp";

#define STEP_WAKE_MS 30                /* a step mode with the transport running */
#define LIVE_WAKE_MS 100              /* the client task wakes at least this often once the Launchpad is going: pushed notes' lights end after 150 ms, and the
                                          overlay after a second, and nothing else would wake the task to draw it (a clock transfer might, not always) */

static struct jlapp s_app;
static struct jlx_frame s_shown;
static const struct jlx_model *s_m = &jlx_models[0];   /* the Launchpad plugged in (usb_lp_attach) */
static struct jlpd2 s_d;               /* the Digitone side: live control, its requests and answers (core/jank_lpdn2.h) */
static uint8_t s_ready, s_lpx_up, s_programmer_pending;   /* pending: the Launchpad has not answered the Programmer mode message yet */
static uint8_t s_tries;                /* Programmer mode messages sent to this Launchpad */
static uint8_t s_setup_pending;        /* it is in Programmer mode: the LED-feedback and sleep-off messages (the model's setup list, jlx_sysex) are still to go, before any light */
static TickType_t s_settle_at;         /* no lights before this tick */
static TickType_t s_try_at;            /* the next Programmer mode message is due at this tick */
static TickType_t s_refresh_at;        /* every light is sent again at this tick (REFRESH_MS) */

/* What the Launchpad part remembers across a restart (core/jank_lpprefs.h), one small blob in NVS: loaded at the start, written 400 ms after its last change and never
 * while the transport plays (core/jank_prefs.h's rule: no flash writes then) */
#define PREFS_NS "jlp"
#define PREFS_KEY "p"
static struct jlprefs s_prefs_saved, s_prefs_seen;   /* what is in flash / what was seen at the last pass */
static struct jk_prefs_save s_prefs_save;

static void prefs_load(void)
{
    uint8_t b[JLPREFS_SIZE];
    size_t n = sizeof b;
    nvs_handle_t h;
    struct jlprefs p;
    if (nvs_open(PREFS_NS, NVS_READONLY, &h) != ESP_OK)
        return;
    if (nvs_get_blob(h, PREFS_KEY, b, &n) == ESP_OK && jlprefs_unpack(&p, b, n))
        jlprefs_apply(&s_app, &p);
    nvs_close(h);
}

static void prefs_write(const struct jlprefs *p)
{
    uint8_t b[JLPREFS_SIZE];
    nvs_handle_t h;
    esp_err_t e = nvs_open(PREFS_NS, NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_blob(h, PREFS_KEY, b, jlprefs_pack(p, b, sizeof b));
        if (e == ESP_OK)
            e = nvs_commit(h);
        nvs_close(h);
    }
    if (e != ESP_OK)
        ESP_LOGW(TAG, "settings not saved: %s", esp_err_to_name(e));
}

static void prefs_pump(uint32_t t)
{
    struct jlprefs now;
    jlprefs_from_app(&s_app, &now);
    if (!jlprefs_equal(&now, &s_prefs_seen)) {   /* a change: the clock for the write starts again (a button held down makes one write) */
        s_prefs_seen = now;
        jk_prefs_changed(&s_prefs_save, t);
    }
    if (s_prefs_save.pending && jk_prefs_due(&s_prefs_save, t, bridge_is_playing(), 0) && !jlprefs_equal(&s_prefs_seen, &s_prefs_saved)) {
        prefs_write(&s_prefs_seen);
        s_prefs_saved = s_prefs_seen;
    }
}

static int64_t s_clock_us;             /* when the Digitone's last MIDI clock tick arrived (esp_timer, us) */
static uint32_t now_ms(void) { return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS); }

static volatile uint8_t s_transport_req;   /* enum usb_lp_req (app.h): what the ui task is to do with Jank's session */
static volatile uint8_t s_peers;           /* the ui task's count of Link / Jank radio peers, more than 0 (usb_lp_peers_feed) */

int usb_lp_transport_request(void)
{
    int r = s_transport_req;
    s_transport_req = USB_LP_REQ_NONE;
    return r;
}

void usb_lp_peers_feed(int peers) { s_peers = (uint8_t)(peers != 0); }

int usb_lp_dn2_leads(void) { return s_d.dn2_leads; }

int usb_lp_peers(void) { return s_peers; }

void usb_lp_session(int req) { s_transport_req = (uint8_t)req; }

int usb_lp_dn2_try(const uint8_t *sx, size_t n) { return jlpd2_try_sysex(&s_d, sx, n); }
void usb_lp_dn2_send(const uint8_t *sx, size_t n) { jlpd2_send(&s_d, sx, n); }

/* The session's beat, for the step modes' playhead. bridge_beat takes the bridge's lock, which this task must never wait on, so the ui task samples it and hands it over
 * here (a sequence counter makes the 64-bit read safe); between samples the position is extrapolated from the tempo. */
static volatile uint32_t s_beat_seq;
static int64_t s_beat_ub;
static int32_t s_beat_mpb;
static uint32_t s_beat_at_ms;
static uint8_t s_beat_known;

void usb_lp_beat_feed(int known, int64_t beat_ub, int32_t mpb)
{
    s_beat_seq++;                      /* odd: being written */
    __sync_synchronize();
    s_beat_known = known != 0;
    s_beat_ub = beat_ub;
    s_beat_mpb = mpb;
    s_beat_at_ms = now_ms();
    __sync_synchronize();
    s_beat_seq++;
}

/* the session's beat now (micro-beats) and its tempo (microseconds a beat), extrapolated from the last sample; 0 when there is no session (or no tempo) */
static int beat_now(uint32_t t, int64_t *beat_ub, int32_t *mpb_out)
{
    int64_t ub;
    int32_t mpb;
    uint32_t at, seq;
    uint8_t known;
    for (int tries = 0; tries < 3; tries++) {
        seq = s_beat_seq;
        __sync_synchronize();
        known = s_beat_known;
        ub = s_beat_ub;
        mpb = s_beat_mpb;
        at = s_beat_at_ms;
        __sync_synchronize();
        if (!(seq & 1u) && seq == s_beat_seq)
            break;
        known = 0;                     /* being written: this pass has no beat */
    }
    if (!known || mpb <= 0)
        return 0;
    *beat_ub = ub + (int64_t)(uint32_t)(t - at) * 1000 * 1000000 / mpb;   /* micro-beats: the elapsed microseconds over the microseconds a beat takes */
    *mpb_out = mpb;
    return 1;
}

int usb_lp_beat_now(uint32_t t, int64_t *beat_ub, int32_t *mpb) { return beat_now(t, beat_ub, mpb); }

/* ---- what the Digitone side (core/jank_lpdn2.h) asks of this platform ---- */

static size_t io_room(void *ctx)
{
    (void)ctx;
    return usb_midi_host_room(JLAPP_DN2);
}

static void io_send(void *ctx, const uint8_t *packets, size_t bytes)
{
    (void)ctx;
    usb_midi_host_send_to(JLAPP_DN2, packets, bytes);
}

static void io_session(void *ctx, enum jlpd2_session req)
{
    (void)ctx;
    switch (req) {                     /* the ui task starts / stops the transport (it may wait for the bridge; this task must not) */
    case JLPD2_SESSION_TOGGLE: s_transport_req = USB_LP_REQ_TOGGLE; break;
    case JLPD2_SESSION_START: s_transport_req = USB_LP_REQ_START; break;
    case JLPD2_SESSION_STOP: s_transport_req = USB_LP_REQ_STOP; break;
    default: break;
    }
}

static int io_peers(void *ctx)
{
    (void)ctx;
    return s_peers;
}

static int io_playing(void *ctx)
{
    (void)ctx;
    return bridge_is_playing();        /* (lock-free) */
}

static int io_clock_playing(void *ctx)
{
    (void)ctx;
    return midi_is_playing();
}

/* the beat now in sixteenth notes; 0 when there is no session (or no tempo) */
static int io_beat16(void *ctx, uint32_t t, uint32_t *tick16)
{
    int64_t beat;
    int32_t mpb;
    (void)ctx;
    if (!beat_now(t, &beat, &mpb) || beat < 0)
        return 0;
    *tick16 = (uint32_t)((beat * 4) / 1000000);
    return 1;
}

/* the message the pad logic left (what Launchpad 95 writes in Live's status bar): on Jank's own screen when it has one; without a screen on the Digitone's (MESSAGE, 54) */
static int io_screen(void *ctx, const char *m)
{
    (void)ctx;
    if (!uis_has_screen())
        return 0;
    uis_message(m);
    return 1;
}

/* stage 9: Jank's menu on the Digitone's screen, LINK MODE (usb_lpmenu.c; counted in hostdiag_menu) */
static void io_menu_init(void *ctx)
{
    (void)ctx;
    lpm_init();
}

static void io_menu_input(void *ctx, struct jdl *d, uint32_t t)
{
    (void)ctx;
    lpm_input(d, t);
}

static void io_menu_pump(void *ctx, struct jdl *d, uint32_t t, int live, int live_start)
{
    (void)ctx;
    lpm_pump(d, t, live, live_start);
}

static void io_menu_sync(void *ctx, const struct jdl *d)
{
    (void)ctx;
    lpm_sync(d);
}

static const struct jlpd2_io IO = {NULL, io_room, io_send, io_session, io_peers, io_playing, io_clock_playing, io_beat16, io_screen, io_menu_init, io_menu_input, io_menu_pump, io_menu_sync};

static void ensure_init(void)
{
    if (s_ready)
        return;
    jlapp_init(&s_app, jls_get(JLS_MAJOR));   /* the Digitone's Ionian (Maj) until it says otherwise; the scale page (hold Note) changes it */
    jlpd2_init(&s_d, &s_app, &IO, &g_hostdiag);   /* no Digitone yet: the Launchpad stays dark until it comes (usb_lp_attach) */
    prefs_load();                             /* the layout, octave, track pads ... as they were */
    jlprefs_from_app(&s_app, &s_prefs_saved);
    s_prefs_seen = s_prefs_saved;
    lpm_init();
    s_ready = 1;
}

void usb_lp_attach(enum jlapp_role r, const char *product)
{
    ensure_init();
    if (r == JLAPP_LPX) {
        s_m = jlx_model_find(product);  /* (the role came from the same name: jlapp_role_from_name) */
        if (!s_m)
            s_m = &jlx_models[0];
        s_app.no_vel = (uint8_t)!s_m->velocity;   /* pads that always send 127 play at the track's VEL */
        s_lpx_up = 1;
        g_hostdiag.lpx_up = 1;
        s_programmer_pending = 1;      /* sent by usb_lp_pump, after a wait and when its queue has room */
        s_setup_pending = 0;
        jlpd2_lpx_attach(&s_d);        /* live control is asked afresh with the note push */
        s_tries = 0;
        s_try_at = xTaskGetTickCount() + pdMS_TO_TICKS(ATTACH_WAIT_MS);
        ESP_LOGI(TAG, "%s", s_m->name);
    } else if (r == JLAPP_DN2) {
        jlpd2_dn2_attach(&s_d);        /* live control is asked for afresh (usb_lp_pump) */
        ESP_LOGI(TAG, "Digitone");
    }
}

void usb_lp_detach(enum jlapp_role r)
{
    ensure_init();
    if (r == JLAPP_LPX) {
        s_lpx_up = 0;
        g_hostdiag.lpx_up = 0;
        s_programmer_pending = 0;
        s_setup_pending = 0;
        jlpd2_lpx_detach(&s_d, now_ms());   /* live control asked again without the note push; its pads that were down let go */
    } else if (r == JLAPP_DN2) {
        jlpd2_dn2_detach(&s_d);        /* the Launchpad goes dark (owner 2026-11-25) */
    }
}

static void rx_lpx(const uint8_t p[4])
{
    uint8_t cin = p[0] & 0x0Fu;
    struct jlapp_act acts[JLAPP_ACTS_MAX];
    struct jlx_ev ev;
    const uint8_t msg[3] = {p[1], p[2], p[3]};
    int mode;
    size_t made;
    if (jlx_programmer_ack(s_m, p, &mode)) {   /* its answer to the Programmer mode message, or to the mode query: the mode it is in now */
        g_hostdiag.lp_mode = (uint8_t)(mode ? 2 : 1);
        if (mode && s_programmer_pending) {   /* the setup messages, then the lights (usb_lp_pump) */
            s_programmer_pending = 0;
            s_setup_pending = 1;
            g_hostdiag.programmer_acked++;
        } else if (!mode && !s_programmer_pending) {   /* it is in Live mode (it took no lights there): enter Programmer mode again */
            if (g_hostdiag.lp_reentered < UINT8_MAX)
                g_hostdiag.lp_reentered++;
            s_programmer_pending = 1;
            s_tries = 0;
            s_try_at = xTaskGetTickCount();
        }
        return;
    }
    if (cin != CIN_NOTE_ON && cin != CIN_NOTE_OFF && cin != CIN_CC)
        return;
    if (!jlx_decode(s_m, msg, &ev))
        return;
    g_hostdiag.pads++;
    jlapp_tick(&s_app, now_ms());
    made = jlapp_on_lpx_acts(&s_app, &ev, acts, JLAPP_ACTS_MAX);
    for (size_t i = 0; i < made; i++)
        jlpd2_act(&s_d, &acts[i], now_ms());
    jlpd2_deliver_messages(&s_d, now_ms());
}

/* lag measurement: how long after the Digitone's last clock tick a push came, and the gap since the last one (usb stats: hostdiag_pushlag) */
static void push_lag(void)
{
    static int64_t last_push_us;
    int64_t t = esp_timer_get_time();
    uint32_t age = s_clock_us && t - s_clock_us < 500000 ? (uint32_t)(t - s_clock_us) + 1u : 0u;
    jhd_push_lag(&g_hostdiag, age, last_push_us ? (uint32_t)(t - last_push_us) : 0u);
    last_push_us = t;
}

void usb_lp_rx(enum jlapp_role r, const uint8_t *packets, size_t n)
{
    ensure_init();
    for (size_t i = 0; i + 4u <= n; i += 4u) {
        if (r == JLAPP_LPX)
            rx_lpx(packets + i);
        else if (r == JLAPP_DN2) {
            if ((packets[i] & 0x0Fu) == 0x0Fu && packets[i + 1] == 0xF8u)
                s_clock_us = esp_timer_get_time();   /* the Digitone's clock tick: the push's lag is measured from it */
            if (jlpd2_rx(&s_d, packets + i, now_ms()) == JDL_IN_PUSH)
                push_lag();
        }
    }
}

#if JK_DN2_DAC
/* the headphone DAC's level (protocol 17, LC_DACVOL): while the Digitone took "my DAC follows VOL", the DAC is set from VOL (LIVE STATUS byte 129) and the
 * Digitone sends the cue without it, with a Launchpad too; otherwise (an older Wishes, live control off) the Digitone applies VOL itself and the DAC stays at
 * DN2DAC_START_CC, so VOL is never applied twice. Written only when it changes */
static void dac_follow_vol(void)
{
    static uint8_t s_cc = DN2DAC_START_CC;
    uint8_t cc;
    jlpd2_set_dac(&s_d, dn2dac_up());      /* the DAC role with a Launchpad too (alone it is sent anyway): LIVE ON what 0x0B */
    jlpd2_set_dacvol(&s_d, dn2dac_up());   /* (only a DAC that plays says so) */
    cc = jdl_dacvol_on(&s_d.jdl) ? jdl_cue_vol(&s_d.jdl) : DN2DAC_START_CC;
    if (cc != s_cc) {
        s_cc = cc;
        dn2dac_set_level(cc);
    }
}

/* each DAC underrun or dry DMA shows "GAP<n> DRY<n>" on the Digitone's screen for 2 s, at most every 2 s (the User, 2026-12-11) */
static void dac_show_gaps(void)
{
    static uint32_t s_under, s_dry, s_at_ms;
    struct dn2dac_stats st;
    char text[21];
    uint8_t sx[JLPD2_REQUEST_MAX];
    uint32_t now = now_ms();
    if (!jdl_is_live(&s_d.jdl) || !dn2dac_playing() || now - s_at_ms < 2000u)
        return;
    dn2dac_stats(&st);
    if (st.underruns == s_under && st.dma_dry == s_dry)
        return;
    s_at_ms = now;
    snprintf(text, sizeof text, "GAP%lu DRY%lu", (unsigned long)st.underruns, (unsigned long)st.dma_dry);
    s_under = st.underruns;
    s_dry = st.dma_dry;
    usb_lp_dn2_send(sx, jdl_message(&s_d.jdl, now, text, 20, sx, sizeof sx));
}

/* OFF until rc8 is tried: the debug log was 77 in Wishes rc7, but 77 is MOVE on the Digitone's link (a sample move on its +Drive),
 * and rc7 took our lines as MOVE (2026-12-11). Now 100 (rc8 on; earlier builds answer status 2 and are sent nothing more). Switched
 * on only after the Wishes session confirms rc8 answers 100 through the link itself, not only its handler. */
#define JK_DAC_DEBUG_LOG 0
#if JK_DAC_DEBUG_LOG
/* the DAC's counters into the Digitone's debug log (DEBUG LOG 100, core/jank_dacdbg.h): a line a second while the DAC plays and one at
 * once on an underrun or a dry DMA; read on the Mac afterwards (scripts/dacdbg.py). A Digitone without the command refuses it once. */
static void dac_debug_log(void)
{
    static uint32_t s_under, s_dry, s_at_ms;
    struct dn2dac_stats st;
    struct jdd_line l;
    uint8_t line[JDD_LINE_BYTES], sx[JDL_DEBUG_SX_MAX];
    uint32_t now = now_ms();
    int kind;
    if (!jdl_can_debug_log(&s_d.jdl) || !dn2dac_playing())
        return;
    dn2dac_stats(&st);
    kind = jdd_due(now, s_at_ms, st.underruns, s_under, st.dma_dry, s_dry);
    if (kind < 0)
        return;
    memset(&l, 0, sizeof l);
    l.kind = (uint8_t)kind;
    l.ms = now;
    l.underruns = st.underruns;
    l.dma_dry = st.dma_dry;
    l.trims_drop = st.trims_drop;
    l.trims_insert = st.trims_insert;
    l.overrun_frames = st.overrun_frames;
    usb_uac_host_counts(&l.usb_good, &l.usb_bad);
    l.gap_us = dn2dac_gap_take_us();
    l.fill = st.fill;
    l.rate_ppm = st.rate_ppm;
    s_at_ms = now;
    if (kind == JDD_UNDER)             /* one event a line: a dry DMA at the same moment goes in the next */
        s_under = st.underruns;
    else if (kind == JDD_DRY)
        s_dry = st.dma_dry;
    else {
        s_under = st.underruns;
        s_dry = st.dma_dry;
    }
    usb_lp_dn2_send(sx, jdl_debug_log(&s_d.jdl, now, line, jdd_pack(&l, line), sx, sizeof sx));
}
#endif
#endif

void usb_lp_pump(void)
{
    struct jlx_frame want;
    uint8_t out[4 * BATCH];
    size_t room, n;
    jlpd2_pump(&s_d, now_ms());       /* live control, the reads, the Digitone's queue out */
#if JK_DN2_DAC
    dac_follow_vol();
    dac_show_gaps();
#if JK_DAC_DEBUG_LOG
    dac_debug_log();
#endif
#endif
    prefs_pump(now_ms());
    if (!s_lpx_up)
        return;
    jlapp_tick(&s_app, now_ms());      /* the track overlay and the pushed notes' lights run out with it; Session held opens the colour chart */
    jlpd2_deliver_messages(&s_d, now_ms());   /* what no Launchpad press made: the chart's, a refusal the Digitone's answer revealed (RECORD, PATTERN: DN2 TOO OLD) */
    {
        static struct jlapp_act slides[JLMX_SLIDES];                 /* (every slide can be due in the same tick) */
        size_t made = jlapp_pump_acts(&s_app, slides, JLMX_SLIDES);   /* the mixer's slow faders: their MIXER SET as they move */
        for (size_t i = 0; i < made; i++)
            jlpd2_act(&s_d, &slides[i], now_ms());
    }
    room = usb_midi_host_room(JLAPP_LPX);
    if (s_programmer_pending) {        /* the whole message or none of it: a cut SysEx would leave the Launchpad in Live mode */
        if ((int32_t)(xTaskGetTickCount() - s_try_at) < 0 || room < jlx_sysex(s_m, s_m->start, NULL) / 4u)
            return;
        usb_midi_host_send_to(JLAPP_LPX, out, jlx_sysex(s_m, s_m->start, out));
        g_hostdiag.programmer_sent++;
        s_tries++;
        s_try_at = xTaskGetTickCount() + pdMS_TO_TICKS(ACK_WAIT_MS);
        if (!s_m->ack || s_tries >= ACK_TRIES) {   /* it answers nothing (the MK2), or it never answered: the setup and the lights go anyway */
            s_programmer_pending = 0;
            s_setup_pending = 1;
        }
        return;
    }
    if (s_setup_pending) {             /* Launchpad 95's two messages after Programmer mode: without them the Launchpad shows no light (jank_lpx.h) */
        if (room < jlx_sysex(s_m, s_m->setup, NULL) / 4u + RESERVE)
            return;
        if ((n = jlx_sysex(s_m, s_m->setup, out)) != 0) {   /* (the X's and Mini MK3's; the others need none) */
            usb_midi_host_send_to(JLAPP_LPX, out, n);
            g_hostdiag.setup_sent++;
        }
        s_setup_pending = 0;
        jlx_forget(&s_shown);          /* a Launchpad that just entered the mode shows nothing we know of */
        s_settle_at = xTaskGetTickCount() + pdMS_TO_TICKS(SETTLE_MS);
        s_refresh_at = s_settle_at + pdMS_TO_TICKS(REFRESH_MS);
        return;
    }
    if ((int32_t)(xTaskGetTickCount() - s_settle_at) < 0 || room <= RESERVE)
        return;
    if ((int32_t)(xTaskGetTickCount() - s_refresh_at) >= 0) {   /* all the lights again, in case one was lost; and which mode is it in? (a Launchpad in Live mode takes no lights) */
        jlx_forget(&s_shown);
        s_refresh_at = xTaskGetTickCount() + pdMS_TO_TICKS(REFRESH_MS);
        n = jlx_sysex(s_m, s_m->query, NULL) / 4u;  /* (none for the MK2: it has no mode to fall out of) */
        if (n && room >= n + RESERVE) {      /* the whole query, and the clock's reserve left: else it waits for the next refresh */
            usb_midi_host_send_to(JLAPP_LPX, out, jlx_sysex(s_m, s_m->query, out));
            return;                    /* the lights follow on the next pass: the queue has 3 packets fewer room now */
        }
    }
    jlapp_frame(&s_app, &want);
    n = jlx_diff(s_m, &s_shown, &want, out, room - RESERVE < BATCH ? room - RESERVE : BATCH);
    if (n) {
        usb_midi_host_send_to(JLAPP_LPX, out, n * 4u);
        g_hostdiag.lights_sent += (uint32_t)n;
    }
}

/* how long the client task may sleep: until the lights may start, or the next try for room; else until an event */
uint32_t usb_lp_wait_ticks(void)
{
    int32_t left;
    if (!s_lpx_up)                     /* the Digitone alone: live control is asked every second and kept by a status every 250 ms or 4 s (its answers may not come) */
        return s_d.dn2_up ? pdMS_TO_TICKS(LIVE_WAKE_MS) : portMAX_DELAY;
    if (s_programmer_pending) {        /* until the next message is due, then every RETRY_MS while it waits for room */
        left = (int32_t)(s_try_at - xTaskGetTickCount());
        if (left > 0)
            return (uint32_t)left;
        return pdMS_TO_TICKS(RETRY_MS) ? pdMS_TO_TICKS(RETRY_MS) : 1u;
    }
    if (s_setup_pending)               /* waiting for room for the setup messages */
        return pdMS_TO_TICKS(RETRY_MS) ? pdMS_TO_TICKS(RETRY_MS) : 1u;
    left = (int32_t)(s_settle_at - xTaskGetTickCount());
    if (left > 0)
        return (uint32_t)left;
    left = (int32_t)(s_refresh_at - xTaskGetTickCount());   /* settled: until the next refresh (the clock's transfers wake the task far oftener) */
    {
        /* ... but live control is asked every second, and the lights fade by the clock; a step mode's playhead moves every sixteenth (125 ms at 120 BPM): 30 ms */
        uint32_t cap = s_app.mode == JLAPP_MODE_STEP && s_app.transport ? STEP_WAKE_MS : LIVE_WAKE_MS;
        uint32_t fade = jlapp_next_light_ms(&s_app, now_ms());   /* a pushed note's light ends exactly when it should, not at the next poll */
        if (fade && fade < cap)
            cap = fade;
        if (left > (int32_t)pdMS_TO_TICKS(cap))
            left = (int32_t)pdMS_TO_TICKS(cap);
    }
    return left > 0 ? (uint32_t)left : 1u;
}
