/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 44.1 <-> 48 kHz (see fx_resample.h). The ratio is exactly 160/147. Up: each 48 kHz sample is an interpolation of
 * the 44.1 kHz input around it; down: each 44.1 kHz output of the 48 kHz stream, kept a block and a 12-sample margin
 * behind what the block made so the 20-tap window always has its samples. The kernels are built on the first call (in the
 * audio interrupt, where float is allowed): Blackman-windowed sinc, each phase normalized to unity gain at DC. Phase PH - p
 * is phase p reversed (tap T - 1 - t sits at minus the time of tap t), so only phases 0..PH/2 are stored. */
#include "fx_resample.h"
#include "fx_dsp.h"

#define PH 64u
#define TU 16u                                  /* up taps, input-rate units */
#define TD 20u                                  /* down taps, 48 kHz units */
#define RU 256u                                 /* input ring (44.1 kHz) */
#define RD 512u                                 /* 48 kHz ring */
#define LAG 12.0f                               /* the down side's margin behind the newest 48 kHz sample */
#define STEP_UP (147.0f / 160.0f)               /* input samples per 48 kHz sample */
#define STEP_DN (160.0f / 147.0f)

#define HALF (PH / 2u + 1u)
/* in the chain's shared memory, with NAM's (rs_attach) */
static float (*ku)[TU], (*kd)[TD], *ru, *rd;
static uint32_t wu, wd;                          /* write counters (mod ring) */
static float pu, pd;                             /* read positions: whole part as a count, fraction */
static uint32_t pu_i, pd_i;
static uint8_t built, primed;
const uint32_t rs_bytes = (HALF * TU + HALF * TD + RU + RD) * sizeof(float);

void rs_attach(float *mem)
{
    ku = (float (*)[TU])mem;
    kd = (float (*)[TD])(mem + HALF * TU);
    ru = mem + HALF * (TU + TD);
    rd = ru + RU;
    built = 0;
    primed = 0;
}

static float sinpi(float x) { return mfx_sin_turns(0.5f * x); }
static float cospi(float x) { return mfx_sin_turns(0.5f * x + 0.25f); }

static void build(float (*k)[TU], uint32_t taps, float cut, uint32_t stride)
{
    uint32_t p, t;
    for (p = 0; p < HALF; p++) {
        float frac = (float)p / (float)PH, sum = 0.0f, *row = (float *)k + p * stride;
        for (t = 0; t < taps; t++) {
            float x = (float)t - (float)(taps / 2u - 1u) - frac;      /* time from the read point, in samples */
            float u = x / (0.5f * (float)taps), w, s;
            if (u <= -1.0f || u >= 1.0f) { row[t] = 0.0f; continue; }
            w = 0.42f + 0.5f * cospi(u) + 0.08f * cospi(2.0f * u);
            s = x == 0.0f ? cut : sinpi(cut * x) / (MFX_PI * x);
            row[t] = s * w;
            sum += row[t];
        }
        for (t = 0; t < taps; t++)
            row[t] /= sum;
    }
}

void rs_reset(void) { primed = 0; }

/* phase ph's taps in time order: a stored row, or a stored row backwards */
static inline const float *phase(const float *k, uint32_t taps, uint32_t ph, int32_t *step)
{
    if (ph < HALF) { *step = 1; return k + ph * taps; }
    *step = -1;
    return k + (PH - ph) * taps + taps - 1u;
}

void rs_process(float *x, uint32_t frames, void (*fn)(float *y, uint32_t n, void *arg), void *arg)
{
    static float y48[160];
    uint32_t n, m = 0, t;
    if (!built) {
        build(ku, TU, 0.9f, TU);                 /* 19.8 kHz of the input's 22.05 */
        build((float (*)[TU])kd, TD, 0.826f, TD); /* 19.8 kHz of 24 */
        built = 1;
    }
    if (!primed) {                               /* start clean: silence behind, reads in place */
        for (n = 0; n < RU; n++) ru[n] = 0.0f;
        for (n = 0; n < RD; n++) rd[n] = 0.0f;
        wu = wd = 0;
        pu_i = 0; pu = 0.0f;
        pd_i = 0; pd = 0.0f;
        primed = 1;
    }
    for (n = 0; n < frames; n++)                 /* the input in */
        ru[(wu + n) & (RU - 1u)] = x[n];
    wu += frames;
    /* up: 48 kHz samples while the window (8 ahead of the read point) has its input */
    while (pu_i + TU / 2u < wu && m < 160u) {
        float fp = pu * (float)PH, a = 0.0f, b = 0.0f;
        uint32_t ph = (uint32_t)fp;
        float f = fp - (float)ph;
        int32_t s0, s1;
        const float *k0 = phase(&ku[0][0], TU, ph, &s0), *k1 = phase(&ku[0][0], TU, ph + 1u, &s1);
        uint32_t base = pu_i - (TU / 2u - 1u);
        for (t = 0; t < TU; t++) {
            float s = ru[(base + t) & (RU - 1u)];
            a += *k0 * s;
            b += *k1 * s;
            k0 += s0;
            k1 += s1;
        }
        y48[m++] = a + f * (b - a);
        pu += STEP_UP;
        while (pu >= 1.0f) { pu -= 1.0f; pu_i++; }
    }
    for (n = 0; n < m; n += 128u)                /* the block at 48 kHz */
        fn(&y48[n], m - n > 128u ? 128u : m - n, arg);
    for (n = 0; n < m; n++)
        rd[(wd + n) & (RD - 1u)] = y48[n];
    wd += m;
    if (!(primed & 2u)) {                        /* the first block: start a block and LAG behind the newest */
        pd_i = wd - (uint32_t)LAG - (uint32_t)((float)frames * STEP_DN) - 1u;   /* (wraps: silence before) */
        primed |= 2u;
    }
    /* down: exactly `frames` outputs */
    for (n = 0; n < frames; n++) {
        float fp = pd * (float)PH, a = 0.0f, b = 0.0f;
        uint32_t ph = (uint32_t)fp;
        float f = fp - (float)ph;
        int32_t s0, s1;
        const float *k0 = phase(&kd[0][0], TD, ph, &s0), *k1 = phase(&kd[0][0], TD, ph + 1u, &s1);
        uint32_t base = pd_i - (TD / 2u - 1u);
        for (t = 0; t < TD; t++) {
            float s = rd[(base + t) & (RD - 1u)];
            a += *k0 * s;
            b += *k1 * s;
            k0 += s0;
            k1 += s1;
        }
        x[n] = a + f * (b - a);
        pd += STEP_DN;
        while (pd >= 1.0f) { pd -= 1.0f; pd_i++; }
    }
}
