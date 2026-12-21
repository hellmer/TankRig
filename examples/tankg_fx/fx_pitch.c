/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Pitch shifter (see fx_pitch.h).
 *
 * Each head reads the line at a delay d that moves by (1 - ratio) a sample: it falls when shifting up, grows when
 * shifting down. When it leaves its window (length J) it jumps to half a window from the other head; its gain
 * (sin^2 over its window) is zero there, while the other head, mid-window, carries the sound. Without tracking J is
 * fixed (30 ms). With it, half a window is a whole number of periods (J about 45 ms, at least two periods): the two
 * heads then always read the waveform in phase, so the crossfade neither cancels nor beats, which is what makes
 * low notes warble and thin out. The gains are normalized by their sum (the two windows can differ for a moment
 * after the pitch changes). */
#include "fx_pitch.h"

#define PLEN 3000u                              /* 68 ms: the farthest read, DMIN + J_MAX + 1, fits */
#define DMIN 64.0f                              /* the nearest a head reads: room for the block's writes */
#define J_FIXED 1323.0f                         /* 30 ms */
#define J_TRACK 1985.0f                         /* 45 ms */
#define J_MAX 2900.0f
#define DEC 4u                                  /* the detector's decimation */
#define DLEN 1024u

static float *line;                             /* PLEN floats of the chain's shared memory (pitch_attach) */
static uint32_t wpos;
static float d[2] = {DMIN, DMIN + 0.5f * J_FIXED}, J[2] = {J_FIXED, J_FIXED};
static int16_t dec[DLEN] __attribute__((section(".bss.ram2")));                      /* the input at 11 kHz, for the detector */
static volatile uint32_t dec_w;
static float dec_acc;
static uint32_t dec_n;
volatile uint16_t pitch_period;
const uint32_t pitch_bytes = PLEN * sizeof(float);

void pitch_attach(float *mem)
{
    uint32_t n;
    line = mem;
    for (n = 0; n < PLEN; n++) line[n] = 0.0f;
}

static float next_j(int tracking)                /* the window: twice a whole number of periods when tracking */
{
    uint32_t p = pitch_period;
    float n, j;
    if (!tracking || p == 0u)
        return tracking ? J_TRACK : J_FIXED;
    n = (float)(uint32_t)(0.5f * J_TRACK / (float)p + 0.5f);
    if (n < 1.0f) n = 1.0f;
    j = 2.0f * n * (float)p;
    while (j > J_MAX && n > 1.0f) {
        n -= 1.0f;
        j = 2.0f * n * (float)p;
    }
    return j > J_MAX ? J_MAX : j;
}

static inline float mfx_clamp_p(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

static inline float win(float pos, float len)   /* sin^2(pi pos / len), pos in 0..len: a parabola pair */
{
    float t = pos / len, s;
    if (t <= 0.0f || t >= 1.0f) return 0.0f;
    s = 4.0f * t * (1.0f - t);                  /* close to sin(pi t) */
    return s * s;
}

static inline float tap(float delay)
{
    uint32_t i = (uint32_t)delay;
    float f = delay - (float)i, a, b;
    uint32_t p0 = wpos >= i ? wpos - i : wpos + PLEN - i, p1 = p0 ? p0 - 1u : PLEN - 1u;
    a = line[p0];
    b = line[p1];
    return a + f * (b - a);
}

/* off: only keep the line and the detector's input current, so switching on starts from the present */
void pitch_feed(const float *x, uint32_t frames)
{
    uint32_t n;
    for (n = 0; n < frames; n++) {
        line[wpos] = x[n];
        dec_acc += x[n];
        if (++dec_n == DEC) {
            float v = dec_acc * (32767.0f / (float)DEC);
            v = v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v;
            dec[dec_w & (DLEN - 1u)] = (int16_t)v;
            dec_w++;
            dec_acc = 0.0f;
            dec_n = 0;
        }
        if (++wpos == PLEN) wpos = 0;
    }
}

void pitch_process(float *x, uint32_t frames, float ratio, float mix, int tracking)
{
    const float step = 1.0f - ratio;
    uint32_t n, h;
    for (n = 0; n < frames; n++) {
        float in = x[n], y = 0.0f, gs = 0.0f;
        line[wpos] = in;
        dec_acc += in;                          /* the detector's input: 4-sample means, as int16 */
        if (++dec_n == DEC) {
            float v = dec_acc * (32767.0f / (float)DEC);
            v = v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v;
            dec[dec_w & (DLEN - 1u)] = (int16_t)v;
            dec_w++;
            dec_acc = 0.0f;
            dec_n = 0;
        }
        for (h = 0; h < 2u; h++)
            d[h] += step;
        for (h = 0; h < 2u; h++) {
            float g;
            if (d[h] < DMIN || d[h] > DMIN + J[h]) {   /* out of its window: half a window from the other head */
                J[h] = next_j(tracking);
                d[h] = d[h ^ 1u] + (d[h] < DMIN ? 0.5f : -0.5f) * J[h];
                d[h] = mfx_clamp_p(d[h], DMIN, DMIN + J[h]);
            }
            g = win(d[h] - DMIN, J[h]);
            y += g * tap(d[h]);
            gs += g;
        }
        y = gs > 0.05f ? y / gs : y * 20.0f;
        x[n] = in + mix * (y - in);
        if (++wpos == PLEN) wpos = 0;
    }
}

/* YIN on the last 300 + 276 decimated samples: lags 10..276 (1100 Hz down to 40 Hz). Integer, main loop. */
#define YW 300u
#define LAG_MIN 10u
#define LAG_MAX 276u
void pitch_detect(void)
{
    static int16_t s[YW + LAG_MAX] __attribute__((section(".bss.ram3")));
    uint32_t end = dec_w, i, t, best = 0;
    uint64_t cum = 0;
    int64_t energy = 0;
    for (i = 0; i < YW + LAG_MAX; i++)
        s[i] = dec[(end - (YW + LAG_MAX) + i) & (DLEN - 1u)];
    for (i = 0; i < YW; i++)
        energy += (int32_t)(s[i] >> 5) * (s[i] >> 5);
    if (energy < (int64_t)YW * 4) {             /* silence (below about -50 dBFS): keep the last period */
        return;
    }
    for (t = 1; t <= LAG_MAX; t++) {
        uint32_t acc = 0;
        for (i = 0; i < YW; i++) {
            int32_t e = (s[i] >> 5) - (s[i + t] >> 5);
            acc += (uint32_t)(e * e);
        }
        cum += acc;
        /* cumulative mean normalized difference below 0.15: acc * t < 0.15 * cum */
        if (t >= LAG_MIN && (uint64_t)acc * t * 20u < cum * 3u) {
            /* walk on to the bottom of this dip */
            while (t < LAG_MAX) {
                uint32_t a2 = 0;
                for (i = 0; i < YW; i++) {
                    int32_t e = (s[i] >> 5) - (s[i + t + 1u] >> 5);
                    a2 += (uint32_t)(e * e);
                }
                if (a2 >= acc) break;
                acc = a2;
                t++;
            }
            best = t;
            break;
        }
    }
    if (best)
        pitch_period = (uint16_t)(best * DEC);
}
