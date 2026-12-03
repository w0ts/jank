/* SPDX-License-Identifier: GPL-3.0-only */
/* USB host mode: a Launchpad (X, Mini MK3, MK2 or Pro: core/jank_lpx.h) plays a Digitone II (Note mode) through the Digitone's live control, SysEx only: no MIDI channel, and none of the Digitone's MIDI
 * is read. The logic is core/jank_lpapp.h's and core/jank_dn2live.h's (host-tested); this is the part that owns the one state, feeds it what the two devices
 * send and puts what it makes into their queues (usb_midi_host.c). Everything here runs in that file's client task (the USB Host Library's callbacks come from it), so the
 * state needs no lock; the queues take their own. Nothing here waits: the client task also serves the clock's transfers.
 *
 * The packets for the Digitone go through a FIFO (core/jank_lpout.h) that is drained as its queue has room, so a Note Off is
 * never lost to a full queue; the Launchpad's lights are only what changed (jlx_diff), a batch at a time.
 *
 * Not verified on hardware yet: the product names the roles are told apart by, that the Digitone's sequencer notes come out of
 * its USB port, its cable number (1: the Launchpad's "MIDI" port, measured), the Launchpad taking lights SETTLE_MS after the Programmer mode message. */
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app.h"
#include "jank_dn2live.h"
#include "jank_dn2rpc.h"
#include "jank_lpapp.h"
#include "jank_lpout.h"
#include "jank_lpprefs.h"
#include "jank_prefs.h"
#include "nvs.h"
#include "jank_lpscales.h"
#include "jank_lpx.h"
#include "uiscreen.h"
#include "usb_host_mode.h"
#include "usb_lp_int.h"

/* The Launchpad X has ONE USB-MIDI streaming interface (diag: ifs:1) with TWO cables, the high nibble of every USB-MIDI packet: 0 is the "DAW" port, 1 the
 * "MIDI" port (a Mac lists them as "LPX DAW" and "LPX MIDI"). Programmer mode's lights, and its setup messages, take effect on cable 1. Measured
 * 2026-11-24: the unit sent everything on cable 0 and the LEDs stayed dark although the Launchpad answered, took the messages without an error and
 * reported Programmer mode; the same messages on the Mac's "LPX MIDI" port (cable 1) lit the pads. Each model's cable is in its jlx_model. */
#define DN2_CABLE 0u
#define RESERVE 4u                     /* packets left free in a queue that also carries the clock: the clock must not wait */
#define BATCH 16u                      /* lights per call: what fits one bulk packet */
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
#define REQUEST_MAX 40u               /* a live-control request (the longest, a MESSAGE of 20 characters: 6 + 28 + 1 bytes) */
#define CHAIN_REQUEST_MAX 96u         /* ... a CHAIN SET of 64 patterns: 6 + 79 + 1 bytes (its own buffer, in run_act only) */

static struct jlapp s_app;
static struct jlx_frame s_shown;
static const struct jlx_model *s_m = &jlx_models[0];   /* the Launchpad plugged in (usb_lp_attach) */
static struct jlo s_out;               /* for the Digitone */
static struct jdl s_jdl;               /* the Digitone's live control: pads play and select the track by SysEx, not by MIDI channel (core/jank_dn2live.h) */
static struct jd2_sx s_sx;             /* the Digitone's SysEx, put together from its packets */
static uint8_t s_was_live;             /* live control was on at the last pump: a change to on sends the current track */
static uint8_t s_ready, s_lpx_up, s_dn2_up, s_programmer_pending;   /* pending: the Launchpad has not answered the Programmer mode message yet */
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

static void ensure_init(void)
{
    if (s_ready)
        return;
    jlapp_init(&s_app, jls_get(JLS_MAJOR));   /* the Digitone's Ionian (Maj) until it says otherwise; the scale page (hold Note) changes it */
    jlapp_set_dn2(&s_app, 0);                 /* no Digitone yet: the Launchpad stays dark until it comes (usb_lp_attach) */
    prefs_load();                             /* the layout, octave, track pads ... as they were */
    jlprefs_from_app(&s_app, &s_prefs_saved);
    s_prefs_seen = s_prefs_saved;
    jlo_init(&s_out);
    jdl_init(&s_jdl);
    lpm_init();
    jd2_sx_init(&s_sx);
    s_ready = 1;
}

static int64_t s_clock_us;             /* when the Digitone's last MIDI clock tick arrived (esp_timer, us) */
static uint32_t now_ms(void) { return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS); }

/* the waiting packets go out as far as the Digitone's queue has room (beyond the clock's reserve) */
static void dn2_drain(void)
{
    uint8_t out[4 * BATCH];
    size_t room = usb_midi_host_room(JLAPP_DN2), n;
    if (!s_dn2_up || room <= RESERVE)
        return;
    n = jlo_drain(&s_out, room - RESERVE < BATCH ? room - RESERVE : BATCH, out);
    if (n)
        usb_midi_host_send_to(JLAPP_DN2, out, 4u * n);
}

/* a live-control request (a whole SysEx) for the Digitone, all of it or none: a cut SysEx would leave its parser waiting for an end. 1 when it went into the FIFO */
static int dn2_try_sysex(const uint8_t *sx, size_t n)
{
    uint8_t pk[4];
    if (!s_dn2_up || !n || JD2_SYSEX_PACKETS(n) > JLO_PACKETS - jlo_count(&s_out))
        return 0;
    g_hostdiag.live_asked++;
    for (size_t k = 0; jd2_sysex_packet(DN2_CABLE, sx, n, k, pk); k++)   /* a packet at a time: no buffer for a long one (a JANK PAGE is up to 91 packets) */
        if (!jlo_push(&s_out, pk))
            ESP_LOGW(TAG, "packets for the Digitone: FIFO full");
    dn2_drain();
    return 1;
}

