/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of the TLV320DAC3100 op lists (jank_tlvdac.h) against a fake I2C bus. Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#include "jank_dacvol.h"
#include "jank_tlvdac.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

#define LOG_MAX 256
struct entry {
    uint8_t page, reg, value;              /* page = the codec's page at the time of the write */
    uint8_t is_page_write;
};
struct fake {
    struct entry log[LOG_MAX];
    unsigned n, delays, delay_total, page_writes;
    uint8_t codec_page;                    /* what the codec believes (its reset value: 0) */
    int fail_at;                           /* fail the write with this index (-1 = never) */
};

static void fake_init(struct fake *f)
{
    memset(f, 0, sizeof *f);
    f->fail_at = -1;
}
static int fake_write(void *ctx, uint8_t reg, uint8_t value)
{
    struct fake *f = ctx;
    if (f->fail_at >= 0 && (int)f->n == f->fail_at)
        return -5;
    if (f->n >= LOG_MAX)
        return -1;
    struct entry *e = &f->log[f->n++];
    e->page = f->codec_page;
    e->reg = reg;
    e->value = value;
    e->is_page_write = reg == JTL_R_PAGE;
    if (e->is_page_write) {
        f->codec_page = value;
        f->page_writes++;
    }
    return 0;
}
static void fake_delay(void *ctx, unsigned ms)
{
    struct fake *f = ctx;
    f->delays++;
    f->delay_total += ms;
}
static struct jtl_bus bus_of(struct fake *f)
{
    struct jtl_bus b = { fake_write, fake_delay, f };
    return b;
}

/* the (page, reg) pairs of the doc's register map: everything jank may write */
static int in_map(uint8_t page, uint8_t reg)
{
    static const uint8_t p0[] = { 1, 4, 5, 6, 7, 8, 11, 12, 13, 14, 27, 63, 64, 65, 66, 116 };
    static const uint8_t p1[] = { 31, 33, 35, 36, 37, 40, 41 };
    const uint8_t *t = page == 0 ? p0 : p1;
    size_t n = page == 0 ? sizeof p0 : sizeof p1;
    if (page > 1)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (t[i] == reg)
            return 1;
    return 0;
}

static size_t init_list(struct jtl_op *ops)
{
    struct jtl_cfg cfg = jtl_cfg_default();
    return jtl_init_ops(&cfg, ops, JTL_INIT_MAX);
}
/* index of the n-th write of (page, reg) in the op list, or -1 */
static int find_op(const struct jtl_op *ops, size_t n, uint8_t page, uint8_t reg, int nth)
{
    for (size_t i = 0; i < n; i++)
        if (ops[i].kind == JTL_WRITE && ops[i].page == page && ops[i].reg == reg && nth-- == 0)
            return (int)i;
    return -1;
}
/* the value the codec register ended up with in a log (last write of (page, reg)), or -1 */
static int logged(const struct fake *f, uint8_t page, uint8_t reg)
{
    int v = -1;
    for (unsigned i = 0; i < f->n; i++)
        if (!f->log[i].is_page_write && f->log[i].page == page && f->log[i].reg == reg)
            v = f->log[i].value;
    return v;
}

static void test_page_only_on_change(void)
{
    struct jtl_op ops[JTL_INIT_MAX];
    size_t n = init_list(ops);
    CHECK(n > 0);
    struct fake f;
    fake_init(&f);
    struct jtl_bus b = bus_of(&f);
    uint8_t page = JTL_PAGE_UNKNOWN;
    CHECK(jtl_run(ops, n, &b, &page) == 0);
    CHECK(page == JTL_P1);
    /* every page write really changes what the executor believed; no two page writes in a row with the same value */
    int last_page_written = -1;
    unsigned page_writes_expected = 0;
    uint8_t cur = JTL_PAGE_UNKNOWN;
    for (size_t i = 0; i < n; i++)
        if (ops[i].kind == JTL_WRITE && ops[i].page != cur) {
            cur = ops[i].page;
            page_writes_expected++;
        }
    CHECK(f.page_writes == page_writes_expected);
    for (unsigned i = 0; i < f.n; i++)
        if (f.log[i].is_page_write) {
            CHECK((int)f.log[i].value != last_page_written);
            last_page_written = f.log[i].value;
        }
    /* every other write lands on the page its op names */
    unsigned k = 0;
    for (size_t i = 0; i < n; i++) {
        if (ops[i].kind != JTL_WRITE)
            continue;
        while (k < f.n && f.log[k].is_page_write)
            k++;
        CHECK(k < f.n && f.log[k].page == ops[i].page && f.log[k].reg == ops[i].reg && f.log[k].value == ops[i].value);
        k++;
    }
    /* a second list on the page the first left: no page write for the same page */
    struct jtl_op vol[JTL_VOLUME_MAX];
    size_t vn = jtl_volume_ops(100, 12, vol, JTL_VOLUME_MAX);
    unsigned before = f.page_writes;
    CHECK(jtl_run(vol, vn, &b, &page) == 0);
    CHECK(f.page_writes == before);
    /* a list that starts on the page the executor already knows writes no page register at all */
    struct fake g;
    fake_init(&g);
    struct jtl_bus gb = bus_of(&g);
    uint8_t p0 = JTL_P0;
    struct jtl_op one = { JTL_WRITE, JTL_P0, JTL_R_VOLPIN, 0, 0 };
    CHECK(jtl_run(&one, 1, &gb, &p0) == 0 && g.page_writes == 0 && g.n == 1);
}

