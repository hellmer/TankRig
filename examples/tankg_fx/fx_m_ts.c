/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 22. Tube Screamer: the circuit of a TS808 (the TS9 differs in two resistors at its output, which into a high
 * impedance change nothing), with the parts' values, checked against it in SPICE (tests/ts_spice.py).
 *   main  drive       a  tone       b  level       c  mix, as the other blocks' (the clean signal in, for a bass's lows)
 *
 * Its amplifier plays the note itself plus what its feedback (51 k and the drive pot, 51 pF, two diodes) needs across
 * it to carry the note's current through 4.7 k and 47 nF: so below 720 Hz it amplifies and clips less and less, and what
 * clips is always over the clean note. Then a low-pass at 720 Hz and the tone control around the second amplifier.
 * The clipping runs at twice the rate (fx_twice.h). The clean signal of the mix waits for it, so the two add up with no
 * holes in between. */
#include "fx_multi.h"
#include "fx_dsp.h"
#include "fx_twice.h"
#include "fx_ts_diode.h"

#define VOLTS 1.5f                              /* full scale at the input jack, in volts: as in fx_m_fuzz.c, a guess */
#define LOSS 0.95f                              /* the two transistors, and the 1 k into the level pot */
#define SR2 (2.0f * MFX_SR)
#define NVT (1.752f * 0.025865f)                /* the diodes (1N4148): n Vt, and Is */
#define IS 2.52e-9f

struct side {
    struct twice hb;
    float dry[TWICE_LATE];                      /* the last of the input, for the mix */
    float h1, h2;                               /* the capacitors ahead of the clipper, */
    float leg, z, x1, u, area;                  /* its 47 nF, its feedback, and the last sample */
    float z1, z2, out;                          /* the tone control, and the capacitors after it */
};
struct state {
    struct side s[2];
    float drive, p, k, t, g0, f0;                 /* the drive knob, and what it gives */
    float tone, b0, b1, a1, a2;             /* the tone knob, likewise */
    float wet, clean;                           /* the gains they are at */
    float even[2][SUB];                         /* (a stretch's work: here, not on the stack, whose first 128 bytes are the fast ones) */
    uint8_t awake;
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "tube screamer: more than the arena");

/* ln x for x > 0, within 0.0001 */
static float ln(float x)
{
    union { float f; uint32_t u; } v = {x};
    const float e = (float)((int)(v.u >> 23) - 127);
    float m;
    v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;
    m = v.f - 1.0f;
    return 0.69314718f * (e + m * (1.44191701f + m * (-0.70909620f + m * (0.41560542f + m * (-0.19357504f + m * 0.04514881f)))));
}

/* the diodes' curve at t (fx_ts_diode.h), and its antiderivative */
INLINE float curve(float t, float *area)
{
    union { float f; uint32_t u; } v = {t};
    uint32_t i = v.u >> 18;                     /* (t >= 1, where the table begins: TS_OFFSET sees to it) */
    if (i > TS_FIRST + TS_N - 1u) i = TS_FIRST + TS_N - 1u;
    {
        const float *d = (const float *)((uintptr_t)ts_diode - sizeof ts_diode[0] * TS_FIRST + sizeof ts_diode[0] * i);
        const float a = d[0], b = d[1] * t;
        *area = d[2] + (a + 0.5f * b) * t;
        return a + b;
    }
}

/* the voltage across the feedback for u, in n Vt, and its antiderivative (0 at 0: a cleared state is at rest) */
INLINE float feedback(float u, float t, float g0, float f0, float *area)
{
    union { float f; uint32_t u; } v = {u};
    const uint32_t sign = v.u & 0x80000000u;
    float g;
    v.u ^= sign;
    g = curve(v.f + t, area) - g0;
    *area -= g0 * v.f + f0;
    v.f = g;
    v.u |= sign;                                /* (g >= 0 but for the rounding at rest) */
    return v.f;
}

