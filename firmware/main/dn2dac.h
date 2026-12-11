/* SPDX-License-Identifier: GPL-3.0-only */
/* The headphone DAC (docs/dn2-dac.md): a TLV320DAC3100 on I2C (control) and I2S (the S3 is the master: BCLK 3.072 MHz, 48 kHz,
 * 32-bit stereo Philips, no MCLK), playing the Digitone's USB audio stream (usb_uac_host.c taps the raw frames). Only on a board whose
 * table has `dac` (board.h) and only with JK_DN2_DAC (usb_host_mode.h); with JK_DN2_DAC 0 none of this exists. */
#ifndef DN2DAC_H
#define DN2DAC_H
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "usb_host_mode.h"

#if JK_DN2_DAC
#define DN2DAC_RATE 48000u                 /* the only rate it plays: the Digitone's */
#define DN2DAC_CEIL_DEFAULT 12u            /* the loudest allowed code (jank_dacvol.h): 12 = -6 dB. [O] the owner's headphones decide (doc question 3) */
#define DN2DAC_START_CC 127u               /* the level: the loudest allowed (code ceil, -6 dB). The DN2 applies its cue VOL to the stream itself (Wishes cue page, knob B), so VOL is the volume (the User, 2026-12-11: at 64, about -32 dB, it was very weak) */

/* USB host mode's start (usb.c), on core 0, before the audio client: on a board with a DAC, the reset toggle (>= 100 ms low, high,
 * 10 ms), the I2C probe of its address; no answer: the bus is given back, RST held low, ESP_ERR_NOT_FOUND, and nothing else runs. An
 * answer: I2S starts clocking silence, a task runs the register sequence (about 1.4 s, docs/dn2-dac.md section 2) and then plays the
 * ring. ESP_ERR_NOT_SUPPORTED: the board has no DAC. */
esp_err_t dn2dac_start(void);
/* A device start (usb.c, a computer on the cable: the DAC does not play): the same reset toggle and I2C probe, then the bus given back
 * and RST held low again, for `status` dac=found / absent. ESP_OK: it answered; ESP_ERR_NOT_FOUND: no answer; ESP_ERR_NOT_SUPPORTED:
 * the board has no DAC; ESP_ERR_INVALID_STATE: it already runs. About 110 ms. */
esp_err_t dn2dac_probe(void);
/* 1: the DAC answered and its task runs (the audio client may start for it and feed it) */
int dn2dac_present(void);
/* 1: the register sequence is through: dn2dac_push is taken (before it, and after a failed sequence, packets are dropped) */
int dn2dac_up(void);
/* The USB client task: one packet of interleaved little-endian int32 L, R frames at 48 kHz (bytes / 8 frames). Before dn2dac_up: dropped. */
void dn2dac_push(const uint8_t *packet, size_t bytes);
/* 1 while the DAC is up and not muted: the Digitone's audio plays. No flash write must stall the CPU then (hostdiag.c holds its saves) */
int dn2dac_playing(void);
/* the longest time between two USB audio packets while playing, in us, since the last call (which resets it): how late the stream gets */
uint32_t dn2dac_gap_take_us(void);
/* Any task: the headphone level, the DN2's 0..127 (0 = mute), through the curve of jank_dacvol.h with DN2DAC_CEIL_DEFAULT; written by
 * the DAC's task, sliding one cc every 10 ms toward it (jdv_step). From the DN2's cue VOL (usb_lp.c dac_follow_vol). */
void dn2dac_set_level(uint8_t cc);

struct dn2dac_stats {
    uint8_t state;                         /* core/jank_core.h enum jk_dac_state */
    uint8_t present, up, playing, muted;
    uint32_t fill, underruns, overrun_frames, trims_drop, trims_insert;
    int32_t rate_ppm;
    uint32_t i2c_errors, i2s_errors;
    uint32_t dma_dry;                      /* the DMA ran out of blocks (zeros played): the task was late */
};
void dn2dac_stats(struct dn2dac_stats *out);
#endif
#endif
