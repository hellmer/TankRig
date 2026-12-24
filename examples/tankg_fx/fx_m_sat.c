/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 23. Saturation: five kinds, none of them a pedal's circuit as the overdrive, the fuzz and the Tube Screamer are.
 *   main  drive (-6..+30 dB)   a  tone (a tilt around 700 Hz, flat at noon)   b  level   c  mix (the clean signal in)
 *   p[5]  the kind:
 *     0 tape         its highs are lifted before the tape and lowered after it, so they saturate first; a bump in the lows
 *     1 triode       one side gives way before the other (even harmonics), the more the longer it is played hard: its bias moves
 *     2 pentode      both sides alike (odd harmonics), firmer, and its supply sags: the attack is let through, then it gives in
 *     3 transformer  it is the flux that saturates, the signal's integral: the lows first, the highs hardly
 *     4 transistor   clean almost to the end, and then it stops at once
 *   p[6], p[7]  the range that saturates: from (0 off, 30 Hz to 5 kHz) and to (200 Hz to 16 kHz, 1023 off)
 * Each is a curve (fx_sat_curve.h) between a filter and its inverse: quiet, they all let the note through as it was, but for
 * the kind's own bandwidth. They are models of what each does, not of any one machine; the tape has no hysteresis.
 * The curve runs at twice the rate (fx_twice.h) and what goes out is its mean between two samples (its antiderivative's
 * difference over the input's), so what it adds hardly folds back. The clean signal of the mix waits for it. More drive is not much
 * louder: the level makes up for it.
 * The range: a high-pass and a low-pass, 12 dB an octave each, choose what goes into the curve, and what is left of the input
 * without it goes around, clean, as late as the rest: so nothing is lost, and the tone and the level move the range alone. Off, they
 * cost nothing. */
#include "fx_multi.h"
#include "fx_dsp.h"
#include "fx_biquad.h"
#include "fx_twice.h"
#include "fx_sat_curve.h"

#define KINDS 5u
#define P_KIND 5u                               /* its parameter, raw */
#define P_FROM 6u                               /* and the range's */
#define P_TO 7u
#define W(hz) (2.0f * MFX_PI * (hz) / MFX_SR)
#define AIR 0.1f                                /* a pole that gives back the highs the mean takes (1.3 dB at 15 kHz) */

struct side {
    struct twice hb;
    float h1, pre, x1, z1, z2, low, air, lo, bp;  /* the input's capacitor; the filter, the curve and the filters after it */
    float env;                                  /* how hard it is played, 0..1 */
    float around[TWICE_LATE];                   /* what goes around the curve, waiting for it (from here on, a change of kind leaves it) */
    float f[2][2];                              /* the range's two filters */
    uint32_t held;                              /* samples of it still to come out, once nothing goes around */
};
struct state {
    struct side s[2];
    float tone, high, diff, to_high, to_diff;   /* the tone knob; what its filter is at, and where it goes in this stretch */
    float drive, level, mix, fade;              /* the other knobs, where they are; fade: 0 at a change of kind */
    float rest, d_rest;                         /* the gain of what is out of the range, and how much it moves a sample */
    struct cut { float at, on, d_on, g, b, a; } cut[2];     /* the range's ends: the knob, how far in (0..1), the filter */
    float even[SUB], late[TWICE_LATE + SUB];    /* (a stretch's work) */
    uint8_t awake, kind;
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "saturation: more than the arena");

static const struct kind {
    float fz, fp, high;                         /* the filter ahead, high (s + fz) / (s + fp), and after the curve its inverse */
    float loss, low, q;                         /* the bandwidth: a pole up there, a high-pass down here and 1 / Q */
    float in, out, up;                          /* gains: into the curve, to be as loud as the others, and as it is driven */
    float bias, move, sag;                      /* the curve's center, and what playing hard does to it and to the output */
} kind[KINDS] = {
    {W(2200.0f), W(6500.0f), 6500.0f / 2200.0f, W(20000.0f), W(34.0f), 0.8f, 1.0f, 0.84f, 0.07f, 0.0f, 0.0f, 0.0f},
    {W(60.0f), W(180.0f), 1.0f, W(17000.0f), W(18.0f), 1.6f, 1.0f, 1.0f, 0.08f, 0.25f, 0.6f, 0.0f},
    {W(1000.0f), W(1600.0f), 1.6f, W(16000.0f), W(18.0f), 1.6f, 1.0f, 0.95f, 0.11f, 0.0f, 0.0f, 0.35f},
    {W(400.0f), W(50.0f), 1.0f, W(22000.0f), W(20.0f), 1.2f, 0.5f, 0.7f, 0.3f, 0.05f, 0.0f, 0.0f},
    {W(1000.0f), W(1000.0f), 1.0f, W(30000.0f), W(12.0f), 1.6f, 1.0f, 0.9f, 0.08f, 0.1f, 0.0f, 0.0f},
};

/* the curve at u, and its antiderivative (0 at 0) */
INLINE float curve(const void *table, float u, float *area)
{
    union { float f; uint32_t u; } v = {u};
    const uint32_t sign = v.u & 0x80000000u;
    uint32_t i;
    float t;
    v.u ^= sign;
    t = v.f += 1.0f;
    i = v.u >> 18;
    if (i > SAT_FIRST + SAT_N - 1u) i = SAT_FIRST + SAT_N - 1u;
    {
        const float *d = (const float *)((uintptr_t)table + 12u * i);
        const float b = d[1] * t, a = d[0] + b;
        *area = d[2] + a * t;
        v.f = a + b;
        v.u ^= sign;                            /* (over 0 but for the rounding at rest) */
        return v.f;
    }
}

/* the tilt: 6 dB up on one side and down on the other, high y + diff low-pass(y); what the highs get, and the lows over it */
INLINE void tilt(float tone, float *high, float *diff)
{
    const float g = mfx_exp2(2.0f * tone - 1.0f);
    *high = (1.0f + AIR) * g;
    *diff = (1.0f + AIR) * (1.0f / g - g);
}

/* n samples, two each at 2x: even (half as large) and the half-band's in, its next one's out. b and c, the curve's center
 * and what it gives there, move db and dc a pair */
ALONE void shape(const void *table, struct side *s, const float *even, uint32_t n, float b, float db, float c, float dc)
{
    const float *odd = s->hb.up + HALF;
    float *ye = s->hb.dn + PAST, *yo = s->hb.odd + HALF;
    float x1 = s->x1 + b, f1, w = curve(table, x1, &f1);
#define ONE(in, out, u, u1, w, v, f, f1) \
        const float u = (in) + b, du##u = u - u1; \
        const union { float f; uint32_t u; } size##u = {du##u}; \
        float f, v = curve(table, u, &f); \
        out = ((size##u.u & 0x7FFFFFFFu) > 0x3D800000u ? (f - f1) / du##u : 0.5f * (v + w)) - c;   /* (within 1/16, a straight line) */
    for (; n; n--) {
        APART;
        ONE(2.0f * *even++, *ye++, ua, x1, w, va, fa, f1)
        ONE(*odd++, *yo++, ub, ua, va, vb, fb, fa)
        x1 = ub; w = vb; f1 = fb;
        b += db; c += dc;
    }
#undef ONE
    s->x1 = odd[-1];
}

/* x through an end of the range, a high-pass or a low-pass (a state-variable filter: its coefficients can move); fading: only as far
 * in as it is */
INLINE void end_run(const struct cut *c, float *z, float *x, uint32_t m, int low, int fading)
{
    const float g = c->g, a = c->a, b = c->b, d_on = c->d_on * (1.0f / (float)m);
    float z1 = z[0], z2 = z[1], on = c->on;
    for (; m; m--) {
        const float v = *x, h = (v - b * z1 - z2) * a, w = g * h, y = w + z1, u = g * y, l = u + z2;
        z1 = y + w;
        z2 = l + u;
        if (fading) {
            on += d_on;
            *x++ = v + on * ((low ? l : h) - v);
        } else
            *x++ = low ? l : h;
    }
    z[0] = z1; z[1] = z2;
}
ALONE void range(const struct cut *c, float (*z)[2], float *x, uint32_t m)
{
    if (c[0].on == 1.0f && c[0].d_on == 0.0f) end_run(c, z[0], x, m, 0, 0);
    else if (c[0].on != 0.0f || c[0].d_on != 0.0f) end_run(c, z[0], x, m, 0, 1);
    else z[0][0] = z[0][1] = 0.0f;
    c++; z++;
    if (c->on == 1.0f && c->d_on == 0.0f) end_run(c, z[0], x, m, 1, 0);
    else if (c->on != 0.0f || c->d_on != 0.0f) end_run(c, z[0], x, m, 1, 1);
    else z[0][0] = z[0][1] = 0.0f;
}

/* an end of the range towards its knob, a stretch: in or out by most at most (12 ms in all), its frequency a part of the way */
static void cut_step(struct cut *c, uint32_t which, float to, int off, float part, float most)
{
    const float goal = off ? 0.0f : 1.0f;
    float d = goal - c->on, sn, cs, g;
    c->d_on = d > most ? most : d < -most ? -most : d;
    if (off) return;                            /* (on its way out it stays where it was) */
    if (c->on == 0.0f) part = 1.0f;
    if (c->at == to && c->on != 0.0f) return;
    d = part * (to - c->at);
    c->at = part == 1.0f || (d < 0.0005f && d > -0.0005f) ? to : c->at + d;
    bq_sincos(0.5f * W(which ? mfx_expo(c->at, 200.0f, 16000.0f) : mfx_expo(c->at, 30.0f, 5000.0f)), &sn, &cs);
    g = sn / cs;
    c->g = g;
    c->b = g + 1.41421356f;
    c->a = 1.0f / (1.0f + g * (g + 1.41421356f));
}

/* SUB samples or fewer; gain, wet and clean: how much, and how much they move a sample */
static void saturate(struct state *st, struct side *s, float *x, uint32_t m, float gain, float d_gain, float wet, float d_wet, float clean, float d_clean)
{
    const struct kind *const k = &kind[st->kind];
    const void *const table = (const void *)((uintptr_t)sat_curve[st->kind] - 12u * SAT_FIRST);
    const int ranged = st->cut[0].on + st->cut[1].on != 0.0f || st->cut[0].d_on + st->cut[1].d_on != 0.0f;
    const float e0 = s->env;
    int around = 1;
    uint32_t n;
    if (clean != 0.0f || d_clean != 0.0f || ranged)
        s->held = TWICE_LATE;
    else if (s->held)
        s->held = s->held > m ? s->held - m : 0u;
    else
        around = 0;
    if (around) {                               /* what goes around: the clean, and x less the range */
        float *in = st->late + TWICE_LATE;
        const float *b = x;
        for (n = 0; n < TWICE_LATE; n++) st->late[n] = s->around[n];
        for (n = 0; n < m; n++) in[n] = x[n];
        if (ranged) range(st->cut, s->f, x, m);
        if (ranged && clean == 0.0f && d_clean == 0.0f && st->rest == 1.0f && st->d_rest == 0.0f)
            for (n = m; n; n--, in++) *in -= *b++;
        else {
            float rest = ranged ? st->rest : 0.0f;
            const float d_rest = ranged ? st->d_rest : 0.0f;
            for (n = m; n; n--, in++) {
                const float v = *in;
                clean += d_clean; rest += d_rest;
                *in = clean * v + rest * (v - *b++);
            }
        }
        for (n = 0; n < TWICE_LATE; n++) s->around[n] = st->late[m + n];
    }
    {
        const float q = k->high / (2.0f + k->fp), b0 = (2.0f + k->fz) * q, b1 = (k->fz - 2.0f) * q;
        const float a1 = (k->fp - 2.0f) / (2.0f + k->fp), c1 = W(6.0f);
        float h1 = s->h1, z = s->pre, *in = s->hb.up + PAST;
        for (n = 0; n < m; n++) {
            float y = x[n], v;
            h1 += c1 * (y - h1);
            y = (y - h1) * gain;
            gain += d_gain;
            v = b0 * y + z;
            z = b1 * y - a1 * v;
            *in++ = v;
        }
        s->h1 = h1; s->pre = z;
    }
    if (k->move != 0.0f || k->sag != 0.0f) {    /* how hard: up in 7 ms, back in 120 */
        const float *in = s->hb.up + PAST;
        float a = 0.0f;
        for (n = 0; n < m; n++) {
            const float v = *in++;
            a += v < 0.0f ? -v : v;
        }
        a /= a + (float)m;
        s->env += (a > s->env ? 0.1f : 0.006f) * (a - s->env);
    }
    twice(&s->hb, st->even, m);
    {
        const float inv = 1.0f / (float)m, b = k->bias + k->move * e0, b2 = k->bias + k->move * s->env;
        float none;
        const float c = curve(table, b, &none), c2 = b2 == b ? c : curve(table, b2, &none);
        shape(table, s, st->even, m, b, (b2 - b) * inv, c, (c2 - c) * inv);
        half(&s->hb, x, m);
        {                                       /* the output with the sag in it */
            const float to = (wet + d_wet * (float)m) * (1.0f - k->sag * s->env);
            wet *= 1.0f - k->sag * e0;
            d_wet = (to - wet) * inv;
        }
    }
    {
        /* the inverse of the filter ahead with the loss's pole; the tone; the high-pass */
        const float loss = k->loss / (1.0f + k->loss), r = 1.0f - loss, q = loss / (k->high * (2.0f + k->fz));
        const float A0 = (2.0f + k->fp) * q, A1 = (k->fp - 2.0f) * q, p = (k->fz - 2.0f) / (2.0f + k->fz);
        const float P1 = p - r, P2 = -p * r;
        const float cl = mfx_lp_coef(700.0f), dh = (st->to_high - st->high) * (1.0f / (float)m), dd = (st->to_diff - st->diff) * (1.0f / (float)m), w = k->low, iq = k->q;
        const float *odd = s->hb.odd;
        float z1 = s->z1, z2 = s->z2, low = s->low, air = s->air, lo = s->lo, bp = s->bp, gh = st->high, gd = st->diff;
        for (n = 0; n < m; n++) {
            const float i = x[n] + 0.5f * *odd++, y = A0 * i + z1;
            float h;
            z1 = A1 * i - P1 * y + z2;
            z2 = -P2 * y;
            low += cl * (y - low);
            gh += dh; gd += dd;
            air = gh * y + gd * low - AIR * air;
            h = air - lo - iq * bp;
            bp += w * h;
            lo += w * bp;
            wet += d_wet;
            x[n] = h * wet;
        }
        s->z1 = z1; s->z2 = z2; s->low = low; s->air = air; s->lo = lo; s->bp = bp;
    }
    twice_keep(&s->hb, m);
    if (around) {
        const float *in = st->late;
        for (n = m; n; n--) *x++ += *in++;
    }
}

static void clear(void *p, uint32_t bytes)
{
    uint32_t n, *w = p;
    for (n = 0; n < bytes / 4u; n++) w[n] = 0;
}

/* the gains the knobs ask for. The level: 0 dB at 62 %; the mix: the clean full up to noon, the effect full from noon, and what is
 * out of the range with it, but for its level */
INLINE void gains(const struct state *s, float *gain, float *wet, float *clean, float *rest)
{
    const struct kind *k = &kind[s->kind];
    const float g = mfx_exp2(6.0f * s->drive - 1.0f) * k->in;
    *gain = g;
    *wet = 2.56f * s->level * s->level * mfx_clamp(2.0f * s->mix, 0.0f, 1.0f) * s->fade * k->out * (1.0f + k->up * g) / g;
    *clean = mfx_clamp(2.0f - 2.0f * s->mix, 0.0f, 1.0f);
    *rest = mfx_clamp(2.0f * s->mix, 0.0f, 1.0f);
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    const uint32_t sides = r == l ? 1u : 2u, want = k->p && k->p[P_KIND] < KINDS ? k->p[P_KIND] : 0u;
    float gain, wet, clean, fade = 1.0f;
    uint32_t i, n, at, m;
    const uint32_t end[2] = {k->p ? k->p[P_FROM] : 0u, k->p ? k->p[P_TO] : 1023u};
    const float to[2] = {(float)end[0] * (1.0f / 1023.0f), (float)end[1] * (1.0f / 1023.0f)};
    const int started = s->awake;
    int still[2];
    if (!s->awake) {
        s->kind = (uint8_t)want;
        s->drive = k->main; s->level = k->b; s->mix = k->c; s->fade = held(1.0f);
        s->tone = k->a;
        tilt(k->a, &s->high, &s->diff);
        s->to_high = s->high; s->to_diff = s->diff;
        for (i = 0; i < sides; i++) s->s[i].h1 = (i ? r : l)[0];       /* (its capacitor as if it had been there: no step) */
        s->awake = 1;
    } else if (want != s->kind) {               /* another kind: down in 12 ms, a block from rest unheard, and up again */
        if (s->fade == 0.0f) {
            for (i = 0; i < 2u; i++) clear(&s->s[i], (uint32_t)__builtin_offsetof(struct side, around));
            s->kind = (uint8_t)want;
            fade = 0.0f;
        } else
            fade = s->fade - 0.25f;
    } else if (s->fade < 1.0f)
        fade = s->fade + 0.25f;
    gains(s, &gain, &wet, &clean, &s->rest);
    s->d_rest = 0.0f;
    for (i = 0; i < sides; i++) still[i] = quiet(i ? r : l, frames, 1e-6f);
    {
        const int moves = s->drive != k->main || s->level != k->b || s->mix != k->c || s->fade != fade;
        for (at = 0; at < frames; at += m) {    /* the knobs, in a step every SUB samples, and the gains gliding between them */
            float part, d_gain = 0.0f, d_wet = 0.0f, d_clean = 0.0f;
            m = frames - at < SUB ? frames - at : SUB;
            part = at + m == frames ? 1.0f : (float)m / (float)(frames - at);
            if (s->tone != k->a) {
                s->tone = part == 1.0f ? k->a : s->tone + part * (k->a - s->tone);
                tilt(s->tone, &s->to_high, &s->to_diff);
            }
            if (moves) {
                float g, w, c, e;
                if (part == 1.0f) {
                    s->drive = k->main; s->level = k->b; s->mix = k->c; s->fade = fade;
                } else {
                    s->drive += part * (k->main - s->drive); s->level += part * (k->b - s->level);
                    s->mix += part * (k->c - s->mix); s->fade += part * (fade - s->fade);
                }
                gains(s, &g, &w, &c, &e);
                d_gain = (g - gain) / (float)m; d_wet = (w - wet) / (float)m; d_clean = (c - clean) / (float)m;
                s->d_rest = (e - s->rest) / (float)m;
            }
            for (i = 0; i < 2u; i++)
                cut_step(&s->cut[i], i, to[i], end[i] == (i ? 1023u : 0u), started ? 0.2f : 1.0f, started ? (float)m * (1.0f / 512.0f) : 1.0f);
            for (i = 0; i < sides; i++)
                saturate(s, &s->s[i], (i ? r : l) + at, m, gain, d_gain, wet, d_wet, clean, d_clean);
            s->high = s->to_high; s->diff = s->to_diff;
            for (i = 0; i < 2u; i++) s->cut[i].on += s->cut[i].d_on;
            if (moves) gains(s, &gain, &wet, &clean, &s->rest);
        }
    }
    for (i = 0; i < sides; i++) {
        float *x = i ? r : l;
        if (still[i] && quiet(x, frames, 1e-5f)) {     /* nothing in and nothing left: true silence, which NAM looks for */
            clear(&s->s[i], sizeof(struct side));
            for (n = 0; n < frames; n++) x[n] = 0.0f;
        }
    }
}

const struct mfx_effect mfx_sat = {"Saturation", sizeof(struct state), process};
