/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 18. Fuzz, two kinds (knob c): a Big Muff (the NYC one, its circuit) and a Fuzz Face (its sound, not its circuit).
 *   main  fuzz (Big Muff: Sustain)                 b  volume
 *   a     tone: Big Muff, from its lows to its highs (the mid scoop in between); Fuzz Face, dark to bright
 *   c     the kind: up to noon a Big Muff, from noon a Fuzz Face        mix: the clean signal in, for a bass's lows
 * Big Muff (muff below): its four transistors one by one, with the parts' values, checked against the circuit in
 * SPICE (tests/muff_spice.py). Fuzz Face: one stage that clips each side differently (the negative one earlier and
 * harder: the even harmonics of a single biased transistor), a DC blocker, then a gentle low-pass; its low end goes in
 * from 25 Hz, for a bass. The clipping runs at twice the rate (a 39-tap half-band up and down, fx_fuzz_hb.h), so the
 * harmonics above 22 kHz hardly fold back into the sound. */
#include "fx_multi.h"
#include "fx_dsp.h"
#include "fx_fuzz_hb.h"
#include "fx_fuzz_diode.h"

#define SUB 32u                                 /* samples a stage at a time: each stage's state fits the registers */
#define PAST (HB_N - 1u)

struct stage {                                  /* a clipping stage: the capacitor it comes in by, volts across its feedback */
    float in, across, held, vb, cap;            /* path, on the diodes' 1 uF, at its base, on the next stage's capacitor */
    float u, w;                                 /* the last sample's junction() */
};
struct side {
    float up[PAST + SUB], dn[PAST + SUB], odd[HB_N / 2 + SUB];     /* the half-bands' samples: the past ones, then this stretch's */
    float hp, c1, dc_x, dc_y, t1, t2;
    float x1, f1;                               /* the Fuzz Face's clipper: its last input and its antiderivative there */
    float boost, vb, cap, z1, z2, out, out2;    /* the Big Muff's: first transistor (feedback, base, the next capacitor), tone, output */
    struct stage q[2];
    float end;                                  /* (nothing: where wipe stops) */
};
struct state {
    struct side s[2];
    float gain;                                 /* the volume it is at: 0 for a moment while the kind changes */
    float tone, b0, b1, b2, a1, a2;             /* the Big Muff's tone control, and the knob it is worked out for */
    uint8_t kind;                               /* 1 Big Muff, 2 Fuzz Face, 0 not yet */
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "fuzz: more than the arena");

#define SR2 (2.0f * MFX_SR)

static inline float lp2(float hz) { const float w = 2.0f * MFX_PI * hz / SR2; return w / (1.0f + w); }   /* at 2x */

/* the half-band's taps over HB_N samples from each of p's n (oldest first; symmetric: half the products). One output at a
 * time: two at once share their reads, but the taps then do not fit the registers, and it measured slower */
static inline __attribute__((always_inline)) void taps(const float *p, float *y, uint32_t step, uint32_t n)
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

/* the Fuzz Face's clipper: 1.5 x - 0.5 x^3 inside +-1, flat outside, the negative side 2.5 times sooner, at 0.6; G is
 * its antiderivative */
static inline float clip(float x) { return x >= 1.0f ? 1.0f : x <= -1.0f ? -1.0f : x * (1.5f - 0.5f * x * x); }
static inline float F(float x)
{
    float a = x < 0.0f ? -x : x;
    return a >= 1.0f ? a - 0.375f : a * a * (0.75f - 0.125f * a * a);
}
static inline float G(float x) { return x >= 0.0f ? F(x) : 0.24f * F(2.5f * x); }
static inline float gclip(float x) { return x >= 0.0f ? clip(x) : 0.6f * clip(2.5f * x); }

/* antialiased (first-order antiderivative): the clipper's mean between the last input and this one, (G(x) - G(x1)) /
 * (x - x1): what a sharp edge does between two samples is spread instead of folding back as aliasing */
#define INLINE static inline __attribute__((always_inline))
INLINE float adaa(float *x1, float *f1, float x)
{
    float fx = G(x), d = x - *x1, y;
    y = d > 1e-4f || d < -1e-4f ? (fx - *f1) / d : gclip(0.5f * (x + *x1));
    *x1 = x;
    *f1 = fx;
    return y;
}

/* up: the even output is the taps' sum, the odd one the input from half the filter back (the center). y: 2 n samples. The
 * Big Muff's (is_muff) is six taps long, with the same delay: its first transistor has already taken the highs away (6 dB an
 * octave from 1.1 kHz), and its first clipper takes away what is left over 22 kHz */