/* ... g_hostdiag.live_dropped counts the ones that found no room; with no Digitone there is nobody to play and it is dropped */
static void dn2_send_sysex(const uint8_t *sx, size_t n)
{
    if (s_dn2_up && n && !dn2_try_sysex(sx, n))
        g_hostdiag.live_dropped++;
}

int usb_lp_dn2_try(const uint8_t *sx, size_t n) { return dn2_try_sysex(sx, n); }
void usb_lp_dn2_send(const uint8_t *sx, size_t n) { dn2_send_sysex(sx, n); }

static volatile uint8_t s_transport_req;   /* enum usb_lp_req (app.h): what the ui task is to do with Jank's session */
static volatile uint8_t s_peers;           /* the ui task's count of Link / Jank radio peers, more than 0 (usb_lp_peers_feed) */
static volatile uint8_t s_dn2_leads;       /* the Digitone leads the transport (no peers, its TRANSPORT answered): no clock is forced on for it */

int usb_lp_transport_request(void)
{
    int r = s_transport_req;
    s_transport_req = USB_LP_REQ_NONE;
    return r;
}

void usb_lp_peers_feed(int peers) { s_peers = (uint8_t)(peers != 0); }

int usb_lp_dn2_leads(void) { return s_dn2_leads; }

int usb_lp_peers(void) { return s_peers; }

void usb_lp_session(int req) { s_transport_req = (uint8_t)req; }

/* what Jank's session must do because the Digitone's own keys started / stopped it while Link leads (jank_lptrans.h): the ui task does it */
static void follow_dn2(int req)
{
    if (req == JLTR_NO_REQUEST)
        return;
    s_transport_req = req ? USB_LP_REQ_START : USB_LP_REQ_STOP;
    g_hostdiag.tr_follows++;
}

/* what a pad press or a button asks of the Digitone: always live control (SysEx), never a MIDI channel (jank_lpapp.h). A request that cannot be made (live
 * control is not on any more) is dropped: the Digitone ends the notes of a lapsed lease itself */
/* Jank's clock sent a MIDI Stop (its ticker stopped playing): while Link leads, the Digitone it reached is PAUSED by it; TRANSPORT STOP follows JLTR_STOP_FOLLOW_MS later
 * so it ends stopped, as its own STOP key (owner 2026-11-25; core/jank_lptrans.h jltr_stop_follows) */
static void stop_follow(uint32_t t, int live, uint8_t *sx, size_t cap)
{
    static uint8_t was_playing, pending;
    static uint32_t stop_ms;
    int playing = midi_is_playing();
    if (was_playing && !playing) {
        pending = 1;
        stop_ms = t;
    }
    if (playing)
        pending = 0;
    was_playing = (uint8_t)(playing != 0);
    if (pending && t - stop_ms >= JLTR_STOP_FOLLOW_MS) {
        size_t n = 0;
        pending = 0;
        if (jltr_stop_follows(&s_app.tr, live))
            n = jdl_transport(&s_jdl, t, JDL_TR_STOP, sx, cap);
        g_hostdiag.tr_stop_follows += n != 0;
        dn2_send_sysex(sx, n);
    }
}

#define STEP_AFTER_WRITE_MS 60u        /* a STEP / LOOP write is read back this long after it (once) */
static uint32_t s_kick_at;             /* when that read is due */
static uint8_t s_kick_on;              /* it is pending */
static uint32_t s_grid_at;             /* a GRID SET is read back (once) when this is due */
static uint8_t s_grid_on, s_grid_track;

