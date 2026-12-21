/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 18. Fuzz, two kinds (knob c): a Big Muff and a Fuzz Face, as their sound goes, not their circuits.
 *   main  fuzz (the gain into the clipping)        b  volume
 *   a     tone: Big Muff, from its lows to its highs (the mid scoop in between); Fuzz Face, dark to bright
 *   c     the kind: up to noon a Big Muff, from noon a Fuzz Face        mix: the clean signal in, for a bass's lows
 * Big Muff: two soft clipping stages in a row, each followed by a low-pass, then its tone control: a 400 Hz
 * low-pass and a 1.2 kHz high-pass, blended. Fuzz Face: one stage that clips each side differently (the
 * negative one earlier and harder: the even harmonics of a single biased transistor), a DC blocker, then a gentle
 * low-pass. The low end goes in from 25 Hz, for a bass. The clipping runs at twice the rate (a 39-tap half-band up
 * and down, fx_fuzz_hb.h) and antialiased (adaa below), so the harmonics above 22 kHz hardly fold back into the sound. */
#include "fx_multi.h"
#include "fx_dsp.h"
#include "fx_fuzz_hb.h"

struct side {
    float up[2 * HB_N], dn[2 * HB_N], odd[2 * HB_N];   /* histories, each twice: h[at .. at + HB_N) newest first */
    float hp, c1, c2, dc_x, dc_y, lo, hi, t1, t2;
    float x1[2], f1[2];                         /* each clipper's last input and its antiderivative there */
    uint32_t at;
};
struct state {
    struct side s[2];
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "fuzz: more than the arena");

#define SR2 (2.0f * MFX_SR)

static inline float lp2(float hz) { const float w = 2.0f * MFX_PI * hz / SR2; return w / (1.0f + w); }   /* at 2x */

static inline float dot(const float *h)       /* (the taps are symmetric: half the products) */
{
    float y = 0.0f;
    uint32_t i;
    for (i = 0; i < HB_N / 2; i++) y += hb[i] * (h[i] + h[HB_N - 1u - i]);
    return y;
}

/* the clipper: 1.5 x - 0.5 x^3 inside +-1, flat outside; its antiderivative F. The Fuzz Face's negative side clips
 * 2.5 times sooner, at 0.6 (G). */
static inline float clip(float x) { return x >= 1.0f ? 1.0f : x <= -1.0f ? -1.0f : x * (1.5f - 0.5f * x * x); }
static inline float F(float x)
{
    float a = x < 0.0f ? -x : x;
    return a >= 1.0f ? a - 0.375f : a * a * (0.75f - 0.125f * a * a);
}
static inline float G(float x) { return x >= 0.0f ? F(x) : 0.24f * F(2.5f * x); }
static inline float gclip(float x) { return x >= 0.0f ? clip(x) : 0.6f * clip(2.5f * x); }

/* antialiased (first-order antiderivative): the clipper's mean between the last input and this one, (F(x) - F(x1)) /
 * (x - x1): what a sharp edge does between two samples is spread instead of folding back as aliasing */
#define INLINE static inline __attribute__((always_inline))
INLINE float adaa(float *x1, float *f1, float x, int asym)
{
    float fx = asym ? G(x) : F(x), d = x - *x1, y;
    y = d > 1e-4f || d < -1e-4f ? (fx - *f1) / d : asym ? gclip(0.5f * (x + *x1)) : clip(0.5f * (x + *x1));
    *x1 = x;
    *f1 = fx;
    return y;
}

INLINE float muff(struct side *s, float x, float g, float c)   /* one sample at 2x */
{
    s->c1 += c * (adaa(&s->x1[0], &s->f1[0], x * g, 0) - s->c1);
    s->c2 += c * (adaa(&s->x1[1], &s->f1[1], s->c1 * 8.0f, 0) - s->c2);
    return s->c2;
}

INLINE float face(struct side *s, float x, float g, float c)
{
    s->c1 += c * (adaa(&s->x1[0], &s->f1[0], x * g, 1) - s->c1);
    return s->c1;
}

static void one(struct side *s, float *x, uint32_t frames, int is_face, float g, float tone, float vol)
{
    const float hp = mfx_lp_coef(25.0f), c = lp2(is_face ? 8000.0f : 5500.0f);
    const float lo = mfx_lp_coef(400.0f), hi = mfx_lp_coef(1200.0f), bright = mfx_lp_coef(mfx_expo(tone, 1500.0f, 12000.0f));
    uint32_t n, at = s->at;
    for (n = 0; n < frames; n++) {
        float in, a, b, y;
        s->hp += hp * (x[n] - s->hp);
        in = x[n] - s->hp;
        at = at ? at - 1u : HB_N - 1u;
        s->up[at] = s->up[at + HB_N] = in;
        /* up: the even output is the taps' sum, the odd one the input from half the filter back (the center) */
        a = 2.0f * dot(&s->up[at]);
        b = s->up[at + HB_N / 2 - 1u];
        a = is_face ? face(s, a, g, c) : muff(s, a, g, c);
        b = is_face ? face(s, b, g, c) : muff(s, b, g, c);
        /* down: the even samples through the taps, the odd ones through the center */
        s->dn[at] = s->dn[at + HB_N] = a;
        s->odd[at] = s->odd[at + HB_N] = b;
        y = dot(&s->dn[at]) + 0.5f * s->odd[at + HB_N / 2];
        if (is_face) {
            s->dc_y = y - s->dc_x + 0.995f * s->dc_y;   /* (the asymmetry leaves an offset) */
            s->dc_x = y;
            s->t1 += bright * (s->dc_y - s->t1);
            s->t2 += bright * (s->t1 - s->t2);
            y = 1.3f * s->t2;
        } else {
            s->lo += lo * (y - s->lo);
            s->hi += hi * (y - s->hi);
            y = 1.6f * ((1.0f - tone) * s->lo + tone * (y - s->hi));
        }
        x[n] = y * vol;
    }
    s->at = at;
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    const int is_face = k->c >= 0.5f;
    const float g = is_face ? mfx_expo(k->main, 2.0f, 200.0f) : mfx_expo(k->main, 4.0f, 400.0f), vol = k->b * k->b;
    one(&s->s[0], l, frames, is_face, g, k->a, vol);
    if (r != l) one(&s->s[1], r, frames, is_face, g, k->a, vol);
}

const struct mfx_effect mfx_fuzz = {"Fuzz", sizeof(struct state), process};
