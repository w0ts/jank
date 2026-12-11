/* SPDX-License-Identifier: GPL-3.0-only */
#include "jank_dacdbg.h"

static size_t put32(uint8_t *o, uint32_t v)
{
    o[0] = (uint8_t)(v >> 24);
    o[1] = (uint8_t)(v >> 16);
    o[2] = (uint8_t)(v >> 8);
    o[3] = (uint8_t)v;
    return 4;
}

static size_t put16(uint8_t *o, uint16_t v)
{
    o[0] = (uint8_t)(v >> 8);
    o[1] = (uint8_t)v;
    return 2;
}

static uint16_t sat_u16(uint32_t v) { return v > 0xFFFFu ? 0xFFFFu : (uint16_t)v; }

static uint16_t sat_s16(int32_t v)
{
    if (v > 32767)
        v = 32767;
    if (v < -32768)
        v = -32768;
    return (uint16_t)(int16_t)v;
}

size_t jdd_pack(const struct jdd_line *l, uint8_t out[JDD_LINE_BYTES])
{
    size_t k = 0;
    out[k++] = JDD_FORMAT;
    out[k++] = l->kind;
    k += put32(out + k, l->ms);
    k += put32(out + k, l->underruns);
    k += put32(out + k, l->dma_dry);
    k += put32(out + k, l->trims_drop);
    k += put32(out + k, l->trims_insert);
    k += put32(out + k, l->overrun_frames);
    k += put32(out + k, l->usb_good);
    k += put32(out + k, l->usb_bad);
    k += put16(out + k, sat_u16(l->gap_us / 100u));
    k += put16(out + k, sat_u16(l->fill));
    k += put16(out + k, sat_s16(l->rate_ppm));
    return k;
}

int jdd_due(uint32_t now_ms, uint32_t last_ms, uint32_t under, uint32_t last_under, uint32_t dry, uint32_t last_dry)
{
    uint32_t since = now_ms - last_ms;
    if (since >= JDD_EVENT_GAP_MS && under != last_under)
        return JDD_UNDER;
    if (since >= JDD_EVENT_GAP_MS && dry != last_dry)
        return JDD_DRY;
    if (since >= JDD_TICK_MS)
        return JDD_TICK;
    return -1;
}
