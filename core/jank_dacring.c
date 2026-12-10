/* SPDX-License-Identifier: GPL-3.0-only */
#include "jank_dacring.h"

#define PPM_ONE 1000000

void jdr_init(struct jdr *r, int32_t *buf, uint32_t cap, uint32_t target)
{
    *r = (struct jdr){ .buf = buf, .cap = cap, .target = target > cap ? cap : target };
}

uint32_t jdr_fill(const struct jdr *r)
{
    return r->count;
}

static uint32_t wrap(const struct jdr *r, uint32_t i)
{
    return i >= r->cap ? i - r->cap : i;
}

void jdr_push(struct jdr *r, const int32_t *frames, uint32_t n)
{
    if (r->cap == 0)
        return;
    if (n > r->cap) {                                      /* more than the ring can hold: only the newest cap frames count */
        r->overrun_frames += n - r->cap;
        frames += 2u * (n - r->cap);
        n = r->cap;
    }
    if (r->count + n > r->cap) {                           /* overrun: drop the oldest frames */
        uint32_t drop = r->count + n - r->cap;
        r->rd = wrap(r, r->rd + drop);
        r->count -= drop;
        r->overrun_frames += drop;
    }
    uint32_t w = wrap(r, r->rd + r->count);
    for (uint32_t i = 0; i < n; i++) {
        r->buf[2u * w] = frames[2u * i];
        r->buf[2u * w + 1] = frames[2u * i + 1];
        w = wrap(r, w + 1);
    }
    r->count += n;
}

/* take n frames off the ring into out (the caller checked there are n) */
static void take(struct jdr *r, int32_t *out, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        out[2u * i] = r->buf[2u * r->rd];
        out[2u * i + 1] = r->buf[2u * r->rd + 1];
        r->rd = wrap(r, r->rd + 1);
    }
    r->count -= n;
}

static int32_t avg(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a + (int64_t)b) / 2);
}

static int64_t clamp64(int64_t v, int64_t lim)
{
    return v > lim ? lim : (v < -lim ? -lim : v);
}

/* One step of the PI controller on the fill error; returns the frame trim of this block: +1 drop one, -1 insert one, 0 none. */
static int trim_step(struct jdr *r, uint32_t n)
{
    int64_t err = (int64_t)r->count - (int64_t)r->target;
    r->integ_q16 = clamp64(r->integ_q16 + err * JDR_KI_Q16, (int64_t)JDR_TRIM_MAX_PPM * 65536);
    r->rate_ppm = (int32_t)clamp64(err * JDR_KP_PPM_PER_FRAME + r->integ_q16 / 65536, JDR_TRIM_MAX_PPM);
    if (n < JDR_MIN_TRIM_BLOCK)
        return 0;
    r->acc = (int32_t)clamp64((int64_t)r->acc + (int64_t)r->rate_ppm * (int64_t)n, 2 * (int64_t)PPM_ONE);
    if (r->acc >= PPM_ONE && r->count >= n + 1) {          /* fill above target: use one source frame more than we output */
        r->acc -= PPM_ONE;
        r->trims_drop++;
        return 1;
    }
    if (r->acc <= -PPM_ONE) {                              /* fill below target: use one source frame less */
        r->acc += PPM_ONE;
        r->trims_insert++;
        return -1;
    }
    return 0;
}

/* n output frames from n + d source frames (d = 0, +1 or -1); the dropped / inserted frame sits in the middle of the block */
static void read_block(struct jdr *r, int32_t *out, uint32_t n, int d)
{
    uint32_t k = n / 2;
    if (d == 0) {
        take(r, out, n);
    } else if (d > 0) {
        int32_t a[2], b[2];
        take(r, out, k);
        take(r, a, 1);
        take(r, b, 1);
        out[2u * k] = avg(a[0], b[0]);
        out[2u * k + 1] = avg(a[1], b[1]);
        take(r, out + 2u * (k + 1), n - k - 1);
    } else {
        take(r, out, k + 1);
        uint32_t nx = r->rd;                               /* peek the next source frame: the inserted one is between */
        out[2u * (k + 1)] = avg(out[2u * k], r->buf[2u * nx]);
        out[2u * (k + 1) + 1] = avg(out[2u * k + 1], r->buf[2u * nx + 1]);
        take(r, out + 2u * (k + 2), n - k - 2);
    }
}

/* out[from .. n): the last frame faded to zero (where the fade stands), then zeros */
static void fade(struct jdr *r, int32_t *out, uint32_t from, uint32_t n)
{
    for (uint32_t i = from; i < n; i++) {
        int64_t left = r->fade_pos < JDR_FADE_FRAMES ? JDR_FADE_FRAMES - 1 - r->fade_pos : 0;
        out[2u * i] = (int32_t)((int64_t)r->last[0] * left / JDR_FADE_FRAMES);
        out[2u * i + 1] = (int32_t)((int64_t)r->last[1] * left / JDR_FADE_FRAMES);
        if (r->fade_pos < JDR_FADE_FRAMES)
            r->fade_pos++;
    }
}

/* too few frames: what there is, then the last frame faded to zero, then zeros */
static void underrun(struct jdr *r, int32_t *out, uint32_t n)
{
    uint32_t have = r->count < n ? r->count : n;
    if (have)
        take(r, out, have);
    if (have) {
        r->last[0] = out[2u * (have - 1)];
        r->last[1] = out[2u * (have - 1) + 1];
        r->fade_pos = 0;
    }
    fade(r, out, have, n);
    r->underruns++;
}

void jdr_fade(struct jdr *r, int32_t *out, uint32_t n)
{
    fade(r, out, 0, n);
}

void jdr_pull(struct jdr *r, int32_t *out, uint32_t n)
{
    if (n == 0)
        return;
    if (r->count < n) {
        underrun(r, out, n);
        return;
    }
    int d = trim_step(r, n);
    read_block(r, out, n, d);
    r->last[0] = out[2u * (n - 1)];
    r->last[1] = out[2u * (n - 1) + 1];
    r->fade_pos = 0;
}
