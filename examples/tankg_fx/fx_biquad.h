/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Biquads for the equaliser and the resonance remover: peaking and shelving filters from R. Bristow-Johnson's
 * "Audio EQ Cookbook" formulas, run as transposed direct form II. Coefficients are worked out once a block at most. */
#pragma once
#include "fx_dsp.h"

struct bq { float b0, b1, b2, a1, a2; };        /* normalised: a0 = 1 */
struct bq_st { float z1, z2; };

/* sine and cosine of w in 0..pi (Taylor series to x^11 / x^12: error under 2e-7; the cookbook needs cos(w) close to
 * 1 exact for low frequencies, where a coarse sine would move the filter) */
static inline void bq_sincos(float w, float *s, float *c)
{
    const float x2 = w * w;
    *s = w * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f * (1.0f - x2 / 110.0f)))));
    *c = 1.0f - x2 / 2.0f * (1.0f - x2 / 12.0f * (1.0f - x2 / 30.0f * (1.0f - x2 / 56.0f * (1.0f - x2 / 90.0f *
         (1.0f - x2 / 132.0f)))));
}

static inline float bq_db_amp(float db) { return mfx_exp2(db * 0.0830482f); }   /* 10^(dB / 40): the cookbook's A */

/* kind 0 peaking (q), 1 low shelf, 2 high shelf (slope 1) */
static inline struct bq bq_design(int kind, float hz, float db, float q)
{
    struct bq f;
    float s, c, a = bq_db_amp(db), al, b0, b1, b2, a0, a1, a2, sa;
    bq_sincos(2.0f * MFX_PI * hz / MFX_SR, &s, &c);
    if (kind == 0) {
        al = s / (2.0f * q);
        b0 = 1.0f + al * a; b1 = -2.0f * c; b2 = 1.0f - al * a;
        a0 = 1.0f + al / a; a1 = -2.0f * c; a2 = 1.0f - al / a;
    } else {
        al = s * 0.70710678f;                   /* slope 1: sin(w) / 2 * sqrt(2) */
        sa = 2.0f * mfx_exp2(db * 0.0415241f) * al;   /* 2 sqrt(A) alpha */
        if (kind == 1) {
            b0 = a * ((a + 1.0f) - (a - 1.0f) * c + sa); b1 = 2.0f * a * ((a - 1.0f) - (a + 1.0f) * c);
            b2 = a * ((a + 1.0f) - (a - 1.0f) * c - sa);
            a0 = (a + 1.0f) + (a - 1.0f) * c + sa; a1 = -2.0f * ((a - 1.0f) + (a + 1.0f) * c);
            a2 = (a + 1.0f) + (a - 1.0f) * c - sa;
        } else {
            b0 = a * ((a + 1.0f) + (a - 1.0f) * c + sa); b1 = -2.0f * a * ((a - 1.0f) + (a + 1.0f) * c);
            b2 = a * ((a + 1.0f) + (a - 1.0f) * c - sa);
            a0 = (a + 1.0f) - (a - 1.0f) * c + sa; a1 = 2.0f * ((a - 1.0f) - (a + 1.0f) * c);
            a2 = (a + 1.0f) - (a - 1.0f) * c - sa;
        }
    }
    a0 = 1.0f / a0;
    f.b0 = b0 * a0; f.b1 = b1 * a0; f.b2 = b2 * a0; f.a1 = a1 * a0; f.a2 = a2 * a0;
    return f;
}

static inline float bq_run(const struct bq *f, struct bq_st *z, float x)
{
    float y = f->b0 * x + z->z1;
    z->z1 = f->b1 * x - f->a1 * y + z->z2;
    z->z2 = f->b2 * x - f->a2 * y;
    return y;
}

/* x through a filter that goes from f to `to`, a step a sample (all the filters between two stable ones are stable) */
static inline void bq_glide(struct bq f, const struct bq *to, struct bq_st *z, float *x, uint32_t frames)
{
    const float inv = 1.0f / (float)frames;
    const struct bq d = {(to->b0 - f.b0) * inv, (to->b1 - f.b1) * inv, (to->b2 - f.b2) * inv,
                         (to->a1 - f.a1) * inv, (to->a2 - f.a2) * inv};
    struct bq_st s = *z;
    uint32_t n;
    for (n = 0; n < frames; n++) {
        f.b0 += d.b0; f.b1 += d.b1; f.b2 += d.b2; f.a1 += d.a1; f.a2 += d.a2;
        x[n] = bq_run(&f, &s, x[n]);
    }
    *z = s;
}
