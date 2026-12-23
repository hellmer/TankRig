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
#define SPLIT 64u                               /* lags under this (345 Hz up): searched one by one; over it, by fours */
#define MAINS_LAG 441u                          /* 20 ms, a cycle of the 50 Hz mains (441.18) */
#define MAINS_MAX 1000u                         /* a peak over this (-30 dBFS) is a note, whatever its pitch */
#define DEC_N ((W + LAG_MAX + 2u) / 4u)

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

static uint32_t dc_of(const int16_t *c, uint32_t u)   /* the same on the signal at a quarter of the rate */
{
    uint32_t i, a = 0;
    for (i = 0; i < W / 4u; i++) {
        int32_t e = c[i] - c[i + u];
        a += (uint32_t)(e * e);
    }
    return a;
}

/* Only mains hum? What repeats every 20 ms cancels against itself 20 ms before, and the harmonics of 50 Hz with it; a
 * note does not. The nearest one, the bass's low G (49 Hz), leaves an eighth of its fundamental and more of its
 * harmonics: so hum is what leaves under a tenth, or under 32 (-60 dBFS) in all. A string within some cents of 50 Hz
 * looks the same, hence only below MAINS_MAX, which also keeps the sums in 32 bits. */
static uint32_t only_hum(const int16_t *s, uint32_t n)
{
    uint32_t i, all = 0, left = 0;
    for (i = MAINS_LAG; i < n; i++) {
        int32_t v = s[i], e = v - s[i - MAINS_LAG];
        all += (uint32_t)(v * v);
        left += (uint32_t)(e * e);
    }
    return left < all / 100u || left < (n - MAINS_LAG) * 1024u;
}

/* The search costs a pass of the main loop: every lag at the full rate took 40 ms with the effects running, which
 * held up the knobs, the footswitches and the editor. So the long lags are searched at a quarter of the rate (a
 * sixteenth of the work), with a looser threshold, and only the dips found there are measured at the full rate. */
void tuner_detect(uint32_t now)
{
    static int16_t s[W + LAG_MAX + 2u] __attribute__((section(".bss.ram2")));
    int16_t c[DEC_N];                           /* (the stack has 24 KiB; RAM is full) */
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
    if (peak < 100u || (peak < MAINS_MAX && only_hum(s, W + LAG_MAX + 2u))) {   /* about -50 dBFS, or hum: no note */
        if (++silent >= 5u && tuner_chz) { tuner_chz = 0; nh = 0; tuner_seq++; }
        return;
    }
    silent = 0;
    while ((peak >> shift) > 1023u) shift++;    /* 10 bits: a window's sum fits 32 bits */
    if (shift)
        for (i = 0; i < W + LAG_MAX + 2u; i++) s[i] = (int16_t)(s[i] >> shift);

    /* YIN: the first dip of the cumulative mean normalized difference below 0.12, d * t < 0.12 * cum */
    for (t = 1; t < SPLIT; t++) {
        uint32_t d = d_of(s, t);
        cum += d;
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
    if (!best) {
        uint32_t u, d, d1;
        for (i = 0; i < DEC_N; i++)
            c[i] = (int16_t)((s[4u * i] + s[4u * i + 1u] + s[4u * i + 2u] + s[4u * i + 3u]) >> 2);
        d = dc_of(c, SPLIT / 4u);
        for (u = SPLIT / 4u; u < LAG_MAX / 4u; u++, d = d1) {
            d1 = dc_of(c, u + 1u);
            cum += (uint64_t)d * 16u;           /* (a quarter of the samples, and four lags) */
            /* a dip below 0.3 (d * 4 is the full rate's d): its bottom at the full rate, and the real threshold */
            if (d1 >= d && (uint64_t)d * 4u * (4u * u) * 10u < cum * 3u) {
                uint32_t k, at = 0, m = 0xFFFFFFFFu;
                for (k = 4u * u - 4u; k <= 4u * u + 4u; k++) {
                    uint32_t v = d_of(s, k);
                    if (v < m) { m = v; at = k; }
                }
                if ((uint64_t)m * at * 25u < cum * 3u) { best = at; break; }
            }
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