static void drive_set(struct state *s, float drive)
{
    const float r = 51e3f + 500e3f * drive * (0.07f + 0.93f * drive * drive);  /* (the pot is logarithmic: 15 % at noon) */
    const float p = mfx_exp2(-1.44269504f / (r * 59e-12f * SR2)), k = r * (1.0f - p) * (1.0f / NVT);
    s->p = p;                                   /* what the 51 pF (and the 4 of each diode) keep from a sample to the next */
    s->k = k * (1.0f / 4.7e3f);
    s->t = ln(IS * k) + TS_OFFSET;
    s->g0 = curve(s->t, &s->f0);
    s->drive = drive;
}

/* the 1 k and 0.22 uF, and the second amplifier with the 20 k pot between its inputs, 220 ohm and 0.22 uF at its wiper:
 * s = SR (1 - 1/z), whose highs, a little bright, make up for the clipper's means */
static void tone_set(struct state *s, float tone)
{
    const float pot = tone * tone * (3.0f - 2.0f * tone);       /* (its G taper: an S) */
    const float ga = 1.0f / (20e3f * pot + 10.0f), gb = 1.0f / (20e3f * (1.0f - pot) + 10.0f), g = ga + gb;
    const float c = 0.22e-6f, r = 1e3f, g1 = 1.0f / r, gin = g1 + 1.0f / 10e3f, e = c * (1.0f + 220.0f * g);
    const float w = MFX_SR;
    const float n0 = g1 * g, n1 = w * g1 * (e + r * gb * c);
    const float d0 = gin * g, d1 = w * (gin * e + c * g + ga * c), d2 = w * w * c * e;
    const float q = 1.0f / (d0 + d1 + d2), h = 0.5f * q;
    s->b0 = (n0 + n1) * h;
    s->b1 = -n1 * h;
    s->a1 = -(d1 + 2.0f * d2) * q;
    s->a2 = d2 * q;
    s->tone = tone;
}

/* n samples, two each at 2x, in volts: even (half as large) and the half-band's in, its next one's out. The feedback's voltage goes out as
 * its mean between two samples, its antiderivative's difference over u's, so its edges hardly fold back as aliasing; the
 * note under it as its mean too. (Both twice as large: tone_set halves them) */
ALONE void clipper(const struct state *st, struct side *s, const float *even, uint32_t n)
{
    const float wl = 0.5f / (4.7e3f * 47e-9f * SR2), gl = wl / (1.0f + wl);
    const float g2 = held(2.0f * gl), to = held(2.0f * NVT), p = st->p, k = st->k * (1.0f - gl), t = st->t, g0 = st->g0, f0 = st->f0;
    const float *odd = s->hb.up + HALF;
    float *ye = s->hb.dn + PAST, *yo = s->hb.odd + HALF;
    float leg = s->leg, z = s->z, x1 = s->x1, u1 = s->u, f1 = s->area;
#define ONE(in, out, x, x1, z, w, u, u1, f, f1) \
        const float x = in, d##x = x - leg, u = p * z + k * d##x, du##x = u - u1; \
        const union { float f; uint32_t u; } size##x = {du##x}; \
        float f, w = feedback(u, t, g0, f0, &f), m##x; \
        leg += g2 * d##x; \
        m##x = (size##x.u & 0x7FFFFFFFu) > 0x3E800000u ? (f - f1) / du##x : 0.5f * (w + z);   /* (within 0.25, a straight line) */ \
        out = x + x1 + to * m##x;
    for (; n; n--) {
        APART;
        ONE(2.0f * *even++, *ye++, xa, x1, z, wa, ua, u1, fa, f1)
        ONE(*odd++, *yo++, xb, xa, wa, wb, ub, ua, fb, fa)
        x1 = xb; z = wb; u1 = ub; f1 = fb;
    }
#undef ONE
    s->leg = leg; s->z = z; s->x1 = x1; s->u = u1; s->area = f1;
}

