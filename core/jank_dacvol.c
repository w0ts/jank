/* SPDX-License-Identifier: GPL-3.0-only */
#include "jank_dacvol.h"

uint8_t jdv_clamp_ceil(unsigned ceil)
{
    return (uint8_t)(ceil > JDV_CODE_MAX ? JDV_CODE_MAX : ceil);
}

uint8_t jdv_code(unsigned cc, unsigned ceil)
{
    if (cc == 0)
        return JDV_CODE_MUTE;
    if (cc > JDV_CC_MAX)
        cc = JDV_CC_MAX;
    unsigned c = jdv_clamp_ceil(ceil);
    unsigned span = JDV_CODE_MAX - c;
    unsigned steps = JDV_CC_MAX - cc;                  /* 0 at the loudest, 126 at cc 1 */
    return (uint8_t)(c + (steps * span + (JDV_CC_MAX - 1) / 2) / (JDV_CC_MAX - 1));
}

uint8_t jdv_reg(unsigned cc, unsigned ceil)
{
    if (cc == 0)
        return JDV_CODE_MUTE;                          /* D7 = 0: the volume is not routed */
    return (uint8_t)(JDV_ROUTE_BIT | jdv_code(cc, ceil));
}

uint8_t jdv_step(unsigned applied, unsigned want)
{
    if (applied > JDV_CC_MAX)
        applied = JDV_CC_MAX;
    if (want > JDV_CC_MAX)
        want = JDV_CC_MAX;
    return (uint8_t)(want > applied ? applied + 1u : want < applied ? applied - 1u : want);
}
