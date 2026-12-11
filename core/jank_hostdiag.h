/* SPDX-License-Identifier: GPL-3.0-only */
/* A unit in USB host mode has no control line and no log, so what it sees is recorded here (firmware/main/hostdiag.c fills it
 * from the host clients, saves it to flash when it changed, and `diag` prints it once the computer is plugged in again): the
 * stack that started, the devices that came, their names and IDs, the interface and endpoints chosen, the claim result, and
 * what the Launchpad and the Digitone sent. Pure: a record, its text and a size / version check. Host-tested
 * (tests/test_hostdiag.c). */
#ifndef JANK_HOSTDIAG_H
#define JANK_HOSTDIAG_H
#include <stddef.h>
#include <stdint.h>
#include "jank_hostfilter.h"

#define JHD_DEVS 4u                    /* as many as usb_midi_host.c has slots */
#define JHD_NAME_MAX 23u               /* as JK_USB_NAME_MAX */
#define JHD_VERSION 29u             /* the record's layout: a saved record of another version is not read (29: the headphone DAC's counters; 28: the Digitone stream's sample peak; 27: the clock RANGE answer; 26: what the audio worker parsed; 25: the live-control request rate; 24: the Digitone audio's steps; 23: the JANK page and LINK MODE (stage 9); 22: the rt_ counters; 2: the memory numbers; 3: lib_devs; 4: hprt; 5: filter;
                                          21: the transport and chain counters (stage 8); 20: the Session page's pattern counters; 19: the fail_dma numbers; 18: the mixer counters; 17: the scale sync; 16: live_msgs_sent, live_msg_ok; 15: the playhead's source (head_); 14: the step counters; 13: live_ignored and the dn2_ status; 12: live_reads, live_msgs; 11: the live_ fields; 10: setup_sent; 9: lp_mode, lp_reentered; 8: lights_sent; 7: programmer_acked; 6: heap_big_b, and the endpoint fields of a device: a field that fits into padding changes the layout but not the size,
                                          so the size check does not catch it: bump this with every change to struct jhd or jhd_dev) */

/* the steps of a host start, in order, for the one that failed (jhd_format_failure) */
enum jhd_step {
    JHD_STEP_NONE = 0,
    JHD_STEP_HOSTLIB,                  /* the USB Host Library's install */
    JHD_STEP_CLIENT,                   /* the MIDI client's registration */
    JHD_STEP_CLIENT_TASK,              /* the client's task (its stack is internal heap) */
    JHD_STEP_MIDI_TASK,                /* usb.c's MIDI task */
    JHD_STEP_ROLE,                     /* the role task */
    JHD_STEP_RADIO,                    /* the Wi-Fi radio, which starts after the USB stack */
    JHD_STEP_BRIDGE,                   /* the bridge task (a 6 KB stack from the internal heap) */
    JHD_STEP_BEAT,                     /* the beat tracker's start */
    JHD_STEP_CRASH,                    /* not a step: the host run ended in a reset (panic, watchdog, brownout), found at the next start */
    JHD_STEP_UI,                       /* the screen's and buttons' tasks (ui_start); after CRASH: the values kept in flash keep their meaning */
    JHD_STEP_AUDIO                     /* host mode: the beat tracker and LINE IN, started last (bridge_start_audio, after ui_start) */
};

/* The internal heap at each stage of a host start (free bytes, and the largest block a task stack could come from), kept in RTC memory by
 * the firmware so that it survives the crash it explains and `diag` can print it after the restart as a device. */
#define JHD_TRACE_MAX 12u
struct jhd_mark {
    uint8_t step;                      /* enum jhd_step: the stage that is about to run */
    uint32_t free_b, largest_b;
};
/* `hostdiag_trace=<stage>:<free>/<largest>,...` for the first n marks (at most JHD_TRACE_MAX; m must hold n); nothing at all for n == 0 */
size_t jhd_format_trace(const struct jhd_mark *m, unsigned n, char *out, size_t cap);

enum jhd_stack { JHD_STACK_UNKNOWN = 0, JHD_STACK_DEVICE = 1, JHD_STACK_HOST = 2 };

