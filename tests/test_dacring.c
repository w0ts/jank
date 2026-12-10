/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of the DAC ring and its rate matching (jank_dacring.h). Exit status: the number of failed checks. */
#include <stdint.h>
#include <stdio.h>
#include "jank_dacring.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

#define CAP 768                            /* 16 ms */
#define TARGET 192                         /* 4 ms */
#define BLOCK 64
#define STEP 16                            /* the test ramp's slope per frame */

static int32_t ringbuf[CAP * 2];

/* frame i of the test signal: a ramp on L, its negative on R (so a dropped / inserted frame shows as a step) */
static void put_ramp(int32_t *f, uint64_t i)
{
    f[0] = (int32_t)(i * STEP);
    f[1] = -(int32_t)(i * STEP);
}

static void test_passthrough_on_target(void)
{
    struct jdr r;
    jdr_init(&r, ringbuf, CAP, TARGET);
    int32_t in[BLOCK * 2], out[BLOCK * 2];
    uint64_t next = 0, played = 0;
    for (uint32_t i = 0; i < TARGET - BLOCK; i++) {            /* prefill so the fill at each pull is exactly the target */
        put_ramp(in, next++);
        jdr_push(&r, in, 1);
    }
    for (int b = 0; b < 20000; b++) {
        for (uint32_t i = 0; i < BLOCK; i++)
            put_ramp(in + 2 * i, next++);
        jdr_push(&r, in, BLOCK);
        CHECK(jdr_fill(&r) == TARGET);
        jdr_pull(&r, out, BLOCK);
        for (uint32_t i = 0; i < BLOCK; i++) {
            int32_t want[2];
            put_ramp(want, played++);
            if (out[2 * i] != want[0] || out[2 * i + 1] != want[1]) {
                CHECK(0);
                return;
            }
        }
    }
    CHECK(r.trims_drop == 0 && r.trims_insert == 0 && r.underruns == 0 && r.overrun_frames == 0 && r.rate_ppm == 0);
}

struct drift_result {
    uint32_t fmin, fmax, max_trims_per_s;
    uint32_t drop, insert, under, over;
    int32_t final_rate;
    int monotone, smooth;
};

/* 10 minutes of 1 ms bursts from a USB clock `ppm` fast (+) or slow (-) against the I2S clock's 48 kHz */
static struct drift_result run_drift(int ppm)
{
    struct jdr r;
    struct drift_result res = { 1u << 30, 0, 0, 0, 0, 0, 0, 0, 1, 1 };
    jdr_init(&r, ringbuf, CAP, TARGET);
    int32_t in[64 * 2], out[BLOCK * 2];
    uint64_t made = 0, pushed = 0, pulled = 0;
    int64_t last_l = -1;
    uint32_t trims_at_s = 0;
    for (uint32_t i = 0; i < TARGET; i++) {                    /* the I2S side starts with the target filled */
        put_ramp(in, made++);
        jdr_push(&r, in, 1);
    }
    for (uint64_t ms = 1; ms <= 600000; ms++) {
        uint64_t total = ms * 48ull * (uint64_t)(1000000 + ppm) / 1000000ull;
        uint32_t n = (uint32_t)(total - pushed);
        for (uint32_t i = 0; i < n; i++)
            put_ramp(in + 2 * i, made++);
        jdr_push(&r, in, n);
        pushed = total;
        if (jdr_fill(&r) > res.fmax)
            res.fmax = jdr_fill(&r);
        while (pulled + BLOCK <= ms * 48) {                    /* the I2S side at exactly 48 kHz */
            if (jdr_fill(&r) < res.fmin)                       /* the fill the controller sees at each pull */
                res.fmin = jdr_fill(&r);
            jdr_pull(&r, out, BLOCK);
            pulled += BLOCK;
            for (uint32_t i = 0; i < BLOCK; i++) {
                int64_t l = out[2 * i];
                if (last_l >= 0 && (l < last_l || l - last_l > 2 * STEP))
                    res.smooth = 0;                            /* a dropped / inserted frame is one interpolated neighbour: step <= 2 */
                if (last_l >= 0 && l == last_l)
                    res.monotone = 0;                          /* the ramp never stands still, a repeated frame would */
                if (out[2 * i + 1] != -out[2 * i])
                    res.smooth = 0;
                last_l = l;
            }
        }
        if (ms % 1000 == 0) {
            uint32_t t = r.trims_drop + r.trims_insert;
            if (t - trims_at_s > res.max_trims_per_s)
                res.max_trims_per_s = t - trims_at_s;
            trims_at_s = t;
        }
    }
    res.drop = r.trims_drop;
    res.insert = r.trims_insert;
    res.under = r.underruns;
    res.over = r.overrun_frames;
    res.final_rate = r.rate_ppm;
    return res;
}

