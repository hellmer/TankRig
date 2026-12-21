/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The tuner (see fx_tuner.h). */
#include "fx_tuner.h"

#define SR2 22059u                              /* the ring's rate: the audio's 44118 Hz, halved */
#define TLEN 2048u
#define W 512u                                  /* the window compared with itself, 23 ms */
#define LAG_MIN 15u                             /* 1.47 kHz */
#define LAG_MAX 740u                            /* 29.8 Hz */
#define AVG 4u

static int16_t ring[TLEN] __attribute__((section(".bss.ram2")));
static volatile uint32_t ring_w;
static float acc;
static uint32_t half;
volatile uint32_t tuner_chz, tuner_seq;

void tuner_feed(const float *x, uint32_t frames)
{
    uint32_t n, w = ring_w;
    for (n = 0; n < frames; n++) {
        acc += x[n];
        if (++half == 2u) {                     /* the mean of two: a gentle low-pass, then half the rate */
            float v = acc * (0.5f * 32767.0f);
            v = v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v;
            ring[w & (TLEN - 1u)] = (int16_t)v;
            w++;
            acc = 0.0f;
            half = 0;
        }
    }
    ring_w = w;
}

static uint32_t d_of(const int16_t *s, uint32_t t)   /* sum over the window of (s[i] - s[i + t])^2 */
{
    uint32_t i, a = 0;
    for (i = 0; i < W; i++) {
        int32_t e = s[i] - s[i + t];
        a += (uint32_t)(e * e);
    }
    return a;
}

void tuner_detect(uint32_t now)
{
    static int16_t s[W + LAG_MAX + 2u] __attribute__((section(".bss.ram2")));
    static uint32_t last, hist[AVG], nh, silent;
    uint32_t end = ring_w, i, t, best = 0, peak = 0, shift = 0, dm, d0, dp, q7;
    uint64_t cum = 0;
    if (now - last < 40u)
        return;
    last = now;
    for (i = 0; i < W + LAG_MAX + 2u; i++) {
        int32_t v = ring[(end - (W + LAG_MAX + 2u) + i) & (TLEN - 1u)];
        s[i] = (int16_t)v;
        v = v < 0 ? -v : v;
        if ((uint32_t)v > peak) peak = (uint32_t)v;
    }
    if (peak < 100u) {                          /* about -50 dBFS: no note */
        if (++silent >= 5u && tuner_chz) { tuner_chz = 0; nh = 0; tuner_seq++; }
        return;
    }
    silent = 0;
    while ((peak >> shift) > 1023u) shift++;    /* 10 bits: a window's sum fits 32 bits */
    if (shift)
        for (i = 0; i < W + LAG_MAX + 2u; i++) s[i] = (int16_t)(s[i] >> shift);

    for (t = 1; t <= LAG_MAX; t++) {
        uint32_t d = d_of(s, t);
        cum += d;
        /* YIN: the cumulative mean normalized difference below 0.12, d * t < 0.12 * cum */
        if (t >= LAG_MIN && (uint64_t)d * t * 25u < cum * 3u) {
            while (t < LAG_MAX) {               /* on to the bottom of the dip */
                uint32_t d2 = d_of(s, t + 1u);
                if (d2 >= d) break;
                d = d2;
                t++;
            }
            best = t;
            break;
        }
    }
    if (!best || best >= LAG_MAX)
        return;
    /* the bottom between samples: a parabola through the three around it, in 1/128 of a sample */
    dm = d_of(s, best - 1u); d0 = d_of(s, best); dp = d_of(s, best + 1u);
    {
        uint32_t big = dm > dp ? dm : dp, sh = 0;
        int32_t num, den;
        while ((big >> sh) > (1u << 22)) sh++;
        dm >>= sh; d0 >>= sh; dp >>= sh;
        num = (int32_t)dm - (int32_t)dp;
        den = 2 * ((int32_t)dm - 2 * (int32_t)d0 + (int32_t)dp);
        q7 = best * 128u;
        if (den > 0) {
            int32_t off = num * 128 / den;      /* (both under 2^24: fits) */
            if (off > 64) off = 64;
            if (off < -64) off = -64;
            q7 = (uint32_t)((int32_t)q7 + off);
        }
    }
    /* average with the last ones if they agree within 1 %, else start again from this one */
    if (nh && (q7 * 100u < hist[(nh - 1u) % AVG] * 99u || q7 * 100u > hist[(nh - 1u) % AVG] * 101u))
        nh = 0;
    hist[nh % AVG] = q7;
    nh++;
    {
        uint32_t k, n = nh < AVG ? nh : AVG, sum = 0;
        for (k = 0; k < n; k++) sum += hist[k];
        /* f = SR2 / period: in hundredths of a hertz, SR2 * 100 * 128 / (q7 sum / n) */
        tuner_chz = (SR2 * 12800u * n + sum / 2u) / sum;   /* (under 2^31) */
    }
    tuner_seq++;
}
