/* SPDX-License-Identifier: GPL-3.0-only */
/* The headphone volume curve of the TLV320DAC3100 cue output (docs/dn2-dac.md section 4). A pure function, no ESP-IDF.
 * The DN2's LEVEL (cc, 0..127) becomes the analog headphone gain register value (page 1 regs 36 / 37):
 *   cc 0      mute: D7 = 0 and code 127 (0x7F)
 *   cc 1..127 code = ceil + round((127 - cc) * (116 - ceil) / 126), so cc 127 is the loudest (code `ceil`) and cc 1 is code 116
 * `ceil` is the loudest allowed code (0 = 0 dB; the proposal 12 = -6 dB); it is clamped to 0..116. Codes past 116 are never
 * produced (116 = -72.2 dB; beyond it the codec's steps are irregular). The curve is monotone and linear in the code. */
#ifndef JANK_DACVOL_H
#define JANK_DACVOL_H
#include <stdint.h>

#define JDV_CODE_MAX 116                   /* the quietest code the curve reaches */
#define JDV_CODE_MUTE 127                  /* codec code of "mute" (with D7 = 0) */
#define JDV_ROUTE_BIT 0x80                 /* D7: the analog volume is routed to the headphone driver */
#define JDV_CC_MAX 127

/* the loudest allowed code, clamped to 0..JDV_CODE_MAX */
uint8_t jdv_clamp_ceil(unsigned ceil);
/* the code (0..JDV_CODE_MAX) for cc 1..127; cc 0 gives JDV_CODE_MUTE; cc above 127 counts as 127 */
uint8_t jdv_code(unsigned cc, unsigned ceil);
/* the byte for page 1 regs 36 and 37: JDV_ROUTE_BIT | code, or 0x7F for mute */
uint8_t jdv_reg(unsigned cc, unsigned ceil);
/* the volume ramp (the User, 2026-12-11: VOL moved in big steps): the next level from `applied` toward `want`, one cc at a time
 * (about 0.4 dB), so a jump of VOL (read 4 times a second) is played as a slide; `want` when it is already there */
uint8_t jdv_step(unsigned applied, unsigned want);
#endif