static void check_drift(int ppm)
{
    struct drift_result d = run_drift(ppm);
    printf("drift %+d ppm: fill %u..%u, trims drop %u insert %u, max %u/s, rate %d ppm\n", ppm, d.fmin, d.fmax, d.drop, d.insert,
           d.max_trims_per_s, d.final_rate);
    CHECK(d.fmin >= TARGET - 96 && d.fmax <= TARGET + 96);               /* +-2 ms of control range */
    CHECK(d.under == 0 && d.over == 0);                                   /* no underrun, no overflow */
    CHECK(d.max_trims_per_s <= 48);                                       /* 0.1 % of 48000 */
    CHECK(d.smooth && d.monotone);
    /* 100 ppm over 600 s is 2880 frames: the controller follows the drift (not zero, not the full 0.1 %) */
    if (ppm == 0) {
        CHECK(d.drop + d.insert <= 400);                       /* no drift: only the sawtooth of the bursts moves the fill */
        return;
    }
    unsigned mine = ppm > 0 ? d.drop : d.insert, other = ppm > 0 ? d.insert : d.drop;
    CHECK(mine >= 2300 && mine <= 3400);
    CHECK(other <= mine / 8);
}

static void test_drift(void)
{
    check_drift(100);
    check_drift(-100);
    check_drift(0);
}

static void test_trim_limit(void)
{
    struct jdr r;
    jdr_init(&r, ringbuf, CAP, 64);                            /* the fill sits far above the target: the controller saturates */
    int32_t in[BLOCK * 2], out[BLOCK * 2];
    for (uint32_t i = 0; i < BLOCK; i++)
        put_ramp(in + 2 * i, i);
    for (int i = 0; i < 6; i++)
        jdr_push(&r, in, BLOCK);                               /* 384 frames held */
    uint32_t blocks_per_s = 48000 / BLOCK, t0 = 0;
    for (uint32_t b = 0; b < 4 * blocks_per_s; b++) {
        jdr_push(&r, in, BLOCK);
        uint32_t before = r.trims_drop + r.trims_insert;
        jdr_pull(&r, out, BLOCK);
        CHECK(r.trims_drop + r.trims_insert - before <= 1);    /* at most one frame a block */
        CHECK(r.rate_ppm <= JDR_TRIM_MAX_PPM && r.rate_ppm >= -JDR_TRIM_MAX_PPM);
        if (b == blocks_per_s)
            t0 = r.trims_drop;
    }
    uint32_t per_s = (r.trims_drop - t0) / 3;
    CHECK(per_s <= 49 && per_s >= 40);                         /* saturated: about 48 a second */
    CHECK(r.trims_insert == 0 && r.underruns == 0);
}

static void test_extremes_no_overflow(void)
{
    struct jdr r;
    jdr_init(&r, ringbuf, CAP, 64);
    int32_t in[BLOCK * 2], out[BLOCK * 2];
    for (uint32_t i = 0; i < BLOCK; i++) {
        in[2 * i] = (i & 1) ? INT32_MAX : INT32_MIN;
        in[2 * i + 1] = (i & 1) ? INT32_MIN : INT32_MAX;
    }
    for (int i = 0; i < 6; i++)
        jdr_push(&r, in, BLOCK);
    for (int b = 0; b < 3000; b++) {                           /* drops (fill above target), then inserts (fill below) */
        jdr_push(&r, in, BLOCK);
        jdr_pull(&r, out, BLOCK);
    }
    CHECK(r.trims_drop > 0);
    struct jdr q;
    jdr_init(&q, ringbuf, CAP, CAP);                           /* target at the top: the fill is below it, so frames are inserted */
    for (int b = 0; b < 3000; b++) {
        jdr_push(&q, in, BLOCK);
        jdr_push(&q, in, BLOCK);
        jdr_pull(&q, out, BLOCK);
        jdr_pull(&q, out, BLOCK);
        for (uint32_t i = 0; i < BLOCK; i++)
            CHECK(out[2 * i] == INT32_MAX || out[2 * i] == INT32_MIN || out[2 * i] == 0);        /* MAX, MIN or the average of the two */
    }
    CHECK(q.trims_insert > 0);
}