static void run_act(const struct jlapp_act *act)
{
    uint8_t sx[REQUEST_MAX];
    size_t n = 0;
    uint32_t t = now_ms();
    switch (act->kind) {
    case JLAPP_ACT_NOTE_ON:
    case JLAPP_ACT_NOTE_OFF:
        n = act->kind == JLAPP_ACT_NOTE_ON ? jdl_play(&s_jdl, t, act->track, JDL_PLAY_ON, act->note, act->vel, sx, sizeof sx)
                                           : jdl_play(&s_jdl, t, act->track, JDL_PLAY_OFF, act->note, 0, sx, sizeof sx);
        g_hostdiag.live_plays += n != 0;
        break;
    case JLAPP_ACT_TRACK_ON:           /* the track's own default note */
        n = jdl_play(&s_jdl, t, act->track, JDL_PLAY_DEFAULT, 0, 0, sx, sizeof sx);
        g_hostdiag.live_plays += n != 0;
        break;
    case JLAPP_ACT_TRACK_OFF:          /* note 255: the track's own default note again */
        n = jdl_play(&s_jdl, t, act->track, JDL_PLAY_OFF, 255, 0, sx, sizeof sx);
        g_hostdiag.live_plays += n != 0;
        break;
    case JLAPP_ACT_SELECT:
        n = jdl_track(&s_jdl, t, act->track, sx, sizeof sx);
        g_hostdiag.live_selects += n != 0;
        break;
    case JLAPP_ACT_STEP:               /* a trig set or cleared, a note set, a note added to the chord (the Digitone's STEP) */
        n = jdl_step_edit(&s_jdl, t, act->track, act->step, (enum jdl_step_op)act->op, act->note, act->vel, act->op >= JDL_STEP_ADD ? 255u : act->len, sx, sizeof sx);   /* (a chord op's len is the core's undo flag, not the wire's) */
        g_hostdiag.live_edits += n != 0;
        if (n) {
            s_kick_at = t + STEP_AFTER_WRITE_MS;
            s_kick_on = 1;
        }
        break;
    case JLAPP_ACT_STEP_MUTE:          /* Mute held + a step pad: that step's trig mute (STEP MUTE, 75, dn2-wishes lpcmd: a build without it refuses once, then none is sent), read back like a STEP write */
        n = jdl_step_mute(&s_jdl, t, act->track, act->step, act->op, sx, sizeof sx);
        g_hostdiag.live_edits += n != 0;
        if (n) {
            s_kick_at = t + STEP_AFTER_WRITE_MS;
            s_kick_on = 1;
        }
        break;
    case JLAPP_ACT_GRID:               /* scene 3: the track's step division (GRID SPEED, 73, dn2-wishes lpcmd; a build without it refuses once, then none is sent). Its answer still shows the old value: read back a little later */
        n = jdl_grid_set(&s_jdl, t, act->track, act->note, sx, sizeof sx);
        if (n) {
            s_grid_at = t + STEP_AFTER_WRITE_MS;
            s_grid_on = 1;
            s_grid_track = act->track;
        }
        break;
    case JLAPP_ACT_SCALE:              /* the Launchpad's scale or key: the Digitone follows (SCALE SET, stage 6; an older build refuses once and the scale stays the Launchpad's) */
        n = jdl_scale_set(&s_jdl, t, act->note, act->vel, sx, sizeof sx);
        g_hostdiag.live_scale_sets += n != 0;
        break;
    case JLAPP_ACT_MIX:                /* a mixer fader (MIXER SET, stage 6) */
        n = jdl_mixer_set(&s_jdl, t, act->track, (enum jdl_mix_param)act->op, act->vel, sx, sizeof sx);
        g_hostdiag.live_mixer_sets += n != 0;
        break;
    case JLAPP_ACT_MUTE:               /* a mute / solo column: the whole new mask (MUTE SET, stage 6) */
        n = jdl_mute_set(&s_jdl, t, act->op, (uint16_t)(act->note | ((unsigned)act->step << 8)), sx, sizeof sx);
        g_hostdiag.live_mixer_sets += n != 0;
        break;
    case JLAPP_ACT_CUE:                /* the Mixer overview's cue pad: the one cued track (CUE SET, 76, protocol 14 only: untested on a Digitone; nothing goes to an older one) */
        n = jdl_cue_set(&s_jdl, t, act->vel, (uint16_t)(act->note | ((unsigned)act->step << 8)), sx, sizeof sx);
        g_hostdiag.live_mixer_sets += n != 0;
        break;
    case JLAPP_ACT_RECORD:             /* the Record button: the Digitone's own live record (RECORD, 58) */
        n = jdl_record(&s_jdl, t, act->vel ? 1u : 0u, sx, sizeof sx);
        break;
    case JLAPP_ACT_LOOP: {             /* the step modes' loop selector (v2, in steps): first the clip's new length when the range reaches past it (LENGTH, 69, provisional; the pattern's, every track:
                                        * the Digitone has no loop of its own for each track), then the loop (LOOP, 68, provisional; one for the whole pattern, whatever the track) */
        if (act->len) {
            n = jdl_length(&s_jdl, t, act->op ? act->track : JDL_LENGTH_ALL, act->len, sx, sizeof sx);
            dn2_send_sysex(sx, n);
        }
        n = jdl_loop(&s_jdl, t, act->note, act->vel, sx, sizeof sx);
        if (n) {
            s_kick_at = t + STEP_AFTER_WRITE_MS;
            s_kick_on = 1;
        }
        break;
    }
    case JLAPP_ACT_PATTERN:            /* a Session page pad: the Digitone cues that pattern (PATTERN, 60, provisional; a build without it refuses once and no more go) */
        n = jdl_pattern(&s_jdl, t, act->note, act->vel, sx, sizeof sx);
        g_hostdiag.live_pat_cues += n != 0;
        break;
    case JLAPP_ACT_ERASE:            /* the Delete button held / let go: the Digitone erases that track's steps on its own playhead (LIVE ERASE) */
        n = jdl_erase(&s_jdl, t, act->vel ? (uint16_t)(1u << act->track) : 0u, sx, sizeof sx);
        break;
    case JLAPP_ACT_TRANSPORT:          /* the ui task starts / stops the transport (it may wait for the bridge; this task must not) */
        s_transport_req = USB_LP_REQ_TOGGLE;
        return;
    case JLAPP_ACT_DN2_TRANSPORT:      /* the Digitone leads (no peers): its own PLAY / STOP (TRANSPORT, 61, provisional); Jank's session and clock are not touched */
        n = jdl_transport(&s_jdl, t, act->vel, sx, sizeof sx);
        g_hostdiag.tr_sent += n != 0;
        break;
    case JLAPP_ACT_CHAIN: {            /* the Session page's chain (CHAIN, 59, provisional): SET the list built, or CLEAR */
        static uint8_t big[CHAIN_REQUEST_MAX];   /* (static: the client task's stack is small; only this task sends) */
        size_t k;
        const uint8_t *list = jlapp_chain_list(&s_app, &k);
        n = act->vel == JDL_CHAIN_SET ? jdl_chain_set(&s_jdl, t, list, k, big, sizeof big) : jdl_chain_clear(&s_jdl, t, big, sizeof big);
        g_hostdiag.chain_sent += n != 0;
        dn2_send_sysex(big, n);
        return;
    }
    default:
        return;
    }
    dn2_send_sysex(sx, n);
}

