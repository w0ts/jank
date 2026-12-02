/* SPDX-License-Identifier: GPL-3.0-only */
/* The LED language of a unit without a screen (the RGB LEDs say what the screen would), first to last:
 *   red flash, slow            the cell is low (on the cell only): 100 ms every 3 s at 30 %, every 0.3 s at 5 % and under,
 *                              over whatever else shows (the emulator's battery blink)
 *   green flash each beat      the transport runs: 80 ms, the bar's 1 150 ms (no longer than a third of a beat);
 *                              amber on the 1 while AUTO BAR is locked; red instead of green under the confidence threshold
 *   green, fast flashing       armed: a start asked for, waiting (the count is done, the next bar line, the tracker locking): 100 ms on, 100 ms off
 *   green breathing, slow      stopped, in a session (a 4 s rise and fall)
 *   purple / cyan, 2 s         right after a start (a long press switches the network and restarts): MODE JANK purple, MODE WIFI cyan,
 *                              over everything
 *   dark                       stopped, nobody there (in USB host mode: the host's background colour instead, below)
 * The event patterns (scan, joined, no group: jank_ui.h jl_pattern) come before all of it. */
#ifndef JANK_LED_H
#define JANK_LED_H
#include <stdint.h>

#define JLG_BATT_LOW_PCT 30
#define JLG_BATT_CRIT_PCT 5
#define JLG_BATT_SLOW_MS 3000u
#define JLG_BATT_FAST_MS 300u
#define JLG_BATT_FLASH_MS 100u
#define JLG_BREATH_MS 4000u
#define JLG_BREATH_MAX 12u               /* the green at the breath's top (of 255) */
#define JLG_ARMED_RGB 0, 40, 0
#define JLG_ARMED_HALF_MS 100u           /* armed: on this long, off this long (5 flashes a second, well apart from a beat) */
#define JLG_BEAT_RGB 0, 30, 0
#define JLG_LOWCONF_RGB 40, 0, 0
#define JLG_BATT_RGB 40, 0, 0
/* USB host mode, an RGB LED: its colour (blue a device attached, yellow scanning, purple the Digitone's audio streams) is the BACKGROUND: steady, dim,
 * shown whenever nothing else needs the LED (between the beat's flashes, stopped, no session). The beat, the armed green flashing, the breathing and the low
 * battery's blink come over it. A one-colour LED has no colour: it keeps two short flashes every JLG_HOST_PERIOD_MS (jlg_host_overlay) */
#define JLG_HOST_PERIOD_MS 2400u
#define JLG_HOST_FLASH_MS 70u
#define JLG_HOST_GAP_MS 90u
#define JLG_HOST_RGB 0, 0, 10               /* host, a device attached: blue (the background: dimmer than the beat's green) */
#define JLG_HOST_SCAN_RGB 12, 8, 0          /* host, no device found yet (scanning): yellow */
#define JLG_HOST_AUDIO_RGB 8, 0, 12         /* host, the Digitone's audio streams: purple */
#define JLG_NET_SHOW_MS 2000u               /* after a start (a long press restarts the unit), the network mode shows this long: */
#define JLG_NET_JANK_RGB 30, 0, 40          /* ... MODE JANK: purple, */
#define JLG_NET_WIFI_RGB 0, 30, 30          /* ... MODE WIFI (Wi-Fi / Ableton Link): cyan */
#define JLG_NET_BOTH_RGB 20, 20, 40         /* ... both on (WI-FI and JANK): blue-violet */
#define JLG_HOST_ON 1u                      /* jlg_state.host: hosting, a device attached */
#define JLG_HOST_SCANNING 2u                /* ... hosting, no device yet */
#define JLG_HOST_STREAMING 3u               /* ... hosting, the Digitone's audio streams */

struct jlg_state {
    uint32_t now_ms;
    int8_t batt_pct;                     /* -1: no gauge */
    uint8_t on_usb;                      /* USB power: no battery warning */
    uint8_t joined;                      /* in a Link session (its beat known) */
    uint8_t running, armed;              /* the transport, as the screen's icon */
    uint8_t low_conf;                    /* AUDIO: the tracker's confidence under the threshold */
    uint8_t bar_locked;                  /* AUTO BAR locked: the bar's 1 is the music's */
    int64_t beat_ub;                     /* the session's beat now, micro-beats */
    int32_t mpb;                         /* us a beat */
    uint32_t quantum;
    uint8_t net_show;                    /* 0, or 1 MODE JANK / 2 MODE WIFI / 3 both while the unit is JLG_NET_SHOW_MS old (before host: the firmware fills the fields by position) */
    uint8_t host;                        /* 0: no host stack; else JLG_HOST_ON / _SCANNING / _STREAMING: the colour of the two flashes (the last field: the firmware fills the others by position) */
};

/* 1: now_ms is inside one of the two host-mode flashes (the same pattern on a one-colour LED, which has no jlg_color) */
int jlg_host_lit(uint32_t now_ms);
/* A one-colour LED's state with the host flash on it: while hosting, inside the two flash windows, the opposite of `lit` (a lit LED goes
 * dark, a dark one lights), else `lit` as given. The LED rests lit in MODE WIFI and dark otherwise, so only a flip shows in both. */
int jlg_host_overlay(int lit, uint32_t now_ms, int host);

/* the colour now; 1 lit */
int jlg_color(const struct jlg_state *s, uint8_t rgb[3]);
/* the low-battery flash's period at pct (the emulator's lowPeriodMs) */
uint32_t jlg_batt_period_ms(int pct);
#endif