static void test_overrun_drops_oldest(void)
{
    struct jdr r;
    jdr_init(&r, ringbuf, 8, 4);
    int32_t in[20 * 2], out[8 * 2];
    for (uint32_t i = 0; i < 20; i++)
        put_ramp(in + 2 * i, i);
    jdr_push(&r, in, 6);
    jdr_push(&r, in + 12, 6);                                  /* 12 frames into 8: the oldest 4 go */
    CHECK(jdr_fill(&r) == 8 && r.overrun_frames == 4);
    jdr_pull(&r, out, 8);
    for (uint32_t i = 0; i < 8; i++)
        CHECK(out[2 * i] == (int32_t)((i + 4) * STEP));        /* frames 4 and 5 of the first push, then 6..11 of the second */
    r.overrun_frames = 0;
    jdr_push(&r, in, 20);                                      /* more than the whole ring: only the newest 8 stay */
    CHECK(jdr_fill(&r) == 8 && r.overrun_frames == 12);
    jdr_pull(&r, out, 8);
    CHECK(out[0] == 12 * STEP && out[14] == 19 * STEP);
}

static void test_underrun_fade(void)
{
    struct jdr r;
    jdr_init(&r, ringbuf, CAP, TARGET);
    int32_t in[10 * 2], out[200 * 2];
    for (uint32_t i = 0; i < 10; i++) {
        in[2 * i] = 1000000;
        in[2 * i + 1] = -1000000;
    }
    jdr_push(&r, in, 10);
    jdr_pull(&r, out, 200);                                    /* 10 real frames, then fade, then silence */
    CHECK(r.underruns == 1 && jdr_fill(&r) == 0);
    for (uint32_t i = 0; i < 10; i++)
        CHECK(out[2 * i] == 1000000 && out[2 * i + 1] == -1000000);
    int32_t prev = 1000000;
    for (uint32_t i = 10; i < 10 + JDR_FADE_FRAMES; i++) {
        CHECK(out[2 * i] <= prev && out[2 * i] >= 0 && out[2 * i + 1] == -out[2 * i]);   /* monotone down, no jump */
        CHECK(prev - out[2 * i] <= 1000000 / JDR_FADE_FRAMES + 1);
        prev = out[2 * i];
    }
    for (uint32_t i = 10 + JDR_FADE_FRAMES; i < 200; i++)
        CHECK(out[2 * i] == 0 && out[2 * i + 1] == 0);
    jdr_pull(&r, out, 32);                                     /* still empty: silence, not a new fade */
    for (uint32_t i = 0; i < 32; i++)
        CHECK(out[2 * i] == 0);
    CHECK(r.underruns == 2);
    jdr_push(&r, in, 10);                                      /* data again: the next block is real, and fades afresh next time */
    jdr_pull(&r, out, 8);
    CHECK(out[0] == 1000000 && r.underruns == 2);
}

/* jdr_fade: the rest of an underrun's fade, smooth across the block border, then zeros; the ring and the counters untouched */
static void test_fade_while_refilling(void)
{
    struct jdr r;
    jdr_init(&r, ringbuf, CAP, TARGET);
    int32_t in[10 * 2], out[32 * 2], tail[100 * 2];
    jdr_fade(&r, out, 32);                                     /* nothing played yet: silence */
    for (uint32_t i = 0; i < 32; i++)
        CHECK(out[2 * i] == 0 && out[2 * i + 1] == 0);
    for (uint32_t i = 0; i < 10; i++) {
        in[2 * i] = 1000000;
        in[2 * i + 1] = -1000000;
    }
    jdr_push(&r, in, 10);
    jdr_pull(&r, out, 32);                                     /* 10 real frames, 22 of the fade */
    CHECK(r.underruns == 1);
    jdr_push(&r, in, 5);                                       /* the stream comes back, below the target: the caller keeps fading */
    jdr_fade(&r, tail, 100);
    CHECK(jdr_fill(&r) == 5 && r.underruns == 1 && r.trims_drop == 0 && r.trims_insert == 0);
    int32_t prev = out[2 * 31];
    CHECK(prev > 0);
    for (uint32_t i = 0; i < 100; i++) {
        CHECK(tail[2 * i] <= prev && tail[2 * i] >= 0 && tail[2 * i + 1] == -tail[2 * i]);   /* monotone down, no jump */
        CHECK(prev - tail[2 * i] <= 1000000 / JDR_FADE_FRAMES + 1);
        prev = tail[2 * i];
    }
    for (uint32_t i = JDR_FADE_FRAMES - 22; i < 100; i++)
        CHECK(tail[2 * i] == 0 && tail[2 * i + 1] == 0);
}

int main(void)
{
    test_passthrough_on_target();
    test_drift();
    test_trim_limit();
    test_extremes_no_overflow();
    test_overrun_drops_oldest();
    test_underrun_fade();
    test_fade_while_refilling();
    printf("%d checks, %d failed\n", checks, fails);
    return fails;
}