INLINE void twice(struct side *s, const float *x, float *y, uint32_t n, int is_muff)
{
    uint32_t i;
    for (i = 0; i < n; i++) s->up[PAST + i] = x[i];
    if (is_muff)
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
INLINE void half(struct side *s, const float *y, float *x, uint32_t n)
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

static void face(struct side *s, float *x, uint32_t frames, float g, float tone, float vol)
{
    const float hp = mfx_lp_coef(25.0f), c = lp2(8000.0f), bright = mfx_lp_coef(mfx_expo(tone, 1500.0f, 12000.0f));
    while (frames) {
        const uint32_t m = frames < SUB ? frames : SUB;
        float up[2 * SUB];
        uint32_t n;
        {
            float h = s->hp;
            for (n = 0; n < m; n++) {
                h += hp * (x[n] - h);
                x[n] -= h;
            }
            s->hp = h;
        }
        twice(s, x, up, m, 0);
        {                                       /* at 2x: the clipper, a low-pass */
            float lp = s->c1, x1 = s->x1, f1 = s->f1;
            for (n = 0; n < 2u * m; n++) {
                lp += c * (adaa(&x1, &f1, up[n] * g) - lp);
                up[n] = lp;
            }
            s->c1 = lp; s->x1 = x1; s->f1 = f1;
        }
        half(s, up, x, m);
        {
            float dx = s->dc_x, dy = s->dc_y, t1 = s->t1, t2 = s->t2;
            for (n = 0; n < m; n++) {
                dy = x[n] - dx + 0.995f * dy;   /* (the asymmetry leaves an offset) */
                dx = x[n];
                t1 += bright * (dy - t1);
                t2 += bright * (t1 - t2);
                x[n] = 1.3f * t2 * vol;
            }
            s->dc_x = dx; s->dc_y = dy; s->t1 = t1; s->t2 = t2;
        }
        x += m;
        frames -= m;
    }
}

/* ---- the Big Muff: the NYC one's circuit and values (9 V, 2N5088, 1N4148; volts, amperes, ohms) ----
 * Each of its first three transistors works as an inverting amplifier: the signal comes in by a resistor, and what the
 * feedback path (470 k, 470 pF and, in the clippers, two diodes behind 1 uF) needs across it to carry that current, v
 * (base less collector), is the output. The gain is finite: the base moves too, vb, so the output is vb - v. The first
 * two run out of current on loud notes, on one side only. The capacitors between stages (100 nF) and behind the diodes
 * are in: they tilt the low notes' flat tops and move the clipping off center. */
#define VOLTS 1.5f                              /* full scale at the input jack, in volts: nobody has measured the pedal's */
#define OUT 7.0f                                /* the last transistor's gain, 3.8, and as loud as the block was before */
#define RF 470e3f                               /* the feedback resistor */

/* the voltage across the 470 pF and the diodes for a current u, and its antiderivative (fx_fuzz_diode.h). The table goes by
 * u + DIODE_LOW, so there is no smallest piece to look out for */
INLINE const float *piece(float u)              /* u >= 0, DIODE_LOW already added */
{
    const union { float f; uint32_t u; } v = {u};
    const int i = (int)(v.u >> 18) - DIODE_FIRST;
    return diode[i < DIODE_N ? i : DIODE_N - 1];
}
INLINE float junction(float u)
{
    union { float f; uint32_t u; } v = {u};
    const uint32_t sign = v.u & 0x80000000u;
    const float *d;
    v.u ^= sign;
    v.f += DIODE_LOW;
    d = piece(v.f);
    v.f = d[0] + d[1] * v.f;
    v.u ^= sign;
    return v.f;
}
static float area(float u)
{
    const float a = (u < 0.0f ? -u : u) + DIODE_LOW, *d = piece(a);
    return d[2] + (d[0] + 0.5f * d[1] * a) * a;
}

/* the first or the second transistor's base voltage for the current that comes to it, over DIODE_K (fx_fuzz_diode.h) */
INLINE float base_v(int stage, float u)
{
    int i = (int)(u * (BASE_N / (2.0f * BASE_MAX)) + 0.5f * BASE_N);
    i = i < 0 ? 0 : i;
    i = i < BASE_N ? i : BASE_N - 1;
    return base[stage][i][0] + base[stage][i][1] * u;
}

/* A clipping stage, n samples at 2x. Currents are over DIODE_K, in volts. Antialiased: the output has junction()'s mean
 * between the last sample and this one. From one sample to the next that is the middle of the two; where the note crosses
 * from one side to the other, its antiderivative's difference over u's. */
#define STRAIGHT 0.06f                          /* how far u goes at most for the middle to do: 1 mV off */
static __attribute__((noinline)) float across(float u0, float u1) { return (area(u1) - area(u0)) / (u1 - u0); }
#define MEAN(w) (du < STRAIGHT && du > -STRAIGHT ? 0.5f * ((w) + w1) : across(u1, u))
#define FROM_NEXT (1.0f / (100e-9f * SR2) * DIODE_K)   /* the 100 nF between stages, and the diodes' 1 uF */
#define FROM_DIODES (1.0f / (1e-6f * SR2) * DIODE_K)

/* the second: what comes to it is already clipped, so its transistor never leaves its straight part */
INLINE void clipper2(struct stage *s, float *y, uint32_t n)
{
    const float rs = 10e3f, rb = 62e3f, rl = 8.5e3f, gm = 1.0f / 210.0f;    /* source, base to ground, load, transconductance */
    const float g = 1.0f / rs + 1.0f / rb, p = 1.0f / (rs * (1.0f / rl + gm + g)), q = p * rs / rl;     /* base = p x + q v */
    const float a = (1.0f / rs - p * g) / DIODE_K, hold = 1.0f - (q * g + 1.0f / RF) / DIODE_K;
    const float cx = FROM_NEXT / (rs * DIODE_K) * (1.0f - p), cv = FROM_NEXT / (rs * DIODE_K) * q;
    float in = s->in, v = s->across, held = s->held, u1 = s->u, w1 = s->w;
    for (; n; n--) {
        const float x = *y - in, u = hold * v + a * x - held, du = u - u1;
        const float w = junction(u), out = held + MEAN(w);
        u1 = u; w1 = w;
        held += FROM_DIODES * (u - w);          /* (what the 470 pF does not take goes through the diodes) */
        v = w + held;
        in += cx * x - cv * v;
        *y++ = p * x + q * v - out;
    }
    s->in = in; s->across = v; s->held = held; s->u = u1; s->w = w1;
}

/* the first: the note can push it until its transistor carries no current (base_v). level: the sustain pot's */
INLINE void clipper1(struct stage *s, float *y, uint32_t n, float rs, float level)
{
    const float gs = 1.0f / (rs * DIODE_K), gb = 1.0f / (62e3f * DIODE_K), gl = 1.0f / (9.8e3f * DIODE_K);
    const float next = 1.0f / (11e3f * DIODE_K), more = gs + gb + gl - BASE_G2 / DIODE_K, hold = 1.0f - 1.0f / (RF * DIODE_K);
    const float part = gs * level, from = FROM_NEXT * gs;                  /* (in: over rs, a current too) */
    float in = s->in, v = s->across, held = s->held, vb = s->vb, cap = s->cap, u1 = s->u, w1 = s->w;
    for (; n; n--) {
        const float x = *y * part - in, il = next * (vb - v - cap);        /* (il: what the next stage takes) */
        float i, u, w, du, out;
        cap += FROM_NEXT * il;
        vb = base_v(1, x + gl * v - more * vb - il);
        i = x - gs * vb;
        in += from * i;
        u = hold * v + i - gb * vb - held;
        du = u - u1;
        w = junction(u);
        out = held + MEAN(w);
        u1 = u; w1 = w;
        held += FROM_DIODES * (u - w);
        v = w + held;
        *y++ = vb - out;
    }
    s->in = in; s->across = v; s->held = held; s->vb = vb; s->cap = cap; s->u = u1; s->w = w1;
}

/* the tone control: 39 k and 10 nF, 4 nF and 22 k, the 100 k pot between them, and the last transistor's 80 k on it */
static void tone_set(struct state *s, float tone)
{
    const float a = 1.0f / 39e3f, c8 = 10e-9f, c9 = 4e-9f, w = 2.0f * MFX_SR;
    const float ga = 1.0f / (100e3f * tone + 200.0f), gb = 1.0f / (100e3f * (1.0f - tone) + 200.0f), gl = 1.0f / 80e3f;
    const float pa = a + ga, pb = 1.0f / 22e3f + gb, sum = ga + gb + gl;
    const float n0 = ga * a * pb, n1 = w * (ga * a * c9 + gb * c9 * pa), n2 = w * w * gb * c9 * c8;
    const float d0 = sum * pa * pb - ga * ga * pb - gb * gb * pa;
    const float d1 = w * (sum * (pa * c9 + pb * c8) - ga * ga * c9 - gb * gb * c8), d2 = w * w * sum * c8 * c9;
    const float k = 1.0f / (d0 + d1 + d2);
    s->b0 = (n0 + n1 + n2) * k;
    s->b1 = 2.0f * (n0 - n2) * k;
    s->b2 = (n0 - n1 + n2) * k;
    s->a1 = 2.0f * (d0 - d2) * k;
    s->a2 = (d0 - d1 + d2) * k;
    s->tone = tone;
}

static void muff(const struct state *st, struct side *s, float *x, uint32_t frames, float sustain, float vol)
{
    const float rtop = 100e3f * (1.0f - sustain), rlow = 100e3f * sustain + 1e3f;   /* the sustain pot */
    const float r1 = 10e3f + rtop * rlow / (rtop + rlow), part = rlow / (rtop + rlow);
    const float gl = 1.0f / (9.1e3f * DIODE_K), gs = 1.0f / (39e3f * DIODE_K), load = part * part / ((r1 + 2e3f) * DIODE_K), into = DIODE_K / (100e-9f * MFX_SR * part * part);
    const float c1 = 478e-12f * MFX_SR, bc = 1.0f / (c1 + 1.0f / RF), hp = mfx_lp_coef(3.8f), hp4 = mfx_lp_coef(14.0f);
    const float b0 = st->b0, b1 = st->b1, b2 = st->b2, a1 = st->a1, a2 = st->a2;
    while (frames) {
        const uint32_t m = frames < SUB ? frames : SUB;
        float up[2 * SUB];
        uint32_t n;
        {                                       /* the first transistor: a gain of 7, and a low-pass at 1.1 kHz */
            float h = s->hp, v = s->boost, vb = s->vb, cap = s->cap;
            for (n = 0; n < m; n++) {
                float y = VOLTS * x[n];
                h += hp * (y - h);
                y -= h;
                {                               /* what the next stage takes, by its 100 nF */
                    const float il = load * (vb - v - cap);
                    cap += into * il;
                    vb = base_v(0, y * gs + v * gl - il);
                }
                v = bc * (c1 * v + (y - vb) * (1.0f / 39e3f) - vb * (1.0f / 44e3f));
                if (v > 6.8f) v = 6.8f;         /* (the collector is down to the emitter) */
                x[n] = vb - v;
            }
            s->hp = h; s->boost = v; s->vb = vb; s->cap = cap;
        }
        twice(s, x, up, m, 1);
        clipper1(&s->q[0], up, 2u * m, r1, part);
        clipper2(&s->q[1], up, 2u * m);
        half(s, up, x, m);
        {                                       /* the tone control and the last transistor */
            float z1 = s->z1, z2 = s->z2, h = s->out, j = s->out2;
            for (n = 0; n < m; n++) {
                const float i = x[n], y = b0 * i + z1;
                z1 = b1 * i - a1 * y + z2;
                z2 = b2 * i - a2 * y;
                h += hp4 * (y - h);
                j += hp4 * (y - h - j);
                x[n] = -OUT * (y - h - j) * vol;
            }
            s->z1 = z1; s->z2 = z2; s->out = h; s->out2 = j;
        }
        x += m;
        frames -= m;
    }
}

static void wipe(struct side *s)                /* all but the half-band's histories, which both kinds fill */
{
    float *w = &s->hp;
    while (w < &s->end) *w++ = 0.0f;
}

static int quiet(const float *x, uint32_t frames, float most)   /* (playing, it stops at the first samples) */
{
    uint32_t n;
    for (n = 0; n < frames; n++)
        if (x[n] > most || x[n] < -most) return 0;
    return 1;
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    const uint8_t want = k->c >= 0.5f ? 2 : 1;
    if (!s->kind) s->kind = want;
    /* another kind: it fades out in this block, and the new one, from silence, in in the next */
    const int is_face = s->kind == 2, leaving = s->kind != want;
    const float vol = leaving ? 0.0f : k->b * k->b;
    const float d = vol - s->gain, v = d == 0.0f ? vol : 1.0f;
    uint32_t i, n;
    if (!is_face && (s->tone != k->a || s->b0 == 0.0f)) tone_set(s, k->a);
    for (i = 0; i < (r == l ? 1u : 2u); i++) {
        float *x = i ? r : l, a = s->gain;
        if (is_face) face(&s->s[i], x, frames, mfx_expo(k->main, 2.0f, 200.0f), k->a, v);
        else {
            const int still = quiet(x, frames, 1e-6f);
            muff(s, &s->s[i], x, frames, k->main, v);
            if (still && quiet(x, frames, 1e-5f)) {     /* nothing in and nothing left: true silence, which NAM looks for */
                wipe(&s->s[i]);
                for (n = 0; n < frames; n++) x[n] = 0.0f;
            }
        }
        if (d != 0.0f)                          /* the volume moves: a step a sample */
            for (n = 0; n < frames; n++) {
                a += d * (1.0f / (float)frames);
                x[n] *= a;
            }
        if (leaving) wipe(&s->s[i]);
    }
    s->gain = vol;
    s->kind = want;
}

const struct mfx_effect mfx_fuzz = {"Fuzz", sizeof(struct state), process};