struct jhd_dev {
    uint8_t used;
    uint8_t role;                      /* 0 other, 1 Launchpad X, 2 Digitone (enum jlapp_role) */
    uint8_t ifs;                       /* MIDI streaming interfaces the device has */
    uint8_t itf_index;                 /* the one chosen (0 = the first) */
    uint8_t out_ep, in_ep;             /* endpoint addresses (in 0: none opened) */
    uint8_t in_last_status;            /* the last IN transfer status that was not "completed" */
    uint8_t neps;                      /* endpoints in the chosen interface (the library books every one of them on a claim) */
    uint8_t clamped;                   /* bulk endpoints whose declared size was over what a full-speed link carries, corrected to 64 (core/jank_fsclamp.h) */
    uint8_t claim_where;               /* how far the claim got: 1 the interface, 2 the OUT transfer, 3 the IN transfer (the step that failed when claim_err is not 0) */
    uint16_t out_mps, in_mps;          /* the bulk endpoints' max packet sizes as the descriptor gives them (the controller's FIFO limit is checked against them) */
    uint16_t vid, pid;
    int32_t claim_err;                 /* the claim's esp_err_t, 0 ok; non-zero: the device was left alone */
    uint32_t in_packets, in_errors, out_done, out_fail;
    uint8_t in_last[4];                /* the last 4-byte packet that came in */
    char name[JHD_NAME_MAX + 1];
};

