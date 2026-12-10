/* SPDX-License-Identifier: GPL-3.0-only */
/* The stereo ring between the USB audio stream and the DAC's I2S transmitter, with the rate matching "A" of docs/dn2-dac.md
 * section 3. Pure C, no ESP-IDF, no malloc: the caller gives the buffer (cap frames x 2 int32).
 *   push  the USB side appends interleaved L,R int32 frames (48 or 49 a millisecond). A full ring drops the OLDEST frames.
 *   pull  the I2S side takes a block of n frames. Normally n source frames; a slow PI controller on the fill error asks for
 *         n+1 (drop one frame) or n-1 (insert one) now and then: the dropped / inserted frame is the average of its neighbours.
 *         The trim is limited to +-JDR_TRIM_MAX_PPM (0.1 %) and is at most one frame a block. With the controller at rest
 *         (fill on target, no integral) a block is a bit-exact copy.
 *         When the ring holds less than a block it plays what it has, fades the last frame to zero over JDR_FADE_FRAMES and
 *         then writes zeros (an underrun, counted).
 * Not thread safe: the caller serialises push and pull (a mutex or the one task that does both). */
#ifndef JANK_DACRING_H
#define JANK_DACRING_H
#include <stdint.h>

#define JDR_TRIM_MAX_PPM 1000              /* +-0.1 % */
#define JDR_KP_PPM_PER_FRAME 4             /* proportional gain: ppm of trim per frame of fill error */
#define JDR_KI_Q16 17                      /* integral gain per block: (ppm in Q16) per frame of error: 0.00026 ppm */
#define JDR_FADE_FRAMES 64                 /* underrun fade-out length */
#define JDR_MIN_TRIM_BLOCK 8               /* blocks shorter than this are never trimmed */

struct jdr {
    int32_t *buf;                          /* cap frames, interleaved L,R (not owned) */
    uint32_t cap;                          /* frames */
    uint32_t rd;                           /* frame index of the oldest frame */
    uint32_t count;                        /* frames held */
    uint32_t target;                       /* the fill the controller aims at, in frames */
    int64_t integ_q16;                     /* the controller's integral, ppm in Q16 */
    int32_t acc;                           /* trim phase: ppm x frames, +-1e6 makes one dropped / inserted frame */
    int32_t last[2];                       /* the last frame played */
    uint32_t fade_pos;                     /* frames of the underrun fade already played (0 = not fading) */
    int32_t rate_ppm;                      /* the controller's last output (diagnostics) */
    /* counters */
    uint32_t trims_drop, trims_insert;     /* frames dropped / inserted by the controller */
    uint32_t underruns;                    /* blocks that found too few frames */
    uint32_t overrun_frames;               /* frames thrown away by a push into a full ring */
};

/* buf must hold cap * 2 int32. target (frames) is clamped to cap. */
void jdr_init(struct jdr *r, int32_t *buf, uint32_t cap, uint32_t target);
/* the frames held */
uint32_t jdr_fill(const struct jdr *r);
/* append n frames (2n int32). A ring too full takes them by dropping the oldest. */
void jdr_push(struct jdr *r, const int32_t *frames, uint32_t n);
/* write n frames (2n int32). Always writes all n: from the ring, or fade and silence. */
void jdr_pull(struct jdr *r, int32_t *out, uint32_t n);
/* write n frames (2n int32) of the fade where it stands (the rest of an underrun's fade of the last frame played, then zeros), taking
 * nothing off the ring and counting nothing: the I2S side's output while it waits for the ring to fill to the target again (dn2dac.c) */
void jdr_fade(struct jdr *r, int32_t *out, uint32_t n);
#endif
