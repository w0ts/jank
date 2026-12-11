/* SPDX-License-Identifier: GPL-3.0-only */
/* core/jank_dacdbg.c: the DAC's line for the Digitone's debug log */
#include <stdio.h>
#include <string.h>
#include "jank_dacdbg.h"

static int g_checks, g_failed;
#define CHECK(c) do { g_checks++; if (!(c)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static unsigned get16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

static void test_the_layout(void)
{
    struct jdd_line l = { JDD_UNDER, 0x01020304u, 5, 6, 7, 8, 9, 10, 11, 12345, 576, -42 };
    uint8_t b[JDD_LINE_BYTES + 1];
    memset(b, 0xEE, sizeof b);
    CHECK(jdd_pack(&l, b) == 40);
    CHECK(b[40] == 0xEE);                                 /* nothing past the 40 bytes */
    CHECK(b[0] == JDD_FORMAT && b[1] == JDD_UNDER);
    CHECK(get32(b + 2) == 0x01020304u && get32(b + 6) == 5 && get32(b + 10) == 6 && get32(b + 14) == 7);
    CHECK(get32(b + 18) == 8 && get32(b + 22) == 9 && get32(b + 26) == 10 && get32(b + 30) == 11);
    CHECK(get16(b + 34) == 123);                          /* 12345 us = 123 x 0.1 ms */
    CHECK(get16(b + 36) == 576 && (int16_t)get16(b + 38) == -42);
}

static void test_saturation(void)
{
    struct jdd_line l = { JDD_TICK, 0, 0, 0, 0, 0, 0, 0, 0, 10000000u, 70000u, 40000 };
    uint8_t b[JDD_LINE_BYTES];
    jdd_pack(&l, b);
    CHECK(get16(b + 34) == 0xFFFFu && get16(b + 36) == 0xFFFFu && (int16_t)get16(b + 38) == 32767);
    l.rate_ppm = -40000;
    jdd_pack(&l, b);
    CHECK((int16_t)get16(b + 38) == -32768);
}

static void test_when_a_line_is_due(void)
{
    CHECK(jdd_due(500, 0, 0, 0, 0, 0) == -1);             /* nothing moved, under a second */
    CHECK(jdd_due(1000, 0, 0, 0, 0, 0) == JDD_TICK);
    CHECK(jdd_due(100, 0, 1, 0, 0, 0) == JDD_UNDER);      /* an underrun: at once */
    CHECK(jdd_due(50, 0, 1, 0, 0, 0) == -1);              /* but not closer than 100 ms to the last line */
    CHECK(jdd_due(150, 50, 0, 0, 3, 2) == JDD_DRY);
    CHECK(jdd_due(150, 50, 1, 0, 3, 2) == JDD_UNDER);     /* both: the underrun first, the dry DMA in the next line */
    CHECK(jdd_due(5, 0xFFFFFF00u, 0, 0, 0, 0) == -1);     /* the ms counter wraps: 261 ms */
    CHECK(jdd_due(800, 0xFFFFFF00u, 0, 0, 0, 0) == JDD_TICK);
}

int main(void)
{
    test_the_layout();
    test_saturation();
    test_when_a_line_is_due();
    printf("test_dacdbg: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