/* what live control is now, for the diag and for the pad logic (what a press can do, what the lights go by, whether FOLLOW can run) */
static void sync_live(void)
{
    g_hostdiag.live_state = s_jdl.state;
    g_hostdiag.live_play = s_jdl.play_ok;
    g_hostdiag.dn2_proto = s_jdl.st.valid ? s_jdl.st.proto : 0;   /* the Digitone's own counters, to tell where a missing push is lost */
    g_hostdiag.dn2_push = s_jdl.st.push;
    g_hostdiag.dn2_lease = s_jdl.st.lease;
    g_hostdiag.dn2_made = s_jdl.st.made;
    g_hostdiag.dn2_sent = s_jdl.st.sent;
    g_hostdiag.dn2_lost = s_jdl.st.lost;
    g_hostdiag.dn2_dropped = s_jdl.st.dropped;
    g_hostdiag.dn2_pushmsgs = s_jdl.st.msgs;
    g_hostdiag.dn2_waited = s_jdl.st.waited;      /* passes the Digitone held a push for room in its USB ring */
    g_hostdiag.live_msg_ok = s_jdl.msg_ok;
    memcpy(g_hostdiag.rate_cls, s_jdl.stat.cls, sizeof g_hostdiag.rate_cls);   /* the request rate (hostdiag_rate) */
    memcpy(g_hostdiag.rate_st, s_jdl.stat.st, sizeof g_hostdiag.rate_st);
    g_hostdiag.rate_tmo = s_jdl.stat.timeouts;
    g_hostdiag.rate_last = s_jdl.stat.last;
    g_hostdiag.rate_peak = s_jdl.stat.peak;
    g_hostdiag.rate_10x10 = jdl_stat_mean10x10(&s_jdl.stat);
    jlapp_set_mixer_writes(&s_app, s_jdl.mix_set_ok);
    jlapp_set_record(&s_app, s_jdl.record_ok, s_jdl.st.rec_valid, s_jdl.st.rec_bits, s_jdl.record_busy);
    jlapp_set_step_busy(&s_app, s_jdl.step_busy);      /* Record held: the clear's STEP writes the Digitone refused (queue full) go again */
    jlapp_set_patterns(&s_app, s_jdl.patterns_ok, s_jdl.pattern_ok);
    jlapp_set_stage8(&s_app, s_jdl.transport_ok, s_jdl.chain_ok);
    jlapp_set_chord_add(&s_app, s_jdl.chord_ok);   /* (STEP ops 3 / 4, add / remove a note to the chord: a Digitone build without them refuses once, then a hold takes its first key as one note) */
    jlapp_set_grid_ok(&s_app, s_jdl.grid_ok);   /* (GRID SPEED, 73: a build without it leaves scene 3 dark) */
    jlapp_set_step_mute(&s_app, s_jdl.mute_ok);   /* (STEP MUTE, 75: a build without it says NO STEP MUTE) */
    jlapp_set_step_notes(&s_app, s_jdl.notes_ok);   /* (STEP NOTES, 74: the chord gesture reads the held step's notes) */
    jlapp_set_chord_refused(&s_app, s_jdl.chord_full);   /* (a Digitone that has them refused one as a full chord: CHORD FULL) */
    jlapp_set_loop_unit(&s_app, s_jdl.loop_ok, 0, JDL_STEPS_MAX, s_jdl.length_ok);   /* (the Digitone's loop is one for the whole pattern; its patterns reach 128 steps, LENGTH lengthens them) */
    jlapp_set_loop_whole(&s_app, 1);                  /* (its page-set routine plays a range wrongly unless the steps divide the length) */
    jlapp_set_peers(&s_app, s_peers);
    s_dn2_leads = (uint8_t)jlapp_dn2_leads(&s_app);
    g_hostdiag.tr_ok = s_jdl.transport_ok;
    g_hostdiag.chain_ok = s_jdl.chain_ok;
    g_hostdiag.tr_peers = s_peers;
    g_hostdiag.pat_reads_ok = s_jdl.patterns_ok;
    g_hostdiag.pat_cue_ok = s_jdl.pattern_ok;
    g_hostdiag.scale_ok = s_jdl.scale_ok;
    g_hostdiag.scale_set_ok = s_jdl.scale_set_ok;
    g_hostdiag.live_step_busy = s_jdl.step_busy;
    g_hostdiag.live_step_refused = s_jdl.step_refused;
    jlapp_set_live(&s_app, s_jdl.state, s_jdl.play_ok, jdl_can_read_track(&s_jdl));
}

/* the message the pad logic left (what Launchpad 95 writes in Live's status bar): on Jank's own screen when it has one; without a screen on the Digitone's (live control
 * MESSAGE, 54, a box of about a second over its page: stage 5; a build without it refuses once and nothing more is sent). A message made while live control is not up
 * (the "why the pads do not play" ones) has no way to be shown and is dropped. */
static void deliver_messages(void)
{
    char m[JLAPP_MSG_MAX];
    uint8_t sx[REQUEST_MAX];
    size_t n;
    if (!jlapp_take_message(&s_app, m, sizeof m))
        return;
    g_hostdiag.live_msgs++;
    if (uis_has_screen()) {
        uis_message(m);
        return;
    }
    n = jdl_message(&s_jdl, now_ms(), m, 0, sx, sizeof sx);   /* duration 0: the Digitone's own second */
    g_hostdiag.live_msgs_sent += n != 0;
    dn2_send_sysex(sx, n);
}

