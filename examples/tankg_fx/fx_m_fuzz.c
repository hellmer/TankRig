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
    float gain;                                 /* the volume it is at: 0 for a moment while the kind changes */
    uint8_t kind;                               /* 1 Big Muff, 2 Fuzz Face, 0 not yet */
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

#define SUB 32u                                 /* samples a stage at a time: each stage's state fits the registers */

INLINE void shape(float *state, float *x1, float *f1, float *y, uint32_t n, float g, float c, int asym)   /* at 2x: a clipper, a low-pass */
{
    float lp = *state, x = *x1, f = *f1;
    for (; n; n--) {
        lp += c * (adaa(&x, &f, *y * g, asym) - lp);
        *y++ = lp;
    }
    *state = lp; *x1 = x; *f1 = f;
}

INLINE void one(struct side *s, float *x, uint32_t frames, int is_face, float g, float tone, float vol)
{
    const float hp = mfx_lp_coef(25.0f), c = lp2(is_face ? 8000.0f : 5500.0f);
    const float lo = mfx_lp_coef(400.0f), hi = mfx_lp_coef(1200.0f), bright = mfx_lp_coef(mfx_expo(tone, 1500.0f, 12000.0f));
    while (frames) {
        const uint32_t m = frames < SUB ? frames : SUB;
        float up[2 * SUB];
        uint32_t n, at = s->at;
        {   /* up: the even output is the taps' sum, the odd one the input from half the filter back (the center) */
            float h = s->hp;
            for (n = 0; n < m; n++) {
                h += hp * (x[n] - h);
                at = at ? at - 1u : HB_N - 1u;
                s->up[at] = s->up[at + HB_N] = x[n] - h;
                up[2 * n] = 2.0f * dot(&s->up[at]);
                up[2 * n + 1] = s->up[at + HB_N / 2 - 1u];
            }
            s->hp = h;
        }
        if (is_face)
            shape(&s->c1, &s->x1[0], &s->f1[0], up, 2u * m, g, c, 1);
        else {
            shape(&s->c1, &s->x1[0], &s->f1[0], up, 2u * m, g, c, 0);
            shape(&s->c2, &s->x1[1], &s->f1[1], up, 2u * m, 8.0f, c, 0);
        }
        /* down: the even samples through the taps, the odd ones through the center */
        at = s->at;
        for (n = 0; n < m; n++) {
            at = at ? at - 1u : HB_N - 1u;
            s->dn[at] = s->dn[at + HB_N] = up[2 * n];
            s->odd[at] = s->odd[at + HB_N] = up[2 * n + 1];
            x[n] = dot(&s->dn[at]) + 0.5f * s->odd[at + HB_N / 2];
        }
        s->at = at;
        if (is_face) {
            float dx = s->dc_x, dy = s->dc_y, t1 = s->t1, t2 = s->t2;
            for (n = 0; n < m; n++) {
                dy = x[n] - dx + 0.995f * dy;   /* (the asymmetry leaves an offset) */
                dx = x[n];
                t1 += bright * (dy - t1);
                t2 += bright * (t1 - t2);
                x[n] = 1.3f * t2 * vol;
            }
            s->dc_x = dx; s->dc_y = dy; s->t1 = t1; s->t2 = t2;
        } else {
            const float dark = 1.0f - tone;
            float l = s->lo, h = s->hi;
            for (n = 0; n < m; n++) {
                l += lo * (x[n] - l);
                h += hi * (x[n] - h);
                x[n] = 1.6f * (dark * l + tone * (x[n] - h)) * vol;
            }
            s->lo = l; s->hi = h;
        }
        x += m;
        frames -= m;
    }
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    const uint8_t want = k->c >= 0.5f ? 2 : 1;
    if (!s->kind) s->kind = want;
    /* another kind: it fades out in this block, and the new one, from silence, in in the next */
    const int is_face = s->kind == 2, leaving = s->kind != want;
    const float g = is_face ? mfx_expo(k->main, 2.0f, 200.0f) : mfx_expo(k->main, 4.0f, 400.0f), vol = leaving ? 0.0f : k->b * k->b;
    const float d = vol - s->gain, v = d == 0.0f ? vol : 1.0f;
    uint32_t i, n;
    for (i = 0; i < (r == l ? 1u : 2u); i++) {
        float *x = i ? r : l, a = s->gain;
        if (is_face) one(&s->s[i], x, frames, 1, g, k->a, v);
        else one(&s->s[i], x, frames, 0, g, k->a, v);
        if (d != 0.0f)                          /* the volume moves: a step a sample */
            for (n = 0; n < frames; n++) {
                a += d * (1.0f / (float)frames);
                x[n] *= a;
            }
        if (leaving) {
            struct side *z = &s->s[i];
            z->c1 = z->c2 = z->dc_x = z->dc_y = z->lo = z->hi = z->t1 = z->t2 = 0.0f;
            z->x1[0] = z->x1[1] = z->f1[0] = z->f1[1] = 0.0f;
        }
    }
    s->gain = vol;
    s->kind = want;
}

const struct mfx_effect mfx_fuzz = {"Fuzz", sizeof(struct state), process};