static void test_order(void)
{
    struct jtl_op ops[JTL_INIT_MAX];
    size_t n = init_list(ops);
    int sw = find_op(ops, n, JTL_P0, JTL_R_SWRST, 0);
    int pll = find_op(ops, n, JTL_P0, JTL_R_PLL_PR, 0);
    int ndac = find_op(ops, n, JTL_P0, JTL_R_NDAC, 0);
    int hp_on = find_op(ops, n, JTL_P1, JTL_R_HPCTL, 1);
    int hp_off = find_op(ops, n, JTL_P1, JTL_R_HPCTL, 0);
    int dac_on = find_op(ops, n, JTL_P0, JTL_R_DAC_SETUP, 0);
    int dac_unmute = find_op(ops, n, JTL_P0, JTL_R_DAC_MUTE, 0);
    int dvl = find_op(ops, n, JTL_P0, JTL_R_DVOL_L, 0);
    int hpd_unmute_l = find_op(ops, n, JTL_P1, JTL_R_HPDRV_L, 1);
    int hpd_unmute_r = find_op(ops, n, JTL_P1, JTL_R_HPDRV_R, 1);
    CHECK(sw == 0);                                            /* software reset first */
    CHECK(hp_off >= 0 && hp_on > hp_off);
    CHECK(hp_on >= 0 && dac_on >= 0 && hp_on < dac_on);        /* HP power (1.31) before DAC power (0.63) */
    CHECK(sw < pll && pll < ndac);
    CHECK(ops[hp_on].value == JTL_V_HPCTL_ON && ops[hp_off].value == JTL_V_HPCTL_OFF);
    /* the PLL gets its wait before the dividers; the HP drivers get theirs before the DACs */
    int between = 0;
    for (int i = pll; i < ndac; i++)
        if (ops[i].kind == JTL_DELAY && ops[i].delay_ms >= JTL_PLL_WAIT_MS)
            between = 1;
    CHECK(between);
    between = 0;
    for (int i = hp_on; i < dac_on; i++)
        if (ops[i].kind == JTL_DELAY && ops[i].delay_ms >= JTL_HP_SETTLE_MS)
            between = 1;
    CHECK(between);
    /* unmute last: both unmutes come after every power / routing / digital-volume write, the HP unmute is the very end */
    CHECK(dac_unmute > dac_on && dac_unmute > dvl);
    CHECK(hpd_unmute_l > dac_unmute && hpd_unmute_r > hpd_unmute_l);
    CHECK((size_t)hpd_unmute_r == n - 1);
    CHECK(ops[hpd_unmute_l].value == JTL_V_HPDRV_ON && ops[dac_unmute].value == JTL_V_DAC_MUTE_OFF);
    for (size_t i = 0; i < n; i++) {
        if (ops[i].kind != JTL_WRITE)
            continue;
        int is_unmute = (ops[i].page == JTL_P0 && ops[i].reg == JTL_R_DAC_MUTE && ops[i].value == JTL_V_DAC_MUTE_OFF) ||
                        (ops[i].page == JTL_P1 && (ops[i].reg == JTL_R_HPDRV_L || ops[i].reg == JTL_R_HPDRV_R) &&
                         ops[i].value == JTL_V_HPDRV_ON);
        CHECK(!is_unmute || (int)i >= dac_unmute);
        /* the analog volume is never routed during init: the volume comes with jtl_volume_ops, after the unmutes */
        if (ops[i].page == JTL_P1 && (ops[i].reg == JTL_R_AVOL_L || ops[i].reg == JTL_R_AVOL_R))
            CHECK(ops[i].value == JTL_V_AVOL_MUTE && (int)i < dac_on);
    }
}