/* a whole SysEx from the Digitone: an answer to a live-control request (moves its state), or the push of the notes it is playing (lights) */
static void dn2_sysex(void)
{
    static struct jdl_note notes[JDL_NOTES_MAX];
    size_t count;
    int track;
    enum jdl_in k = jdl_input(&s_jdl, s_sx.buf, s_sx.n, notes, &count);
    if (k == JDL_IN_REPLY) {
        static struct jdl_page page;
        static struct jdl_step_notes snotes;
        static struct jdl_mixer mixer;
        struct jdl_scale scale;
        struct jdl_patterns bank;
        struct jdl_pattern cue;
        static struct jdl_chain chain;
        g_hostdiag.live_replies++;
        track = jdl_take_active(&s_jdl);           /* FOLLOW: the answer to an active-track read */
        if (track >= 0) {
            jlapp_tick(&s_app, now_ms());
            jlapp_on_active_track(&s_app, (unsigned)track);
        }
        if (jdl_take_page(&s_jdl, &page)) {        /* a step mode: a page of the current track */
            jlapp_tick(&s_app, now_ms());
            jlapp_on_page(&s_app, &page);
        }
        {
            struct jdl_grid grid;
            if (jdl_take_grid(&s_jdl, &grid)) {        /* a GRID read's answer: the track's division (the answer to a SET shows the old one and is not taken) */
                jlapp_tick(&s_app, now_ms());
                jlapp_on_grid(&s_app, grid.track, grid.grid, grid.mode);
            }
        }
        if (jdl_take_step_notes(&s_jdl, &snotes)) {   /* STEP NOTES' answer: every note of the held step */
            jlapp_tick(&s_app, now_ms());
            jlapp_on_step_notes(&s_app, &snotes);
        }
        {
            uint8_t start, len;
            if (jdl_take_loop(&s_jdl, &start, &len)) {   /* LOOP's answer: the loop now in force */
                jlapp_tick(&s_app, now_ms());
                jlapp_on_loop(&s_app, start, len);
            }
        }
        if (jdl_take_mixer(&s_jdl, &mixer)) {      /* the mixer screen: the faders follow the Digitone's values */
            jlapp_tick(&s_app, now_ms());
            jlapp_on_mixer(&s_app, &mixer);
        }
        if (jdl_take_patterns(&s_jdl, &bank)) {     /* the Session page: a bank's patterns, and the playing one */
            jlapp_on_patterns(&s_app, &bank);
            g_hostdiag.dn2_pattern = bank.playing;
        }
        {
            struct jdl_live7 l7;
            int tr = jdl_take_transport(&s_jdl);
            jlapp_tick(&s_app, now_ms());
            if (tr >= 0) {                          /* TRANSPORT's answer: the Digitone's transport (stage 8) */
                g_hostdiag.dn2_tr = (uint8_t)tr;
                follow_dn2(jlapp_on_dn2_transport(&s_app, tr));
            }
            if (jdl_take_live7(&s_jdl, &l7)) {      /* a protocol-7 status: its transport, the playing and next patterns, the chain's count */
                g_hostdiag.dn2_tr = l7.transport;
                g_hostdiag.dn2_pattern = l7.playing;
                follow_dn2(jlapp_on_live7(&s_app, &l7));
            }
            if (jdl_take_chain(&s_jdl, &chain))     /* the Session page's chain (CHAIN, 59) */
                jlapp_on_chain(&s_app, &chain);
        }
        if (jdl_take_pattern(&s_jdl, &cue)) {       /* ... the playing and the next pattern (PATTERN, 60) */
            jlapp_on_pattern(&s_app, &cue);
            g_hostdiag.dn2_pattern = cue.playing;
        }
        if (jdl_take_scale(&s_jdl, &scale)) {      /* the Digitone's scale (and, from protocol 5, its root): the Launchpad follows when it changes */
            jlapp_tick(&s_app, now_ms());
            jlapp_on_dn2_scale(&s_app, scale.index, scale.has_root, scale.root);
            g_hostdiag.dn2_scale = scale.index;
            g_hostdiag.dn2_root = scale.root;
            g_hostdiag.dn2_root_known = scale.has_root;
        }
    } else if (k == JDL_IN_IGNORED) {
        g_hostdiag.live_ignored++;
        g_hostdiag.live_ign_len = (uint16_t)s_sx.n;
    } else if (k == JDL_IN_PUSH) {
        g_hostdiag.live_pushes++;
        {   /* lag measurement: how long after the Digitone's last clock tick this push came, and the gap since the last one (usb stats: hostdiag_pushlag) */
            static int64_t last_push_us;
            int64_t t = esp_timer_get_time();
            uint32_t age = s_clock_us && t - s_clock_us < 500000 ? (uint32_t)(t - s_clock_us) + 1u : 0u;
            jhd_push_lag(&g_hostdiag, age, last_push_us ? (uint32_t)(t - last_push_us) : 0u);
            last_push_us = t;
        }
        g_hostdiag.live_notes += (uint32_t)count;
        jlapp_tick(&s_app, now_ms());
        jlapp_on_push(&s_app, notes, count);
    }
    lpm_input(&s_jdl, now_ms());       /* stage 9: the keys, OPEN, a LINK REQUEST (usb_lpmenu.c; counted in hostdiag_menu) */
    sync_live();
    lpm_sync(&s_jdl);
}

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

/* the beat now in sixteenth notes; 0 when there is no session (or no tempo) */
static int beat_sixteenths(uint32_t t, uint32_t *tick16)
{
    int64_t beat;
    int32_t mpb;
    if (!beat_now(t, &beat, &mpb) || beat < 0)
        return 0;
    *tick16 = (uint32_t)((beat * 4) / 1000000);
    return 1;
}

