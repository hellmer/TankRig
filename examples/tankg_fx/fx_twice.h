/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Up to twice the rate and back, for the blocks that clip (the fuzz, the Tube Screamer, the saturation): the 39-tap half-band of
 * fx_fuzz_hb.h each way, 19 samples late in all. */
#pragma once
#include <stdint.h>
#include "fx_fuzz_hb.h"

#define INLINE static inline __attribute__((always_inline))
#define SUB 32u                                 /* samples a stage at a time: each stage's state fits the registers */
#define PAST (HB_N - 1u)
#define HALF (HB_N / 2)                         /* the center tap */
#define TWICE_LATE 19u
#define ALONE static __attribute__((noinline))   /* a function of its own: what does not fit its registers is within the
                                                 * first 128 bytes of its stack, where a load costs next to nothing */
/* in a loop: what its pointers point at is never the same memory (for tools/pi32v2_post.py) */
#define APART __asm__ volatile("/* @apart */")
/* a constant the compiler does not know: it keeps it in a register or its stack, where it would write it again at each use */
#define held(x) ({ __typeof__((x) + 0) held_ = (x); __asm__("" : "+r"(held_)); held_; })
#define RARE(x) __builtin_expect(!!(x), 0)

struct twice {                                  /* the half-bands' samples: the past ones, then this stretch's */
    float up[PAST + SUB], dn[PAST + SUB], odd[HALF + SUB];
};

/* the half-band's taps over HB_N samples from each of p's n (oldest first; symmetric: half the products), step apart in y:
 * fx_twice.c */
void hb_taps(const float *p, float *y, uint32_t step, uint32_t n);

/* A stretch of n samples, nothing copied on the way:
 *   the block writes them at up + PAST;
 *   twice(): the even ones at 2x, in even, half as large (or gentle(), at their size); the odd ones are the input from half
 *   the filter back, up + HALF;
 *   the block clips them, two at a time, and writes the even ones at dn + PAST and the odd ones at odd + HALF;
 *   half(): x + half of odd is the result (the odd ones through the center), for the block to add;
 *   twice_keep(): the last ones, for the next stretch */
INLINE void twice(const struct twice *s, float *even, uint32_t n) { hb_taps(s->up, even, 1u, n); }
/* six taps, with the same delay, for the Big Muff: its first transistor has already taken the highs away (6 dB an octave
 * from 1.1 kHz), and its first clipper takes away what is left over 22 kHz */
INLINE void gentle(const struct twice *s, float *even, uint32_t n)
{
    const float *p = &s->up[HALF - 3u];
    for (; n; n--, p++)
        *even++ = (150.0f / 256.0f) * (p[2] + p[3]) - (25.0f / 256.0f) * (p[1] + p[4]) + (3.0f / 256.0f) * (p[0] + p[5]);
}
INLINE void half(const struct twice *s, float *x, uint32_t n) { hb_taps(s->dn, x, 1u, n); }

INLINE void keep(float *line, uint32_t past, uint32_t n)
{
    const float *from = line + n;
    for (; past > 3u; past -= 4u, line += 4, from += 4) {
        const float a = from[0], b = from[1], c = from[2], d = from[3];
        line[0] = a; line[1] = b; line[2] = c; line[3] = d;
    }
    for (; past; past--) *line++ = *from++;
}
static __attribute__((noinline)) void twice_keep(struct twice *s, uint32_t n)
{
    keep(s->up, PAST, n);
    keep(s->dn, PAST, n);
    keep(s->odd, HALF, n);
}

static int quiet(const float *x, uint32_t frames, float most)   /* (playing, it stops at the first samples) */
{
    uint32_t n;
    for (n = 0; n < frames; n++)
        if (x[n] > most || x[n] < -most) return 0;
    return 1;
}