static void test_route_and_digital_volume(void)
{
    struct jtl_op all[JTL_INIT_MAX + 8 + JTL_VOLUME_MAX];
    size_t n = init_list(all);
    size_t m = jtl_mute_ops(1, all + n, 4);
    m += jtl_mute_ops(0, all + n + m, 4);
    n += m;
    CHECK(find_op(all, n, JTL_P1, JTL_R_ROUTE, 0) >= 0);
    for (unsigned cc = 0; cc <= 127; cc++)
        for (unsigned ceil = 0; ceil <= 116; ceil += 4) {
            struct jtl_op v[JTL_VOLUME_MAX];
            CHECK(jtl_volume_ops(cc, ceil, v, JTL_VOLUME_MAX) == JTL_VOLUME_MAX);
            CHECK(v[0].reg == JTL_R_AVOL_L && v[1].reg == JTL_R_AVOL_R && v[0].page == JTL_P1 && v[1].page == JTL_P1);
            CHECK(v[0].value == jdv_reg(cc, ceil) && v[1].value == v[0].value);
            memcpy(all + n, v, sizeof v);
            for (size_t i = 0; i < n + JTL_VOLUME_MAX; i++) {
                if (all[i].kind != JTL_WRITE)
                    continue;
                if (all[i].page == JTL_P1 && all[i].reg == JTL_R_ROUTE)
                    CHECK(all[i].value == 0x44 && all[i].value != JTL_V_ROUTE_DIRECT_FORBIDDEN);
                if (all[i].page == JTL_P0 && (all[i].reg == JTL_R_DVOL_L || all[i].reg == JTL_R_DVOL_R))
                    CHECK(all[i].value == 0);
            }
        }
    /* and nothing else of the volume ops: the muting one never touches the digital volume either */
    struct jtl_op mu[4];
    size_t mn = jtl_mute_ops(1, mu, 4);
    for (size_t i = 0; i < mn; i++)
        CHECK(!(mu[i].kind == JTL_WRITE && mu[i].page == JTL_P0 && (mu[i].reg == JTL_R_DVOL_L || mu[i].reg == JTL_R_DVOL_R)));
}

static void test_pll_matches_table_6_28(void)
{
    /* TI Table 6-28, PLL_CLKIN 3.072 MHz: P=1 R=4 J=7 D=0 NDAC=2 MDAC=7 DOSR=128, fS 48 kHz */
    struct jtl_op ops[JTL_INIT_MAX];
    size_t n = init_list(ops);
    struct fake f;
    fake_init(&f);
    struct jtl_bus b = bus_of(&f);
    uint8_t page = JTL_PAGE_UNKNOWN;
    CHECK(jtl_run(ops, n, &b, &page) == 0);
    int pr = logged(&f, 0, 5), j = logged(&f, 0, 6), dm = logged(&f, 0, 7), dl = logged(&f, 0, 8);
    int nd = logged(&f, 0, 11), md = logged(&f, 0, 12), om = logged(&f, 0, 13), ol = logged(&f, 0, 14);
    CHECK(pr >= 0 && (pr & 0x80));                             /* PLL on */
    CHECK(((pr >> 4) & 7) == 1);                               /* P */
    CHECK((pr & 15) == 4);                                     /* R */
    CHECK(j == 7 && ((dm << 8) | dl) == 0);                    /* J, D */
    CHECK(nd == 0x82 && (nd & 0x7F) == 2);                     /* NDAC on, 2 */
    CHECK(md == 0x87 && (md & 0x7F) == 7);                     /* MDAC on, 7 */
    CHECK(((om << 8) | ol) == 128);                            /* DOSR */
    CHECK(logged(&f, 0, 4) == 0x07);                           /* PLL_CLKIN = BCLK, CODEC_CLKIN = PLL_CLK */
    CHECK(logged(&f, 0, 27) == 0x30);
    /* the arithmetic: fS = PLL_CLKIN * R * J / (P * NDAC * MDAC * DOSR) = 48 kHz for the 3.072 MHz BCLK of 32-bit stereo */
    unsigned long long clk = 48000ull * 2 * 32;
    CHECK(clk == 3072000ull);
    unsigned long long num = clk * (unsigned)(pr & 15) * (unsigned)j;
    unsigned long long den = (unsigned)((pr >> 4) & 7) * (unsigned)(nd & 0x7F) * (unsigned)(md & 0x7F) * 128ull;
    CHECK(num == 48000ull * den);
    /* the constants agree with what was written */
    CHECK(JTL_PLL_P == 1 && JTL_PLL_R == 4 && JTL_PLL_J == 7 && JTL_PLL_D == 0 && JTL_NDAC == 2 && JTL_MDAC == 7 && JTL_DOSR == 128);
}