static uint32_t s_read_ms;             /* the last active-track read (FOLLOW) */
static uint32_t s_page_ms;             /* the last read of the step pages */
static uint32_t s_scale_ms;            /* the last read of the Digitone's scale */
static uint32_t s_mixer_ms;            /* the last read of the Digitone's mixer */
#define SCALE_POLL_MS 1000u            /* ... every second: the header and one short name, about 20 bytes of data */
#define STEP_URGENT_MS 60u             /* ... right after a track or page switch, until its pages are in (at most STEP_URGENT_TRIES reads, then back to the slow rate) */
#define STEP_URGENT_TRIES 6u
static uint32_t s_seen_pages_ms;       /* the step modes' last page seen by the pump */
static uint8_t s_urgent_tries;         /* urgent page reads since a page last came */
#define STEP_STALE_MS 100u             /* a pushed note on a step the page shows empty re-reads the pages, at most this often */
static uint32_t s_stale_ms;
static uint8_t s_was_urgent;
#define STEP_READ_MS 1000u            /* (slow fallback) a step mode reads its two pages this often (each answer is 104 data bytes); a press shows at once, the next read confirms it */
#define SESSION_REQS_MAX 5u            /* the Session page's requests in one pass: at most the chain, the playing bank, the PATTERN read and one bank again (jlss_due) */
#define TR_READ_MS 500u                /* the Digitone's transport is read this often while it leads and its status does not carry it (protocol < 7) */
static uint32_t s_tr_ms;
static uint8_t s_chg_mix;              /* protocol 11: the mute / solo counter moved; read MIXER at the next pass the screen needs it */

/* live control is asked for, and kept up, while there is a Digitone: with a Launchpad, and alone too (owner 2026-11-26: Jank's menu and LINK MODE need no Launchpad;
 * alone, LIVE ON asks for no note push). The Launchpad's own requests go only while it is there: once live control answers, the Digitone's active track is made the
 * one the pads are on and PLAY is probed; while FOLLOW is on the Digitone's active track is read every JLAPP_FOLLOW_MS; the step pages, the mixer, the Session page,
 * the scale. The transport rule (TRANSPORT probed, the TRANSPORT STOP after Jank's Stop while Link leads) runs either way */
