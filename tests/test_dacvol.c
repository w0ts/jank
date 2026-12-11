/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of the headphone volume curve (jank_dacvol.h). Exit status: the number of failed checks. */
#include <stdio.h>
#include "jank_dacvol.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

static void test_ends(void)
{
    for (unsigned ceil = 0; ceil <= JDV_CODE_MAX; ceil++) {
        CHECK(jdv_code(0, ceil) == JDV_CODE_MUTE);
        CHECK(jdv_reg(0, ceil) == 0x7F);                       /* D7 = 0: not routed */
        CHECK(jdv_code(127, ceil) == ceil);
        CHECK(jdv_reg(127, ceil) == (0x80 | ceil));
        CHECK(jdv_code(1, ceil) == JDV_CODE_MAX);
    }
}

static void test_monotone_and_range(void)
{
    for (unsigned ceil = 0; ceil <= 140; ceil++) {
        unsigned prev = JDV_CODE_MAX + 1;
        for (unsigned cc = 1; cc <= 127; cc++) {
            unsigned c = jdv_code(cc, ceil);
            CHECK(c <= JDV_CODE_MAX);                          /* never beyond code 116 */
            CHECK(c >= jdv_clamp_ceil(ceil));                  /* never louder than ceil */
            CHECK(c <= prev);                                  /* louder cc never gives a higher code */
            CHECK(jdv_reg(cc, ceil) == (0x80 | c));
            prev = c;
        }
    }
}

static void test_ceil_clamps(void)
{
    CHECK(jdv_clamp_ceil(0) == 0);
    CHECK(jdv_clamp_ceil(116) == 116);
    CHECK(jdv_clamp_ceil(117) == 116);
    CHECK(jdv_clamp_ceil(100000) == 116);
    CHECK(jdv_code(127, 200) == 116);                          /* ceil past 116: every cc 1..127 is 116 */
    CHECK(jdv_code(64, 200) == 116);
    CHECK(jdv_code(200, 12) == 12);                            /* cc past 127 counts as 127 */
}

static void test_known_points(void)
{
    CHECK(jdv_code(127, 12) == 12);                            /* -6 dB */
    CHECK(jdv_code(1, 12) == 116);
    CHECK(jdv_code(64, 0) == 58);                              /* 63 steps of 116/126 = 58.0 exactly */
}

static void test_step(void)
{
    unsigned cc = 127, n = 0;
    CHECK(jdv_step(64, 64) == 64 && jdv_step(10, 12) == 11 && jdv_step(12, 10) == 11);
    CHECK(jdv_step(1, 0) == 0 && jdv_step(0, 1) == 1 && jdv_step(200, 127) == 127 && jdv_step(126, 200) == 127);
    while (cc != 0 && n < 300) {        /* a slide from the loudest to mute: 127 steps, each one cc */
        unsigned next = jdv_step(cc, 0);
        CHECK(next + 1u == cc);
        cc = next;
        n++;
    }
    CHECK(cc == 0 && n == 127);
}

int main(void)
{
    test_step();
    test_ends();
    test_monotone_and_range();
    test_ceil_clamps();
    test_known_points();
    printf("%d checks, %d failed\n", checks, fails);
    return fails;
}
