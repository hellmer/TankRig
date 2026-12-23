/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The knobs' functions (see fx_knob.h). */
#include "fx_knob.h"
#include "fx_switch.h"

#define BLK(f) ((f) >> 5)
#define PRM(f) ((f) & 31u)

static struct {
    uint16_t f, at, wrote;                      /* the function it was at rest with, where, and the last value it gave */
    uint16_t told;                              /* where it was when the editor last heard of it */
    uint8_t on, seen;                           /* it has its parameter; it has been read */
} kn[KNOBS];

/* a parameter of a block, or a path's level or polarity: what a scene holds, so not the capture's rate */
static int valid(uint32_t f)
{
    const uint32_t b = BLK(f), p = PRM(f);
    if (f == 0u)
        return 1;
    if (b >= FX_BLOCKS || p >= fx_nparams[b])
        return 0;
    return b == FX_PAR ? p >= PAR_LEVEL_A : FX_IS_BLOCK(b) && !(b == FX_NAM && p >= NAM_LOADED);
}

int kn_set(uint32_t k, uint32_t v)
{
    if (k >= KNOBS || !valid(v))
        return 0;
    fx_p[FX_KNOBS][k] = (uint16_t)v;
    return 1;
}

void kn_preset_apply(const uint8_t *b)
{
    uint32_t k;
    for (k = 0; k < KNOBS; k++)
        if (!b || !kn_set(k, b[2u * k] | (uint32_t)b[2u * k + 1u] << 8))
            fx_p[FX_KNOBS][k] = 0;
}

static uint32_t away(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

void kn_turn(uint32_t k, uint32_t pos)
{
    const uint32_t f = fx_p[FX_KNOBS][k], b = BLK(f), p = PRM(f);
    uint32_t v;
    if (!kn[k].seen) {                          /* (the first reading: where it is, not a turn) */
        kn[k].seen = 1;
        kn[k].told = kn[k].at = (uint16_t)pos;
    }
    if (away(pos, kn[k].told) >= KN_GRAB) {
        kn[k].told = (uint16_t)pos;
        fx_p[FX_KNOBS][KN_MOVED] = (uint16_t)(k + 2u);
        fs_mark(FX_KNOBS, KN_MOVED);
    }
    if (f != kn[k].f || (kn[k].on && fx_p[b][p] != kn[k].wrote)) {     /* another function, or something else moved it */
        kn[k].f = (uint16_t)f;
        kn[k].at = (uint16_t)pos;
        kn[k].on = 0;
    }
    if (!f || (!kn[k].on && away(pos, kn[k].at) < KN_GRAB))
        return;
    kn[k].on = 1;
    v = pos * (fx_pmax[b][p] + 1u) >> 10;       /* (each value of a short one, as many degrees; a switch, half way) */
    if (v != fx_p[b][p] && fx_set(b, p, v))
        fs_mark(b, p);
    kn[k].wrote = (uint16_t)v;
}

uint32_t kn_mask(void)
{
    uint32_t k, m = 1;
    for (k = 0; k < KNOBS; k++)
        if (fx_p[FX_KNOBS][k]) m |= 2u << k;
    return m;
}