#define JHD_DAC_UNDERS 8u
struct jhd {
    uint8_t version;                   /* JHD_VERSION */
    uint8_t stack;                     /* enum jhd_stack: what started */
    uint8_t lib_up;
    uint8_t lib_devs;                  /* devices the USB Host Library has enumerated right now, hubs included (usb_host_lib_info) */
    uint8_t lpx_up, dn2_up;           /* usb_lp.c has attached them */
    uint32_t hprt;                     /* the controller's host port register as it was last read (firmware/main/hostdiag.c) */
    struct jhf filter;                 /* the enumeration rule's state: devices it skipped (core/jank_hostfilter.h) */
    uint32_t new_dev, gone_dev, add_calls;
    uint32_t programmer_sent;          /* Programmer mode messages put in the Launchpad's queue */
    uint32_t programmer_acked;         /* the Launchpad's answers to them (jlx_programmer_ack): fewer than sent means it did not take one */
    uint32_t setup_sent;               /* the LED-feedback and sleep-off messages (the model's setup list, jlx_sysex) sent after an answer: without them it shows no light */
    uint32_t lights_sent;              /* light messages put in the Launchpad's queue (the whole frame is 81; it is sent again every 2 s) */
    uint8_t lp_mode;                   /* the mode the Launchpad last reported: 0 nothing yet, 1 Live, 2 Programmer (a Live answer makes the unit enter Programmer again) */
    uint8_t lp_reentered;              /* times it was found in Live mode after it had been put in Programmer mode (capped at 255) */
    uint32_t pads;                     /* Launchpad pad / button events decoded */
    uint32_t dn2_msgs;                 /* packets from the Digitone */
    uint8_t live_state;                /* the Digitone's live control (jank_dn2live.h enum jdl_state): 0 down, 1 asking, 2 live, 3 REMOTE CONTROL off, 4 no live control */
    uint8_t live_play;                 /* PLAY has not been refused: 1 until the Digitone answers 2 to one */
    uint32_t live_asked;               /* live-control requests sent (LIVE ON / STATUS, track select, PLAY) */
    uint32_t live_replies;             /* replies to them */
    uint32_t live_plays;               /* PLAY requests sent */
    uint32_t live_selects;             /* track selects sent */
    uint32_t live_pushes;              /* note pushes received */
    uint32_t live_notes;               /* notes in them */
    uint32_t push_age_n, push_age_sum_us, push_age_max_us;   /* a push's age: us from the Digitone's last MIDI clock tick to the push's arrival (lag measurement, 2026-12-03) */
    uint32_t push_gap_max_us, push_gap_over50, dn2_waited;                 /* the longest wait between two pushes while the clock runs; gaps over 50 ms */
    uint32_t live_dropped;             /* requests that found no room in the Digitone's packet FIFO, and were not sent */
    uint32_t live_reads;               /* active-track reads sent (FOLLOW) */
    uint32_t live_msgs;                /* messages the Launchpad logic made (shown on Jank's screen if it has one; the Digitone's MESSAGE command is not used yet) */
    uint32_t live_scale_reads, live_scale_sets;   /* SCALE polls sent, SCALE SET writes sent (the Launchpad's scale or key change) */
    uint8_t dn2_scale, dn2_root, dn2_root_known, scale_ok, scale_set_ok;   /* the Digitone's scale index and root as last read; SCALE and SCALE SET not refused */
    uint32_t live_mixer_reads, live_mixer_sets;   /* the mixer screen: MIXER reads sent, MIXER SET / MUTE SET writes sent */
    uint32_t live_pat_reads, live_pat_cues;   /* the Session page: PATTERNS reads sent, PATTERN requests sent (cues and reads) */
    uint8_t pat_reads_ok, pat_cue_ok;  /* PATTERNS / PATTERN not refused */
    uint8_t dn2_pattern;               /* the Digitone's playing pattern as last read (0..127; 255 none yet) */
    uint32_t rate_cls[8], rate_st[5], rate_tmo;   /* live-control requests by class (LIVE STEPS MIXER SCALE PATTERNS PATTERN writes other), answers by status (0 2 4 5 other), requests with no answer */
    uint16_t rate_last, rate_peak, rate_10x10;    /* requests in the last full second, the most in one second since the start, the mean a second over the last 10 s times 10 */
    uint32_t tr_stop_follows;          /* TRANSPORT STOPs sent after Jank's MIDI Stop (Link leads: the Digitone ends stopped, not paused) */
    uint32_t tr_sent, tr_follows;      /* TRANSPORT requests sent (presses, reads); Jank session starts / stops the Digitone's own keys asked for (Link leads) */
    uint32_t chain_sent;               /* CHAIN requests sent (SET, CLEAR, READ) */
    uint8_t tr_ok, chain_ok, tr_peers; /* TRANSPORT / CHAIN not refused; peers there (Link leads) */
    uint8_t dn2_tr;                    /* the Digitone's transport as last read: 0 stopped, 1 playing, 2 paused, 255 none yet */
    uint8_t menu_open, menu_why;       /* stage 9: the Digitone shows the JANK page (its OPEN), and the reason it gave (enum jdl_open_reason) */
    uint8_t menu_ok, menu_align;       /* JANK PAGE not refused; the pages carry the placing bits (not refused) */
    uint8_t link_mode;                 /* LINK MODE last sent: 0 off, 1 on, 255 not yet */
    uint32_t menu_keys, menu_pages;    /* key events taken from the Digitone (the four the menu uses); pages sent */
    uint32_t link_reqs, link_cancels;  /* LINK REQUESTs acted on (one pushed again is not counted); CANCELs sent */
    uint32_t dn2_pages, dn2_keys_lost; /* the Digitone's own (LIVE STATUS protocol 8): pages it received, key events it could not push */
    uint32_t live_edits, live_pagereads;   /* the step modes: STEP edits sent, STEPS page reads sent */
    uint32_t live_step_busy, live_step_refused;   /* the Digitone answered STEP / STEPS with 5 (16 writes waiting) / 2 (refused) */
    uint32_t live_msgs_sent;           /* of those messages, the ones sent to the Digitone's screen (MESSAGE, 54) */
    uint8_t live_msg_ok;               /* the Digitone has not refused MESSAGE: 1 until it does */
    uint32_t live_ignored;             /* SysEx frames from the Digitone that the live-control reader did not take (not a reply, not a push, or damaged) */
    uint16_t live_ign_len;             /* the length of the last one */
    uint8_t dn2_proto, dn2_push, dn2_lease;   /* the Digitone's own LIVE STATUS: protocol (0: none read yet), push on, seconds of lease left */
    uint32_t dn2_made, dn2_sent, dn2_lost, dn2_dropped, dn2_pushmsgs;   /* ... notes made, sent, lost, dropped, and push messages sent (the Digitone's counters) */
    uint32_t heap_big_b;               /* the largest free block of byte-addressable internal RAM, bytes: what a task stack or a DMA buffer needs in one piece */
    uint16_t heap_kb;                  /* internal heap free now (task stacks and USB buffers come from it), KB */
    uint16_t heap_min_kb;              /* its lowest since the start */
    uint16_t client_stack_free;        /* the MIDI client task's stack never used (high-water mark), bytes */
    uint32_t rt_start, rt_stop, rt_stop_due, rt_clock;   /* MIDI realtime bytes sent to the hosted devices (usb.c send_clock): Start, Stop from the clock, the Stop sent when
                                                           * the clock gate closed (s_stop_due), clocks (owner 2026-11-25: "stop only half stops (play remains green on dn2)") */
    uint32_t rt_gated_start, rt_gated_stop;   /* ... and Starts / Stops the clock made while the gate was closed (usb_midi_isr dropped them) */
    uint8_t fail_aligned;              /* at the last failed controller claim: 1 when a 512-byte DMA block aligned to 512 (what each pipe's descriptor list needs) could be had */
    uint32_t fail_dma_free, fail_dma_big;   /* at the last failed controller claim: internal DMA-capable heap free, and its largest block, bytes (0: no failure) */
    /* the Digitone's audio (usb_uac_host.c add_device): how far the worker got with the last Digitone it was shown, and why it stopped */
    uint8_t uac_step;                  /* enum jhd_uac: 0 never asked, 1 shown a Digitone, 2 left it to MIDI (no room / a Launchpad), 3 no UAC configuration read, 4 no stream in range,
                                        * 5 interface claim failed, 6 the stream could not be started, 7 streaming, 8 busy with another stream (waits) */
    int32_t uac_err;                   /* the esp_err_t of step 5 / 6 */
    uint16_t uac_seen;                 /* Digitones shown to the audio worker */
    uint8_t uac_fits, uac_lps, uac_hub;   /* at the last one: the room test passed, Launchpads attached, hub seen */
    /* what the audio worker parsed out of that Digitone's configuration (why ju_choose may find nothing) */
    uint16_t uac_cfglen, uac_mps;      /* the configuration's wTotalLength; the first alternate setting's wMaxPacketSize */
    uint8_t uac_alts, uac_uac2, uac_ch, uac_sub, uac_nrates, uac_clock;   /* PCM alternate settings found, 2.0, channels / subframe bytes / rates / clock id of the first */
    uint32_t uac_rate0;                /* its first rate (0: none) */
    int32_t uac_rng_err;               /* the clock RANGE request's esp_err_t */
    uint16_t uac_rng_got;              /* the bytes it answered */
    uint8_t uac_rng[16];               /* the first of them */
    uint16_t uac_peak;                 /* the largest |sample| (mono, 16 bit) of the Digitone stream since it started: 0 = the stream is silent */
    uint32_t uac_nz_packets;           /* transfers whose samples were not all zero */
    uint8_t uac_raw[16];               /* the first bytes of the last packet with sound in it (the stream as it came) */
    uint8_t uac_t_open, uac_t_src, uac_t_stream;   /* what the tracker's ring says (usb_audio.c): open, the source it hears (enum jur_audio), the stream flag */
    uint32_t uac_t_packets, uac_t_overflows, uac_t_resets;   /* the ring's own: packets taken, overflows, restarts */
    uint8_t uac_assumed;               /* 1: no rate came from the Digitone's clock: its fixed 48 kHz was assumed (usb_uac_host.c) */
    struct jhd_dev dev[JHD_DEVS];
    /* the headphone DAC (dn2dac.c), the User 2026-12-11 "look for glitches": its ring's underruns (an audible gap: the 4 ms
     * buffer ran dry), when the last JHD_DAC_UNDERS happened (ms since boot, oldest first), its rate trims, the ring's overflow
     * (frames dropped), bus errors */
    uint32_t dac_under, dac_drop, dac_insert, dac_overrun, dac_i2c_err, dac_i2s_err;
    uint32_t dac_under_ms[JHD_DAC_UNDERS];
    uint8_t dac_under_n;               /* of dac_under_ms, used */
};

void jhd_init(struct jhd *d);
/* the record as `key=value` lines (the style of `status`), a NUL-terminated string in out (cap bytes, cut to fit); returns its
 * length. Unused device slots print nothing; unprintable characters in a name print as '.' */
size_t jhd_format(const struct jhd *d, char *out, size_t cap);
/* a note push arrived age_us after the Digitone's last clock tick (0: none running) and gap_us after the previous push: the lag measurement */
void jhd_push_lag(struct jhd *d, uint32_t age_us, uint32_t gap_us);
/* `hostdiag_start=ok` (step 0) or `hostdiag_start=failed:<step name>,err:<esp_err_t>`: why a host start failed, kept in flash apart from the
 * record (the restart that follows a failure must not lose it). Same cut-to-fit rules as jhd_format; returns the length */
size_t jhd_format_failure(uint8_t step, int32_t err, char *out, size_t cap);
/* 1: n bytes at p are a record of this layout and version (what was read back from flash) */
int jhd_valid(const void *p, size_t n);
/* a DAC underrun at ms (since boot): counted, and kept in dac_under_ms (the last JHD_DAC_UNDERS) */
void jhd_dac_under(struct jhd *d, uint32_t ms);
#endif