static void live_pump(void)
{
    uint8_t sx[REQUEST_MAX];
    size_t n;
    uint32_t t = now_ms();
    int live;
    if (!s_dn2_up)
        return;
    jdl_want_push(&s_jdl, s_lpx_up);
    dn2_send_sysex(sx, jdl_poll(&s_jdl, t, sx, sizeof sx));
    live = jdl_is_live(&s_jdl);
    sync_live();
    if (live && !s_was_live && s_lpx_up) {   /* (a Launchpad that comes later starts live control afresh: usb_lp_attach) */
        n = jdl_track(&s_jdl, t, s_app.n.track, sx, sizeof sx);
        g_hostdiag.live_selects += n != 0;
        dn2_send_sysex(sx, n);
    }
    if (live && s_lpx_up) {            /* once per connection: does this Digitone have PLAY? known before the first press (the reply comes within a few ms) */
        n = jdl_probe_play(&s_jdl, t, sx, sizeof sx);
        g_hostdiag.live_plays += n != 0;
        dn2_send_sysex(sx, n);
    }
    if (live && s_lpx_up) {            /* once per connection: GRID SPEED (73) is read, which tells whether this Digitone has the dn2-wishes lpcmd commands and gives the division before the first press */
        n = jdl_probe_grid(&s_jdl, t, s_app.n.track, sx, sizeof sx);
        dn2_send_sysex(sx, n);
    }
    if (live) {                        /* ... and TRANSPORT (stage 8): who leads is known before the first start / stop */
        n = jdl_probe_transport(&s_jdl, t, sx, sizeof sx);
        g_hostdiag.tr_sent += n != 0;
        dn2_send_sysex(sx, n);
    }
    lpm_pump(&s_jdl, t, live, live && !s_was_live);   /* stage 9: the JANK page, LINK MODE (usb_lpmenu.c) */
    jlapp_tick(&s_app, t);
    s_was_live = (uint8_t)live;
    jlapp_set_transport(&s_app, bridge_is_playing());   /* (lock-free) the start / stop scene button's light, and the lower quadrant's rule */
    stop_follow(t, live, sx, sizeof sx);
    if (!s_lpx_up)
        return;                        /* the rest is the Launchpad's */
    {
        uint32_t tick16 = 0;
        int known = beat_sixteenths(t, &tick16);
        jlapp_set_beat(&s_app, known, tick16);          /* the step modes' playhead */
    }
    if (s_app.step.pages_ms != s_seen_pages_ms) {   /* a page came: the urgent reads have worked */
        s_seen_pages_ms = s_app.step.pages_ms;
        s_urgent_tries = 0;
    }
    /* a step mode: the pages on the top rows, of the current track. Nothing waits on a timer for what the User did or the Digitone pushed (no global gap): a track or page
     * switch reads at once (then every STEP_URGENT_MS, STEP_URGENT_TRIES times, until the pages are in: a Digitone that never answers must not be asked 16 times a second);
     * a STEP / LOOP write is read back STEP_AFTER_WRITE_MS later (the Digitone applies it at its next pass); a pushed note on a step the page shows empty (set on the Digitone)
     * reads at once, at most every STEP_STALE_MS; else STEP_READ_MS is only the slow fallback (the Digitone pushes no step changes) */
    {
        int urgent = jlapp_step_urgent(&s_app), due = 0;
        unsigned chg = live ? jdl_take_changes(&s_jdl) : 0u;   /* protocol 11: what the last statuses showed changed */
        s_chg_mix |= (uint8_t)((chg & JDL_CHG_MIX) != 0u);
        if (chg & JDL_CHG_STEPS)
            due = 1;                   /* a Digitone-side edit: read at once, no timer */
        if (live && jlapp_step_stale(&s_app) && t - s_stale_ms >= STEP_STALE_MS) {
            s_stale_ms = t;
            due = 1;
        }
        if (s_kick_on && (int32_t)(t - s_kick_at) >= 0) {
            s_kick_on = 0;
            due = 1;
        }
        if (urgent && s_urgent_tries < STEP_URGENT_TRIES && (!s_was_urgent || t - s_page_ms >= STEP_URGENT_MS))
            due = 1;
        if (t - s_page_ms >= jdl_fallback_ms(&s_jdl, STEP_READ_MS, JDL_STEPS_FALLBACK_MS))
            due = 1;
#if JLAPP_RECHOLD && !JLAPP_RECHOLD_UNIT
        if ((s_app.rh_state == JLAPP_RH_RING || s_app.rh_state == JLAPP_RH_CLEARING) && t - s_page_ms >= 400u)
            due = 1;                   /* a Record hold's scan of the track's pages (the clear waits for it) */
#endif
        s_was_urgent = (uint8_t)urgent;
        if (live && due) {
            uint8_t pages[JLST_WANT_MAX];
            size_t k = jlapp_step_wanted(&s_app, pages);
            if (urgent)
                s_urgent_tries++;
            for (size_t i = 0; i < k; i++) {
                n = jdl_steps_read(&s_jdl, t, s_app.n.track, pages[i], sx, sizeof sx);
                g_hostdiag.live_pagereads += n != 0;
                dn2_send_sysex(sx, n);
            }
            s_page_ms = t;
        }
    }
    {                                  /* the track's division: read back after a press, and once after a track switch in per-track mode (never periodic) */
        uint8_t gt;
        if (live && s_grid_on && (int32_t)(t - s_grid_at) >= 0) {
            s_grid_on = 0;
            n = jdl_grid_read(&s_jdl, t, s_grid_track, sx, sizeof sx);
            dn2_send_sysex(sx, n);
        } else if (live && jlapp_grid_due(&s_app, &gt)) {
            n = jdl_grid_read(&s_jdl, t, gt, sx, sizeof sx);
            dn2_send_sysex(sx, n);
        }
    }
    {                                  /* the chord gesture's held step: its notes are read once when the hold starts and once after each key (STEP NOTES, 74; never periodic) */
        uint8_t nt, ns;
        if (live && jlapp_step_notes_due(&s_app, &nt, &ns)) {
            n = jdl_step_notes_read(&s_jdl, t, nt, ns, sx, sizeof sx);
            dn2_send_sysex(sx, n);
        }
    }
    if (jlapp_following(&s_app) && !jdl_proto11(&s_jdl) && t - s_read_ms >= JLAPP_FOLLOW_MS) {
        n = jdl_track_read(&s_jdl, t, sx, sizeof sx);
        s_read_ms = t;
        g_hostdiag.live_reads += n != 0;
        dn2_send_sysex(sx, n);
    }
    {
        static uint8_t mixer_was;
        int want = jlapp_mixer_wanted(&s_app) || jlapp_masks_wanted(&s_app);
        if (want && !mixer_was) {
            s_mixer_ms = t - JLMX_READ_MS;   /* the screen was just opened: the first read goes at once */
            s_chg_mix = 1;
        }
        mixer_was = (uint8_t)want;
    }
    if ((jlapp_mixer_wanted(&s_app) || jlapp_masks_wanted(&s_app)) && (s_chg_mix || t - s_mixer_ms >= jdl_mixer_fallback_ms(&s_jdl, JLMX_READ_MS))) {   /* (protocol 11: the mute / solo counter, protocol 12 the mixer counter too; the 2 s / 5 s fallback) */
        s_chg_mix = 0;   /* the mixer screen is on (or Note / a step mode: Mute and Solo need the masks): the Digitone's values, 106 bytes, every 300 ms */
        n = jdl_mixer_read(&s_jdl, t, sx, sizeof sx);
        s_mixer_ms = t;
        g_hostdiag.live_mixer_reads += n != 0;
        dn2_send_sysex(sx, n);
    }
    if (live && jlapp_dn2_leads(&s_app) && !s_jdl.st.p7_valid && t - s_tr_ms >= TR_READ_MS) {   /* the Digitone leads but its status has no transport (protocol 6): read it */
        n = jdl_transport(&s_jdl, t, JDL_TR_READ, sx, sizeof sx);
        s_tr_ms = t;
        g_hostdiag.tr_sent += n != 0;
        dn2_send_sysex(sx, n);
    }
    if (live) {                        /* the Session page is shown: every bank once when it opens, then the playing pattern's bank every 500 ms (jank_lpsess.h); closed: nothing */
        struct jlss_req r;
        for (unsigned k = 0; k < SESSION_REQS_MAX && jlapp_session_due(&s_app, &r); k++) {
            if (r.kind == JLSS_REQ_BANK) {
                n = jdl_patterns_read(&s_jdl, t, r.bank, sx, sizeof sx);
                g_hostdiag.live_pat_reads += n != 0;
            } else if (r.kind == JLSS_REQ_CHAIN_READ) {
                n = jdl_chain_read(&s_jdl, t, r.bank, sx, sizeof sx);
                g_hostdiag.chain_sent += n != 0;
            } else {
                n = jdl_pattern(&s_jdl, t, 0, JDL_PATTERN_READ, sx, sizeof sx);
                g_hostdiag.live_pat_cues += n != 0;
            }
            dn2_send_sysex(sx, n);
        }
    }
    if (live && (s_app.mode == JLAPP_MODE_NOTE || s_app.mode == JLAPP_MODE_STEP) && t - s_scale_ms >= SCALE_POLL_MS) {   /* (only where the pads show it) */   /* the Digitone's scale (and root): a cheap header-only read, once a second */
        n = jdl_scale_read(&s_jdl, t, sx, sizeof sx);
        s_scale_ms = t;
        g_hostdiag.live_scale_reads += n != 0;
        dn2_send_sysex(sx, n);
    }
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
        jdl_restart(&s_jdl);           /* live control is asked afresh with the note push (what the Digitone said of its protocol is kept) */
        lpm_init();                    /* (the JANK page: the Digitone says again whether it is open) */
        lpm_sync(&s_jdl);
        s_was_live = 0;
        s_tries = 0;
        s_try_at = xTaskGetTickCount() + pdMS_TO_TICKS(ATTACH_WAIT_MS);
        ESP_LOGI(TAG, "%s", s_m->name);
    } else if (r == JLAPP_DN2) {
        s_dn2_up = 1;
        g_hostdiag.dn2_up = 1;
        jlapp_set_dn2(&s_app, 1);
        jlo_clear(&s_out);
        jdl_restart(&s_jdl);           /* live control is asked for afresh (usb_lp_pump) */
        lpm_init();
        lpm_sync(&s_jdl);
        jd2_sx_init(&s_sx);
        ESP_LOGI(TAG, "Digitone");
    }
}

