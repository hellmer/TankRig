/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The half-band's sums (see fx_twice.h): in assembly on the pedal, where each read goes at the same time as some
 * arithmetic; the C here is the same, bit for bit (tools/gen_fuzz_halfband.py test). */
#include "fx_twice.h"
#ifdef __PI32V2__
#include "fx_twice_taps.h"
#else
void hb_taps(const float *p, float *y, uint32_t step, uint32_t n)
{
    uint32_t i;
    for (; n; n--, p++, y += step) {
        float a = 0.0f;
        for (i = 0; i < HB_N / 2; i++) a += hb[i] * (p[i] + p[HB_N - 1u - i]);
        *y = a;
    }
}
#endif
