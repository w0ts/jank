/* SPDX-License-Identifier: GPL-3.0-only */
#include "jank_tlvdac.h"
#include "jank_dacvol.h"

#define W(p, r, v) { JTL_WRITE, (p), (r), (v), 0 }
#define D(ms) { JTL_DELAY, 0, 0, 0, (ms) }

/* Steps 1-23 of docs/dn2-dac.md section 2, in TI's order (6.3.10.14 / 6.3.10.15) */
static const struct jtl_op init_tab[] = {
    W(JTL_P0, JTL_R_SWRST, 0x01),                                   /* 1: software reset (self-clearing) */
    D(JTL_RESET_WAIT_MS),
    W(JTL_P0, JTL_R_CLKMUX, JTL_V_CLKMUX),                          /* 2: PLL_CLKIN = BCLK, CODEC_CLKIN = PLL_CLK */
    W(JTL_P0, JTL_R_PLL_J, JTL_PLL_J),                              /* 3: J = 7 */
    W(JTL_P0, JTL_R_PLL_DMSB, (JTL_PLL_D >> 8) & 0x3F),             /* 4: D = 0, MSB first, takes effect at the LSB */
    W(JTL_P0, JTL_R_PLL_DLSB, JTL_PLL_D & 0xFF),
    W(JTL_P0, JTL_R_PLL_PR, JTL_V_PLL_PR),                          /* 5: PLL on, P = 1, R = 4 */
    D(JTL_PLL_WAIT_MS),                                             /* 6 */
    W(JTL_P0, JTL_R_NDAC, JTL_V_NDAC),                              /* 7 */
    W(JTL_P0, JTL_R_MDAC, JTL_V_MDAC),                              /* 8 */
    W(JTL_P0, JTL_R_DOSR_MSB, (JTL_DOSR >> 8) & 0x03),              /* 9: DOSR = 128 */
    W(JTL_P0, JTL_R_DOSR_LSB, JTL_DOSR & 0xFF),
    W(JTL_P0, JTL_R_IFACE, JTL_V_IFACE),                            /* 10: I2S, 32 bit, slave */
    W(JTL_P0, JTL_R_VOLPIN, 0x00),                                  /* 11: volume pin control off */
    W(JTL_P1, JTL_R_HPCTL, JTL_V_HPCTL_OFF),                        /* 13: common mode 1.35 V, drivers off */
    W(JTL_P1, JTL_R_HPTIME, JTL_V_HPTIME_DEFAULT),                  /* 14: de-pop times (patched from the config) */
    W(JTL_P1, JTL_R_ROUTE, JTL_V_ROUTE),                            /* 15: DAC -> mixer amplifier */
    W(JTL_P1, JTL_R_AVOL_L, JTL_V_AVOL_MUTE),                       /* 16: analog volume muted */
    W(JTL_P1, JTL_R_AVOL_R, JTL_V_AVOL_MUTE),
    W(JTL_P1, JTL_R_HPDRV_L, JTL_V_HPDRV_MUTED),                    /* 17: driver PGA 0 dB, driver muted */
    W(JTL_P1, JTL_R_HPDRV_R, JTL_V_HPDRV_MUTED),
    W(JTL_P1, JTL_R_HPCTL, JTL_V_HPCTL_ON),                         /* 18: HP drivers power on */
    D(JTL_HP_SETTLE_MS),                                            /* 19 */
    W(JTL_P0, JTL_R_DAC_SETUP, JTL_V_DAC_SETUP),                    /* 20: both DACs on */
    W(JTL_P0, JTL_R_DVOL_L, JTL_V_DVOL_0DB),                        /* 21: digital volume 0 dB */
    W(JTL_P0, JTL_R_DVOL_R, JTL_V_DVOL_0DB),
    W(JTL_P0, JTL_R_DAC_MUTE, JTL_V_DAC_MUTE_OFF),                  /* 22: unmute the DACs */
    W(JTL_P1, JTL_R_HPDRV_L, JTL_V_HPDRV_ON),                       /* 23: unmute the HP drivers (last) */
    W(JTL_P1, JTL_R_HPDRV_R, JTL_V_HPDRV_ON),
};
#define INIT_N (sizeof init_tab / sizeof init_tab[0])

struct jtl_cfg jtl_cfg_default(void)
{
    struct jtl_cfg c = { JTL_V_HPTIME_DEFAULT };
    return c;
}

size_t jtl_init_ops(const struct jtl_cfg *cfg, struct jtl_op *out, size_t cap)
{
    if (!out || !cfg || cap < INIT_N)
        return 0;
    for (size_t i = 0; i < INIT_N; i++) {
        out[i] = init_tab[i];
        if (out[i].kind == JTL_WRITE && out[i].page == JTL_P1 && out[i].reg == JTL_R_HPTIME)
            out[i].value = cfg->hp_time;
    }
    return INIT_N;
}

size_t jtl_volume_ops(unsigned cc, unsigned ceil, struct jtl_op *out, size_t cap)
{
    if (!out || cap < JTL_VOLUME_MAX)
        return 0;
    uint8_t v = jdv_reg(cc, ceil);
    const struct jtl_op l = W(JTL_P1, JTL_R_AVOL_L, 0), r = W(JTL_P1, JTL_R_AVOL_R, 0);
    out[0] = l;
    out[1] = r;
    out[0].value = v;
    out[1].value = v;
    return JTL_VOLUME_MAX;
}

size_t jtl_mute_ops(int on, struct jtl_op *out, size_t cap)
{
    static const struct jtl_op mute[] = {
        W(JTL_P1, JTL_R_AVOL_L, JTL_V_AVOL_MUTE), W(JTL_P1, JTL_R_AVOL_R, JTL_V_AVOL_MUTE),
        D(JTL_SOFTSTEP_MS), W(JTL_P0, JTL_R_DAC_MUTE, JTL_V_DAC_MUTE_ON),
    };
    static const struct jtl_op unmute[] = { W(JTL_P0, JTL_R_DAC_MUTE, JTL_V_DAC_MUTE_OFF) };
    const struct jtl_op *src = on ? mute : unmute;
    size_t n = on ? sizeof mute / sizeof mute[0] : sizeof unmute / sizeof unmute[0];
    if (!out || cap < n)
        return 0;
    for (size_t i = 0; i < n; i++)
        out[i] = src[i];
    return n;
}

int jtl_run(const struct jtl_op *ops, size_t n, const struct jtl_bus *bus, uint8_t *page)
{
    for (size_t i = 0; i < n; i++) {
        if (ops[i].kind == JTL_DELAY) {
            bus->delay_ms(bus->ctx, ops[i].delay_ms);
            continue;
        }
        int rc = 0;
        if (ops[i].page != *page) {
            rc = bus->write(bus->ctx, JTL_R_PAGE, ops[i].page);
            if (!rc)
                *page = ops[i].page;
        }
        if (!rc)
            rc = bus->write(bus->ctx, ops[i].reg, ops[i].value);
        if (rc) {
            *page = JTL_PAGE_UNKNOWN;
            return rc;
        }
    }
    return 0;
}
