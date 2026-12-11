/* SPDX-License-Identifier: GPL-3.0-only */
/* jank's line in the Digitone's debug log (live control DEBUG LOG, command 100, dn2-wishes rc8 on;
 * never 77, which is MOVE): the headphone DAC's
 * counters, sent once a second while the DAC plays and at once on a ring underrun or a dry DMA. The Digitone keeps the lines
 * in RAM with its own ms time and an entry number; scripts/dacdbg.py decodes them on the Mac. Pure, host-tested
 * (tests/test_dacdbg.c).
 *
 * 40 bytes, big-endian like the rest of live control:
 *   0  u8  format (JDD_FORMAT)          1  u8  kind (JDD_TICK, JDD_UNDER, JDD_DRY)
 *   2  u32 jank's ms                    6  u32 ring underruns       10 u32 dry DMA (zeros played)
 *   14 u32 trims dropped                18 u32 trims inserted       22 u32 frames lost to a full ring
 *   26 u32 USB audio packets good       30 u32 USB audio packets bad
 *   34 u16 longest wait between two USB audio packets since the last line, 0.1 ms (saturated)
 *   36 u16 ring fill, frames (saturated) 38 s16 the rate controller's ppm (saturated) */
#ifndef JANK_DACDBG_H
#define JANK_DACDBG_H
#include <stddef.h>
#include <stdint.h>

#define JDD_FORMAT 1u
#define JDD_LINE_BYTES 40u
#define JDD_TICK_MS 1000u                  /* a line a second while the DAC plays */
#define JDD_EVENT_GAP_MS 100u              /* an event line at most every 100 ms (the Digitone counts more than 20 a second as dropped) */

enum jdd_kind { JDD_TICK = 0, JDD_UNDER = 1, JDD_DRY = 2 };

struct jdd_line {
    uint8_t kind;
    uint32_t ms, underruns, dma_dry, trims_drop, trims_insert, overrun_frames, usb_good, usb_bad;
    uint32_t gap_us, fill;
    int32_t rate_ppm;
};

/* writes the 40 bytes; returns JDD_LINE_BYTES */
size_t jdd_pack(const struct jdd_line *l, uint8_t out[JDD_LINE_BYTES]);

/* what to send now: JDD_UNDER / JDD_DRY when that counter moved (and JDD_EVENT_GAP_MS passed since the last line), JDD_TICK when
 * JDD_TICK_MS passed, else -1. `last_*` are the counters of the last line sent, `last_ms` its time. */
int jdd_due(uint32_t now_ms, uint32_t last_ms, uint32_t under, uint32_t last_under, uint32_t dry, uint32_t last_dry);
#endif