/* SUB samples or fewer; wet and clean: the gains, and how much they move a sample */
static void screamer(struct state *st, struct side *s, float *x, uint32_t m, float wet, float d_wet, float clean, float d_clean)
{
    const float c1 = mfx_lp_coef(18.2f), c2 = mfx_lp_coef(15.9f), c3 = mfx_lp_coef(8.0f);
    const int mix = clean != 0.0f || d_clean != 0.0f;
    float *const dry = st->even[1];
    uint32_t n;
    if (mix)
        for (n = 0; n < m; n++) dry[n] = n < TWICE_LATE ? s->dry[n] : x[n - TWICE_LATE];
    for (n = 0; n < TWICE_LATE; n++) s->dry[n] = n + m < TWICE_LATE ? s->dry[n + m] : x[n + m - TWICE_LATE];
    {
        float h1 = s->h1, h2 = s->h2, *in = s->hb.up + PAST;
        for (n = 0; n < m; n++) {
            float y = VOLTS * x[n];
            h1 += c1 * (y - h1);
            y -= h1;
            h2 += c2 * (y - h2);
            *in++ = y - h2;
        }
        s->h1 = h1; s->h2 = h2;
    }
    twice(&s->hb, st->even[0], m);
    clipper(st, s, st->even[0], m);
    half(&s->hb, x, m);
    {
        const float b0 = st->b0, b1 = st->b1, a1 = st->a1, a2 = st->a2, *odd = s->hb.odd;
        float z1 = s->z1, z2 = s->z2, h = s->out;
        for (n = 0; n < m; n++) {
            const float i = x[n] + 0.5f * *odd++, y = b0 * i + z1;
            z1 = b1 * i - a1 * y + z2;
            z2 = -a2 * y;
            h += c3 * (y - h);
            wet += d_wet;
            x[n] = (y - h) * wet;
        }
        s->z1 = z1; s->z2 = z2; s->out = h;
    }
    twice_keep(&s->hb, m);
    if (mix)
        for (n = 0; n < m; n++) {
            clean += d_clean;
            x[n] += clean * dry[n];
        }
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    /* the level pot is logarithmic; the mix: the clean full up to noon, the effect full from noon */
    const float wet = k->b * k->b * mfx_clamp(2.0f * k->c, 0.0f, 1.0f) * (LOSS / VOLTS), clean = mfx_clamp(2.0f - 2.0f * k->c, 0.0f, 1.0f);
    const uint32_t sides = r == l ? 1u : 2u;
    float d_wet, d_clean, drive, tone;
    uint32_t i, n, at, m;
    int still[2];
    if (!s->awake) {
        s->wet = wet; s->clean = clean;
        drive_set(s, k->main); tone_set(s, k->a);
        s->awake = 1;
    }
    d_wet = (wet - s->wet) / (float)frames; d_clean = (clean - s->clean) / (float)frames;
    drive = s->drive; tone = s->tone;
    for (i = 0; i < sides; i++) still[i] = quiet(i ? r : l, frames, 1e-6f);
    for (at = 0; at < frames; at += m) {        /* a knob that moves, in a step every SUB samples */
        const float on = at + SUB < frames ? (float)(at + SUB) / (float)frames : 1.0f;
        m = frames - at < SUB ? frames - at : SUB;
        if (tone != k->a) tone_set(s, on == 1.0f ? k->a : tone + on * (k->a - tone));
        if (drive != k->main) {
            drive_set(s, on == 1.0f ? k->main : drive + on * (k->main - drive));
            for (i = 0; i < 2u; i++)            /* (the curve moved) */
                feedback(s->s[i].u, s->t, s->g0, s->f0, &s->s[i].area);
        }
        for (i = 0; i < sides; i++)
            screamer(s, &s->s[i], (i ? r : l) + at, m, s->wet + d_wet * (float)at, d_wet, s->clean + d_clean * (float)at, d_clean);
    }
    for (i = 0; i < sides; i++) {
        float *x = i ? r : l;
        if (still[i] && quiet(x, frames, 1e-5f)) {     /* nothing in and nothing left: true silence, which NAM looks for */
            uint32_t *w = (uint32_t *)(void *)&s->s[i];
            for (n = 0; n < sizeof(struct side) / 4u; n++) w[n] = 0;
            for (n = 0; n < frames; n++) x[n] = 0.0f;
        }
    }
    s->wet = wet;
    s->clean = clean;
}

const struct mfx_effect mfx_ts = {"Tube Screamer", sizeof(struct state), process};