void usb_lp_detach(enum jlapp_role r)
{
    ensure_init();
    if (r == JLAPP_LPX) {
        struct jlapp_act off[JLAPP_PADS + JLN_TRACKS + 1u];   /* (+ the Delete button's end) */
        s_lpx_up = 0;
        g_hostdiag.lpx_up = 0;
        s_programmer_pending = 0;
        s_setup_pending = 0;
        jdl_reask(&s_jdl);             /* no Launchpad any more: live control is asked again without the note push (a Digitone of protocol 15 or later: as the DAC's) */
        /* its pads that were down end their notes: nothing stays sounding on the Digitone */
        for (size_t i = 0, n = jlapp_release_acts(&s_app, off, JLAPP_PADS + JLN_TRACKS + 1u); i < n; i++)
            run_act(&off[i]);
    } else if (r == JLAPP_DN2) {
        s_dn2_up = 0;
        g_hostdiag.dn2_up = 0;
        jlapp_set_dn2(&s_app, 0);      /* the Launchpad goes dark (owner 2026-11-25) */
        jlo_clear(&s_out);
        jdl_init(&s_jdl);
        lpm_init();
        sync_live();
        lpm_sync(&s_jdl);
        s_was_live = 0;
        memset(s_app.recent, 0, sizeof s_app.recent);
        s_app.track_held = 0;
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
    if (!jlx_decode(msg, &ev))
        return;
    g_hostdiag.pads++;
    jlapp_tick(&s_app, now_ms());
    made = jlapp_on_lpx_acts(&s_app, &ev, acts, JLAPP_ACTS_MAX);
    for (size_t i = 0; i < made; i++)
        run_act(&acts[i]);
    deliver_messages();
}

void usb_lp_rx(enum jlapp_role r, const uint8_t *packets, size_t n)
{
    ensure_init();
    for (size_t i = 0; i + 4u <= n; i += 4u) {
        if (r == JLAPP_LPX)
            rx_lpx(packets + i);
        else if (r == JLAPP_DN2) {
            g_hostdiag.dn2_msgs++;
            if (jd2_sx_feed(&s_sx, packets + i))   /* the Digitone's SysEx; of its MIDI only the real-time bytes below (no channel, no notes) */
                dn2_sysex();
            if ((packets[i] & 0x0Fu) == 0x0Fu) {
                if (packets[i + 1] == 0xF8u)
                    s_clock_us = esp_timer_get_time();   /* a single real-time byte: Start, Continue, Stop, clock: the step modes' playhead follows the Digitone's transport */
                jlapp_tick(&s_app, now_ms());
                jlapp_on_dn2_rt(&s_app, packets[i + 1]);
            }
        }
    }
}

void usb_lp_pump(void)
{
    struct jlx_frame want;
    uint8_t out[4 * BATCH];
    size_t room, n;
    live_pump();
    prefs_pump(now_ms());
    dn2_drain();
    if (!s_lpx_up)
        return;
    jlapp_tick(&s_app, now_ms());      /* the track overlay and the pushed notes' lights run out with it; Session held opens the colour chart */
    deliver_messages();                /* what no Launchpad press made: the chart's, a refusal the Digitone's answer revealed (RECORD, PATTERN: DN2 TOO OLD) */
    {
        static struct jlapp_act slides[JLMX_SLIDES];                 /* (every slide can be due in the same tick) */
        size_t made = jlapp_pump_acts(&s_app, slides, JLMX_SLIDES);   /* the mixer's slow faders: their MIXER SET as they move */
        for (size_t i = 0; i < made; i++)
            run_act(&slides[i]);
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
        return s_dn2_up ? pdMS_TO_TICKS(LIVE_WAKE_MS) : portMAX_DELAY;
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
