/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of the unit chosen at run time (JLAPP_UNIT_RT 1): two jlapps side by side, the FM-1's descriptor and the Digitone's, fed interleaved events, each does exactly
 * what it does alone (the same acts, frames and messages): no state is shared between two units in one build. The single-unit checks against the compile-time builds are
 * test_lpunit_rt and the *_rt runs (tests/run.sh). Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#include "jank_lpapp_int.h"
#include "jank_lpscales_dn2.h"
#include "lpunit/jank_lpscales.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

#define STEPS 600u
#define TRACE_MAX (STEPS * (JLAPP_ACTS_MAX + 1u))

/* what a unit did: its acts, a hash of each frame and message, in order */
struct trace {
    uint32_t v[TRACE_MAX * 3u];
    size_t n;
};

static void put(struct trace *t, uint32_t x)
{
    if (t->n < sizeof t->v / sizeof t->v[0])
        t->v[t->n++] = x;
}

static uint32_t hash(const void *p, size_t n)
{
    const uint8_t *b = p;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 16777619u;
    return h;
}

/* a pseudo-random Launchpad event: pads, the top buttons (Session too), the scenes */
static struct jlx_ev ev_at(uint32_t *seed)
{
    struct jlx_ev e = {JLX_PAD, 0, 0, 0, 0};
    uint32_t r;
    *seed = *seed * 1103515245u + 12345u;
    r = *seed >> 8;
    switch (r % 8u) {
    case 0:
    case 1:
    case 2:
    case 3:
        e.kind = JLX_PAD;
        e.row = (uint8_t)((r >> 3) % 8u);
        e.col = (uint8_t)((r >> 6) % 8u);
        break;
    case 4:
    case 5:
        e.kind = JLX_TOP;
        e.idx = (uint8_t)((r >> 3) % 8u);
        break;
    default:
        e.kind = JLX_SIDE;
        e.idx = (uint8_t)((r >> 3) % 8u);
        break;
    }
    e.value = (r >> 12) % 2u ? (uint8_t)(1u + (r >> 13) % 127u) : 0u;
    return e;
}

static void step(struct jlapp *a, const struct jlx_ev *e, uint32_t now, struct trace *t)
{
    struct jlapp_act o[JLAPP_ACTS_MAX];
    struct jlx_frame f;
    char m[JLAPP_MSG_MAX];
    size_t n;
    jlapp_tick(a, now);
    n = jlapp_on_lpx_acts(a, e, o, JLAPP_ACTS_MAX);
    for (size_t i = 0; i < n; i++)
        put(t, hash(&o[i], sizeof o[i]));
    jlapp_frame(a, &f);
    put(t, hash(&f, sizeof f));
    if (jlapp_take_message(a, m, sizeof m))
        put(t, hash(m, strlen(m)));
}

static void start(struct jlapp *a, const struct jlunit *u, const struct jln_scale *s)
{
    jlapp_init(a, u, s);
    jlapp_set_dn2(a, 1);
    jlapp_set_live(a, JDL_LIVE, 1, 1);
    jlapp_tick(a, 1000);
}

static void test_two_units_interleaved_match_each_alone(void)
{
    static struct jlapp fm1, dn2;
    static struct trace alone_fm1, alone_dn2, both_fm1, both_dn2;
    uint32_t sf = 7u, sd = 99u, now;
    start(&fm1, &jlunit_fm1, jls_get(JLS_MAJOR));
    now = 1000;
    for (unsigned i = 0; i < STEPS; i++) {
        struct jlx_ev e = ev_at(&sf);
        step(&fm1, &e, now += 37u, &alone_fm1);
    }
    start(&dn2, &jlunit_dn2, jls_dn2_get(JLS_DN2_MAJOR));
    now = 1000;
    for (unsigned i = 0; i < STEPS; i++) {
        struct jlx_ev e = ev_at(&sd);
        step(&dn2, &e, now += 37u, &alone_dn2);
    }
    sf = 7u;
    sd = 99u;
    start(&fm1, &jlunit_fm1, jls_get(JLS_MAJOR));
    start(&dn2, &jlunit_dn2, jls_dn2_get(JLS_DN2_MAJOR));
    now = 1000;
    for (unsigned i = 0; i < STEPS; i++) {
        struct jlx_ev a = ev_at(&sf), b = ev_at(&sd);
        now += 37u;
        step(&fm1, &a, now, &both_fm1);
        step(&dn2, &b, now, &both_dn2);
    }
    CHECK(alone_fm1.n > STEPS && alone_dn2.n > STEPS);
    CHECK(alone_fm1.n == both_fm1.n && !memcmp(alone_fm1.v, both_fm1.v, alone_fm1.n * sizeof alone_fm1.v[0]));
    CHECK(alone_dn2.n == both_dn2.n && !memcmp(alone_dn2.v, both_dn2.v, alone_dn2.n * sizeof alone_dn2.v[0]));
    CHECK(fm1.unit == &jlunit_fm1 && dn2.unit == &jlunit_dn2 && fm1.n.tracks == 15u && dn2.n.tracks == 16u);
}

int main(void)
{
    test_two_units_interleaved_match_each_alone();
    printf("test_lprt: %d checks, %d failed\n", checks, fails);
    return fails;
}
