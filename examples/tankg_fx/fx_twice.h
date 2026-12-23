/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Up to twice the rate and back, for the blocks that clip (the fuzz, the Tube Screamer): the 39-tap half-band of
 * fx_fuzz_hb.h each way, 19 samples late in all. */
#pragma once
#include <stdint.h>
#include "fx_fuzz_hb.h"

#define INLINE static inline __attribute__((always_inline))
#define SUB 32u                                 /* samples a stage at a time: each stage's state fits the registers */
#define PAST (HB_N - 1u)
#define TWICE_LATE 19u

struct twice {                                  /* the half-bands' samples: the past ones, then this stretch's */
    float up[PAST + SUB], dn[PAST + SUB], odd[HB_N / 2 + SUB];
};

/* the half-band's taps over HB_N samples from each of p's n (oldest first; symmetric: half the products). One output at a
 * time: two at once share their reads, but the taps then do not fit the registers, and it measured slower */
INLINE void taps(const float *p, float *y, uint32_t step, uint32_t n)
{
    uint32_t i;
    for (; n; n--, p++, y += step) {
        float a = 0.0f;
        for (i = 0; i < HB_N / 2; i++) a += hb[i] * (p[i] + p[HB_N - 1u - i]);
        *y = a;
    }
}

static inline void keep(float *line, uint32_t past, uint32_t n)      /* the last ones, for the next stretch */
{
    uint32_t i;
    for (i = 0; i < past; i++) line[i] = line[i + n];
}

/* up: the even output is the taps' sum, the odd one the input from half the filter back (the center). y: 2 n samples.
 * gentle: six taps, with the same delay, for the Big Muff: its first transistor has already taken the highs away (6 dB an
 * octave from 1.1 kHz), and its first clipper takes away what is left over 22 kHz */
INLINE void twice(struct twice *s, const float *x, float *y, uint32_t n, int gentle)
{
    uint32_t i;
    for (i = 0; i < n; i++) s->up[PAST + i] = x[i];
    if (gentle)
        for (i = 0; i < n; i++) {
            const float *p = &s->up[i + HB_N / 2 - 3u];
            y[2 * i] = (150.0f / 256.0f) * (p[2] + p[3]) - (25.0f / 256.0f) * (p[1] + p[4]) + (3.0f / 256.0f) * (p[0] + p[5]);
            y[2 * i + 1] = p[3];
        }
    else {
        taps(s->up, y, 2u, n);
        for (i = 0; i < n; i++) {
            y[2 * i] *= 2.0f;
            y[2 * i + 1] = s->up[i + HB_N / 2];
        }
    }
    keep(s->up, PAST, n);
}

/* down: the even samples through the taps, the odd ones through the center */
INLINE void half(struct twice *s, const float *y, float *x, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        s->dn[PAST + i] = y[2 * i];
        s->odd[HB_N / 2 + i] = y[2 * i + 1];
    }
    taps(s->dn, x, 1u, n);
    for (i = 0; i < n; i++) x[i] += 0.5f * s->odd[i];
    keep(s->dn, PAST, n);
    keep(s->odd, HB_N / 2, n);
}

static int quiet(const float *x, uint32_t frames, float most)   /* (playing, it stops at the first samples) */
{
    uint32_t n;
    for (n = 0; n < frames; n++)
        if (x[n] > most || x[n] < -most) return 0;
    return 1;
}
