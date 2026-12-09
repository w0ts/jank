/* SPDX-License-Identifier: GPL-3.0-only */
/* TLV320DAC3100 headphone DAC: the register sequences as pure op lists (docs/dn2-dac.md section 2). No ESP-IDF, no I2C, no sleeps:
 * a function fills a caller's array with ops (a write of (page, reg, value), or a delay), and jtl_run() walks a list through a bus
 * the caller gives (the firmware's i2c_master_transmit and a task delay; the host test's fake bus). The page register (reg 0) is
 * never in a list: jtl_run() writes it only when the page changes.
 * Marks as in the doc: values marked [I] are inferred and [O] open: they are named constants to check on the bench. */
#ifndef JANK_TLVDAC_H
#define JANK_TLVDAC_H
#include <stddef.h>
#include <stdint.h>

#define JTL_I2C_ADDR 0x18                  /* TI: I2C address 001 1000 */
#define JTL_PAGE_UNKNOWN 0xFF              /* the executor's page state before the first write */
#define JTL_INIT_MAX 40                    /* room enough for jtl_init_ops (it needs 29) */
#define JTL_VOLUME_MAX 2
#define JTL_MUTE_MAX 4

enum jtl_kind { JTL_WRITE = 0, JTL_DELAY = 1 };

struct jtl_op {
    uint8_t kind;                          /* JTL_WRITE or JTL_DELAY */
    uint8_t page, reg, value;              /* JTL_WRITE */
    uint16_t delay_ms;                     /* JTL_DELAY */
};

/* The I2S side must already clock BCLK + WCLK (PLL input) before the init list runs. The reset pin (low >= 100 ms, high,
 * 10 ms) is the firmware's, not an op. */
struct jtl_cfg {
    uint8_t hp_time;                       /* page 1 reg 33: HP power-on time and step time. [O] choose by ear (doc step 14, question 8) */
};

/* Register map (TI SLAS671C), pages 0 and 1 */
enum {
    JTL_P0 = 0, JTL_P1 = 1,
    JTL_R_PAGE = 0, JTL_R_SWRST = 1,
    JTL_R_CLKMUX = 4, JTL_R_PLL_PR = 5, JTL_R_PLL_J = 6, JTL_R_PLL_DMSB = 7, JTL_R_PLL_DLSB = 8,
    JTL_R_NDAC = 11, JTL_R_MDAC = 12, JTL_R_DOSR_MSB = 13, JTL_R_DOSR_LSB = 14,
    JTL_R_IFACE = 27, JTL_R_DAC_SETUP = 63, JTL_R_DAC_MUTE = 64, JTL_R_DVOL_L = 65, JTL_R_DVOL_R = 66,
    JTL_R_VOLPIN = 116,
    /* page 1 */
    JTL_R_HPCTL = 31, JTL_R_HPTIME = 33, JTL_R_ROUTE = 35, JTL_R_AVOL_L = 36, JTL_R_AVOL_R = 37,
    JTL_R_HPDRV_L = 40, JTL_R_HPDRV_R = 41
};

/* Values. PLL row of TI Table 6-28 for PLL_CLKIN 3.072 MHz: P=1 R=4 J=7 D=0 NDAC=2 MDAC=7 DOSR=128 -> fS 48 kHz */
#define JTL_PLL_P 1
#define JTL_PLL_R 4
#define JTL_PLL_J 7
#define JTL_PLL_D 0
#define JTL_NDAC 2
#define JTL_MDAC 7
#define JTL_DOSR 128
#define JTL_V_CLKMUX 0x07                  /* PLL_CLKIN = BCLK, CODEC_CLKIN = PLL_CLK */
#define JTL_V_PLL_PR 0x94                  /* PLL on (D7), P = 1 (D6-D4), R = 4 (D3-D0) */
#define JTL_V_NDAC 0x82                    /* on (D7), 2 */
#define JTL_V_MDAC 0x87                    /* on (D7), 7 */
#define JTL_V_IFACE 0x30                   /* I2S, 32-bit word, BCLK and WCLK inputs (slave) */
#define JTL_V_HPTIME_DEFAULT 0x4E          /* power-on time 1001 (1.22 s), step time 11 (3.9 ms). TI's example comment says 800 ms [O] */
#define JTL_V_HPCTL_OFF 0x04               /* common mode 1.35 V, drivers off, D2 = 1 */
#define JTL_V_HPCTL_ON 0xC4                /* HPL + HPR on. TI's example writes 0xC2; the table says D2 = 1 [I, check on the bench] */
#define JTL_V_ROUTE 0x44                   /* DAC -> mixer amplifier. NEVER 0x88: that is "direct to HP", it bypasses the volume */
#define JTL_V_ROUTE_DIRECT_FORBIDDEN 0x88
#define JTL_V_AVOL_MUTE 0x7F               /* D7 = 0 (not routed), code 127 */
#define JTL_V_HPDRV_MUTED 0x02             /* PGA 0 dB, driver muted (D2 = 0) */
#define JTL_V_HPDRV_ON 0x06                /* driver unmuted (D2 = 1) */
#define JTL_V_DAC_SETUP 0xD4               /* both DACs on, L -> L, R -> R, one volume step per sample */
#define JTL_V_DAC_MUTE_ON 0x0C             /* both DACs muted (reset value) */
#define JTL_V_DAC_MUTE_OFF 0x00
#define JTL_V_DVOL_0DB 0x00                /* digital volume 0 dB: the data path stays at full scale */
#define JTL_PLL_WAIT_MS 10                 /* TI: PLL_CLK available typically after 10 ms */
#define JTL_RESET_WAIT_MS 10
#define JTL_HP_SETTLE_MS (1220 + 50)       /* power-on time of 1001 + 50 ms [I] (the alternative is polling reg 40 / 41 D0) */
#define JTL_SOFTSTEP_MS 10                 /* wait for the soft-stepped analog volume before the DAC mute [I] */

/* The config for the default (hp_time = JTL_V_HPTIME_DEFAULT). */
struct jtl_cfg jtl_cfg_default(void);

/* Steps 1-23 of the doc: software reset ... unmute last. Ends with the analog volume at mute (not routed); the volume is
 * jtl_volume_ops()'s. Returns the number of ops, or 0 when `cap` is too small. */
size_t jtl_init_ops(const struct jtl_cfg *cfg, struct jtl_op *out, size_t cap);
/* Step 24 / the runtime volume: HPL and HPR analog gain from the DN2's cc (jank_dacvol.h). 0 or JTL_VOLUME_MAX ops. */
size_t jtl_volume_ops(unsigned cc, unsigned ceil, struct jtl_op *out, size_t cap);
/* Runtime mute (on = 1: analog volume to mute, wait the soft step, then the DAC mute) or unmute (on = 0: the DAC mute off; the
 * volume follows with jtl_volume_ops). 0 when `cap` is too small. */
size_t jtl_mute_ops(int on, struct jtl_op *out, size_t cap);

/* The bus the executor writes to: write one register of the current page, wait. Both return 0 on success. */
struct jtl_bus {
    int (*write)(void *ctx, uint8_t reg, uint8_t value);
    void (*delay_ms)(void *ctx, unsigned ms);
    void *ctx;
};
/* Walks `ops`, writing the page register only when the page differs from *page (start with JTL_PAGE_UNKNOWN; it is updated).
 * Returns 0, or the first failing bus result (the walk stops there; *page is then unknown again). */
int jtl_run(const struct jtl_op *ops, size_t n, const struct jtl_bus *bus, uint8_t *page);
#endif