static void test_registers_in_map(void)
{
    struct jtl_op all[JTL_INIT_MAX + 8];
    size_t n = init_list(all);
    n += jtl_mute_ops(1, all + n, 4);
    n += jtl_mute_ops(0, all + n, 4);
    for (size_t i = 0; i < n; i++)
        if (all[i].kind == JTL_WRITE)
            CHECK(in_map(all[i].page, all[i].reg));
    for (unsigned cc = 0; cc <= 127; cc += 9) {
        struct jtl_op v[JTL_VOLUME_MAX];
        CHECK(jtl_volume_ops(cc, 0, v, JTL_VOLUME_MAX) == 2);
        CHECK(in_map(v[0].page, v[0].reg) && in_map(v[1].page, v[1].reg));
    }
    /* the class-D speaker amplifier (1.32, 1.42, 1.38) and the digital page-0 mute value are never written otherwise */
    CHECK(find_op(all, n, JTL_P1, 32, 0) < 0 && find_op(all, n, JTL_P1, 42, 0) < 0 && find_op(all, n, JTL_P1, 38, 0) < 0);
    /* the page register is never an op */
    for (size_t i = 0; i < n; i++)
        CHECK(!(all[i].kind == JTL_WRITE && all[i].reg == JTL_R_PAGE));
}

static void test_mute_and_cfg(void)
{
    struct jtl_op mu[4];
    CHECK(jtl_mute_ops(1, mu, 4) == 4);
    CHECK(mu[0].reg == JTL_R_AVOL_L && mu[0].value == 0x7F && mu[1].reg == JTL_R_AVOL_R && mu[1].value == 0x7F);
    CHECK(mu[2].kind == JTL_DELAY && mu[2].delay_ms >= JTL_SOFTSTEP_MS);          /* the soft step finishes before the DAC mute */
    CHECK(mu[3].page == JTL_P0 && mu[3].reg == JTL_R_DAC_MUTE && mu[3].value == 0x0C);
    struct jtl_op un[1];
    CHECK(jtl_mute_ops(0, un, 1) == 1 && un[0].reg == JTL_R_DAC_MUTE && un[0].value == 0x00);
    CHECK(jtl_mute_ops(1, mu, 3) == 0 && jtl_mute_ops(0, un, 0) == 0);
    struct jtl_op v[1];
    CHECK(jtl_volume_ops(5, 0, v, 1) == 0);
    /* the config only moves the de-pop time (page 1 reg 33) */
    struct jtl_op a[JTL_INIT_MAX], b[JTL_INIT_MAX];
    struct jtl_cfg c1 = jtl_cfg_default(), c2 = { 0x16 };
    size_t na = jtl_init_ops(&c1, a, JTL_INIT_MAX), nb = jtl_init_ops(&c2, b, JTL_INIT_MAX);
    CHECK(na == nb && na > 0 && na <= JTL_INIT_MAX);
    for (size_t i = 0; i < na; i++) {
        int is_time = a[i].kind == JTL_WRITE && a[i].page == JTL_P1 && a[i].reg == JTL_R_HPTIME;
        CHECK(is_time ? (a[i].value == JTL_V_HPTIME_DEFAULT && b[i].value == 0x16) : memcmp(&a[i], &b[i], sizeof a[i]) == 0);
    }
    CHECK(jtl_init_ops(&c1, a, na - 1) == 0);                  /* too small a buffer: nothing */
}

static void test_bus_failure_and_delays(void)
{
    struct jtl_op ops[JTL_INIT_MAX];
    size_t n = init_list(ops);
    struct fake f;
    fake_init(&f);
    f.fail_at = 7;
    struct jtl_bus b = bus_of(&f);
    uint8_t page = JTL_PAGE_UNKNOWN;
    CHECK(jtl_run(ops, n, &b, &page) == -5);
    CHECK(f.n == 7 && page == JTL_PAGE_UNKNOWN);               /* stopped at the failure; the page is unknown again */
    fake_init(&f);
    page = JTL_PAGE_UNKNOWN;
    CHECK(jtl_run(ops, n, &b, &page) == 0);
    CHECK(f.delays == 3 && f.delay_total == JTL_RESET_WAIT_MS + JTL_PLL_WAIT_MS + JTL_HP_SETTLE_MS);
}

int main(void)
{
    test_page_only_on_change();
    test_order();
    test_route_and_digital_volume();
    test_pll_matches_table_6_28();
    test_registers_in_map();
    test_mute_and_cfg();
    test_bus_failure_and_delays();
    printf("%d checks, %d failed\n", checks, fails);
    return fails;
}
