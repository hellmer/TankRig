/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 44.1 <-> 48 kHz (see fx_resample.h). The ratio is exactly 160/147, so a 48 kHz sample falls on one of 160 places
 * between two input samples, and a 44.1 kHz one on one of 147: each has its own taps, nothing is interpolated between
 * phases. Down runs a block and a 12-sample margin behind what the block made, so its window always has its samples.
 * In integers (the pi32v2 multiplies and adds 64 bits in the time of one float add): samples in 32 bits, 2^24 = 1.0,
 * taps in 16, 2^15 = 1.0. The taps are built on the first call (in the audio interrupt, where float is allowed):
 * Blackman-windowed sinc, each phase's sum exactly 1. Phase PH - p is phase p reversed (tap T - 1 - t sits at minus
 * the time of tap t), so only phases 0..PH/2 are stored. */
#include "fx_resample.h"
#include "fx_dsp.h"

#define PU 160u                                 /* up: phases, */
#define PD 147u                                 /* and down */
#define TU 16u                                  /* up taps, input-rate units */
#define TD 20u                                  /* down taps, 48 kHz units */
#define LAG 12u                                 /* the down side's margin behind the newest 48 kHz sample */
#define KEEP 40u                                /* 48 kHz samples kept from block to block, at most (about 24) */
#define NU (TU + 128u)                          /* the input: what the next window still needs, and a block */
#define ND (KEEP + 160u)
#define ONE 16777216.0f

/* in the chain's shared memory, with NAM's (rs_attach) */
static int16_t *ku, *kd;
static int32_t *bu, *bd;
static uint32_t nu, nd;                          /* samples in them */
static uint32_t pu, pd, pu_i, pd_i;              /* read points: phase, whole part (index) */
static uint8_t built, primed;
#define KU_N ((PU / 2u + 1u) * TU)
#define KD_N ((PD / 2u + 1u) * TD)
const uint32_t rs_bytes = (KU_N + KD_N) * sizeof(int16_t) + (NU + ND) * sizeof(int32_t);

void rs_attach(float *mem)
{
    bu = (int32_t *)mem;
    bd = bu + NU;
    ku = (int16_t *)(bd + ND);
    kd = ku + KU_N;
    built = 0;
    primed = 0;
}

static float sinpi(float x) { return mfx_sin_turns(0.5f * x); }
static float cospi(float x) { return mfx_sin_turns(0.5f * x + 0.25f); }

static void build(int16_t *k, uint32_t phases, uint32_t taps, float cut)
{
    uint32_t p, t;
    for (p = 0; p <= phases / 2u; p++, k += taps) {
        float frac = (float)p / (float)phases, sum = 0.0f, row[TD];
        int32_t left = 32768;
        for (t = 0; t < taps; t++) {
            float x = (float)t - (float)(taps / 2u - 1u) - frac;      /* time from the read point, in samples */
            float u = x / (0.5f * (float)taps), w, s;
            row[t] = 0.0f;
            if (u <= -1.0f || u >= 1.0f) continue;
            w = 0.42f + 0.5f * cospi(u) + 0.08f * cospi(2.0f * u);
            s = x == 0.0f ? cut : sinpi(cut * x) / (MFX_PI * x);
            row[t] = s * w;
            sum += row[t];
        }
        for (t = 0; t < taps; t++) {
            float v = row[t] / sum * 32768.0f;
            k[t] = (int16_t)(v < 0.0f ? v - 0.5f : v + 0.5f);
            left -= k[t];
        }
        k[taps / 2u - 1u] = (int16_t)(k[taps / 2u - 1u] + left);      /* (the largest, about 0.9) */
    }
}

void rs_reset(void) { primed = 0; }

static inline int32_t to_q(float v)
{
    v = v > 100.0f ? 100.0f : v < -100.0f ? -100.0f : v;
    return (int32_t)(v * ONE);
}

/* one output: the taps of phase ph over s, a stored row or a stored row backwards. Four taps a turn, by moving
 * pointers (indexed, the compiler spilled them all); not inline, for its registers. taps: a multiple of 4 */
static __attribute__((noinline)) float fir(const int16_t *k, uint32_t phases, uint32_t taps, uint32_t ph,
                                           const int32_t *s)
{
    int64_t a = 0, b = 0;                        /* (in turns: a sum waits for its last multiply-add) */
    int32_t step = 1;
    uint32_t n = taps / 4u;
    if (ph <= phases / 2u) {
        k += ph * taps;
    } else {
        k += (phases - ph) * taps + taps - 1u;
        step = -1;
    }
    do {
        a += (int64_t)*k * *s++; k += step;
        b += (int64_t)*k * *s++; k += step;
        a += (int64_t)*k * *s++; k += step;
        b += (int64_t)*k * *s++; k += step;
    } while (--n);
    return (float)(int32_t)((a + b) >> 15) * (1.0f / ONE);
}

/* what the next window needs (from `behind` samples before the read point), to the buffer's front */
static void to_front(int32_t *b, uint32_t *len, uint32_t *at, uint32_t behind)
{
    uint32_t i, n = *at - behind;
    *len -= n;
    *at = behind;
    for (i = 0; i < *len; i++)
        b[i] = b[i + n];
}

void rs_process(float *x, uint32_t frames, void (*fn)(float *y, uint32_t n, void *arg), void *arg)
{
    static float y48[160];
    uint32_t n, m = 0;
    if (!built) {
        build(ku, PU, TU, 0.9f);                 /* 19.8 kHz of the input's 22.05 */
        build(kd, PD, TD, 0.826f);               /* 19.8 kHz of 24 */
        built = 1;
    }
    if (!primed) {                               /* start clean: silence behind, reads in place */
        for (n = 0; n < NU; n++) bu[n] = 0;
        for (n = 0; n < ND; n++) bd[n] = 0;
        nu = pu_i = TU / 2u - 1u;
        nd = KEEP;
        pu = pd = 0;
    }
    for (n = 0; n < frames; n++)                 /* the input in */
        bu[nu + n] = to_q(x[n]);
    nu += frames;
    /* up: 48 kHz samples while the window (8 ahead of the read point) has its input */
    while (pu_i + TU / 2u < nu && m < 160u) {
        y48[m++] = fir(ku, PU, TU, pu, bu + pu_i - (TU / 2u - 1u));
        pu += PD;
        if (pu >= PU) { pu -= PU; pu_i++; }
    }
    to_front(bu, &nu, &pu_i, TU / 2u - 1u);
    fn(y48, m, arg);                             /* the block at 48 kHz */
    for (n = 0; n < m; n++)
        bd[nd + n] = to_q(y48[n]);
    nd += m;
    if (!primed) {                               /* the first block: start a block and LAG behind the newest */
        pd_i = nd - LAG - frames * PU / PD - 1u;
        primed = 1;
    }
    for (n = 0; n < frames; n++) {               /* down: exactly `frames` outputs */
        x[n] = fir(kd, PD, TD, pd, bd + pd_i - (TD / 2u - 1u));
        pd += PU - PD;
        pd_i++;
        if (pd >= PD) { pd -= PD; pd_i++; }
    }
    to_front(bd, &nd, &pd_i, TD / 2u - 1u);
}
