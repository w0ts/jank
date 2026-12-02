/* SPDX-License-Identifier: GPL-3.0-only */
/* The LED language of a unit without a screen (jank_led.h). */
#include "jank_led.h"
#include "jank_core.h"
#include "jank_ui.h"

static int put(uint8_t rgb[3], uint8_t r, uint8_t g, uint8_t b)
{
    rgb[0] = r;
    rgb[1] = g;
    rgb[2] = b;
    return r || g || b;
}

uint32_t jlg_batt_period_ms(int pct)
{
    int span = JLG_BATT_LOW_PCT - JLG_BATT_CRIT_PCT, k = pct - JLG_BATT_CRIT_PCT;
    if (k < 0)
        k = 0;
    if (k > span)
        k = span;
    return JLG_BATT_FAST_MS + (JLG_BATT_SLOW_MS - JLG_BATT_FAST_MS) * (uint32_t)k / (uint32_t)span;
}

static uint8_t breath(uint32_t now_ms)
{
    uint32_t t = now_ms % JLG_BREATH_MS, half = JLG_BREATH_MS / 2u;
    uint32_t up = t < half ? t : JLG_BREATH_MS - t;               /* 0 .. half .. 0 */
    return (uint8_t)(JLG_BREATH_MAX * up / half);
}

int jlg_host_lit(uint32_t now_ms)
{
    uint32_t p = now_ms % JLG_HOST_PERIOD_MS;
    return p < JLG_HOST_FLASH_MS || (p >= JLG_HOST_FLASH_MS + JLG_HOST_GAP_MS && p < 2u * JLG_HOST_FLASH_MS + JLG_HOST_GAP_MS);
}

int jlg_host_overlay(int lit, uint32_t now_ms, int host)
{
    return host && jlg_host_lit(now_ms) ? !lit : lit;
}

static int background(const struct jlg_state *s, uint8_t rgb[3])
{
    if (s->host == JLG_HOST_STREAMING)
        return put(rgb, JLG_HOST_AUDIO_RGB);
    if (s->host == JLG_HOST_SCANNING)
        return put(rgb, JLG_HOST_SCAN_RGB);
    if (s->host)
        return put(rgb, JLG_HOST_RGB);
    return put(rgb, 0, 0, 0);
}

int jlg_color(const struct jlg_state *s, uint8_t rgb[3])
{
    if (s->net_show)
        return s->net_show == 1u ? put(rgb, JLG_NET_JANK_RGB) : s->net_show == 3u ? put(rgb, JLG_NET_BOTH_RGB) : put(rgb, JLG_NET_WIFI_RGB);
    if (!s->on_usb && s->batt_pct >= 0 && s->batt_pct < JLG_BATT_LOW_PCT &&
        s->now_ms % jlg_batt_period_ms(s->batt_pct) < JLG_BATT_FLASH_MS)
        return put(rgb, JLG_BATT_RGB);
    if (s->running && s->joined) {
        if (!jk_led_lit(0, 1, s->beat_ub, s->mpb, s->quantum))
            return background(s, rgb);
        if (s->low_conf)
            return put(rgb, JLG_LOWCONF_RGB);
        if (jk_led_bar_one(s->beat_ub, s->quantum))   /* the 1 in the LCD's amber, on the LCD's rule: Link's beat on the quantum, lock or not (2026-11-30) */
            return put(rgb, JK_LED_ONE_RGB);
        return put(rgb, JLG_BEAT_RGB);
    }
    if (s->armed)                                    /* waiting to start: green, fast; the off half shows the background */
        return s->now_ms / JLG_ARMED_HALF_MS % 2u == 0u ? put(rgb, JLG_ARMED_RGB) : background(s, rgb);
    if (s->joined) {                                 /* the green breath rides on the host's background colour */
        int lit = background(s, rgb);
        rgb[1] = (uint8_t)(rgb[1] + breath(s->now_ms));
        return lit || rgb[1] != 0;
    }
    return background(s, rgb);
}
