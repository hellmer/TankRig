/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The editor's view of a block (fx_view.h): every 66 ms at most, 1024 samples before and after it, their peaks and
 * RMS in dBFS and, for the equaliser and the resonance remover, 48 bands from 30 Hz to 16 kHz (a Hann window, an FFT
 * of 1024 real samples done as one of 512 complex, each band the most power of its bins). A value: 0 is -96 dBFS or less, 127 is +1.25 dBFS, in 0.75 dB. */
#include "fx_view.h"
#include "fx_chain.h"
#include "fx_biquad.h"

volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
#define HALF (VIEW_N / 2u)
static float re[HALF], im[HALF];
static uint8_t frame[VIEW_LEN], ready, fine, frame_of;
static uint32_t asked_ms, last_ms;
static uint16_t edge[2u * VIEW_BANDS + 1u];     /* each band's first bin, */
static uint8_t edge_for;                        /* for 1 the 48 bands, 2 the fine ones */

void view_watch(uint32_t block, uint32_t now_ms)
{
    const uint8_t f = block >= VIEW_FINE;
    if (f) block -= VIEW_FINE;
    if (block != view_block || f != fine) {
        view_full = 1;                          /* (no capture while it changes) */
        fine = f;
        view_block = (uint8_t)(block < FX_BLOCKS ? block : 0u);
        view_full = 0;
    }
    asked_ms = now_ms;
}

static float log2_fast(float x)                /* within 0.09 of log2 */
{
    union { float f; int32_t i; } u = {x};
    return (float)(u.i - 0x3F800000) * (1.0f / 8388608.0f);
}

static uint8_t value(float power)               /* power (of a full-scale sine: 0.5) to 0..127 */
{
    float db = 3.0103f * log2_fast(power * 2.0f + 1e-20f);   /* 10 log10 */
    db = (db + 96.0f) * (1.0f / 0.75f);
    return (uint8_t)(db < 0.0f ? 0.0f : db > 127.0f ? 127.0f : db + 0.5f);
}

static void fft(void)                           /* in place, radix 2, of HALF complex values */
{
    uint32_t i, j, len, k;
    for (i = 1, j = 0; i < HALF; i++) {
        uint32_t bit = HALF >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (len = 2; len <= HALF; len <<= 1) {
        const uint32_t half = len >> 1;
        float ws, wc;
        bq_sincos(-2.0f * MFX_PI / (float)len, &ws, &wc);
        for (i = 0; i < HALF; i += len) {
            float wr = 1.0f, wi = 0.0f;
            for (k = 0; k < half; k++) {
                float *ar = &re[i + k], *ai = &im[i + k], *br = &re[i + k + half], *bi = &im[i + k + half];
                const float tr = wr * *br - wi * *bi, ti = wr * *bi + wi * *br, t = wr * wc - wi * ws;
                *br = *ar - tr; *bi = *ai - ti;
                *ar += tr; *ai += ti;
                wi = wr * ws + wi * wc;
                wr = t;
            }
        }
    }
}

/* the power of bins 0..HALF - 1 of the VIEW_N samples, into re: they went in as HALF complex values, the even ones real
 * and the odd ones imaginary, and each pair of bins k and HALF - k comes apart on its own, in place */
static void powers(void)
{
    uint32_t k;
    float wr = 1.0f, wi = 0.0f, ws, wc;
    bq_sincos(-2.0f * MFX_PI / (float)VIEW_N, &ws, &wc);
    re[0] = (re[0] + im[0]) * (re[0] + im[0]);
    for (k = 1; k <= HALF / 2u; k++) {
        const uint32_t m = HALF - k;
        const float er = 0.5f * (re[k] + re[m]), ei = 0.5f * (im[k] - im[m]);   /* the even samples' */
        const float dr = 0.5f * (im[k] + im[m]), di = 0.5f * (re[m] - re[k]);   /* and the odd ones' */
        const float t = wr * wc - wi * ws;
        float tr, ti;
        wi = wr * ws + wi * wc;
        wr = t;
        tr = wr * dr - wi * di;
        ti = wr * di + wi * dr;
        re[k] = (er + tr) * (er + tr) + (ei + ti) * (ei + ti);
        if (m != k) re[m] = (er - tr) * (er - tr) + (ei - ti) * (ei - ti);
    }
}

static void spectrum(const int16_t *x, uint8_t *out, uint32_t bands)
{
    uint32_t i, b;
    float c = 1.0f, s = 0.0f, ws, wc;
    bq_sincos(2.0f * MFX_PI / (float)VIEW_N, &ws, &wc);
    for (i = 0; i < VIEW_N; i++) {              /* Hann: 0.5 - 0.5 cos */
        float t = c * wc - s * ws;
        (i & 1u ? im : re)[i >> 1] = (float)x[i] * (1.0f / 32768.0f) * (0.5f - 0.5f * c);
        s = s * wc + c * ws;
        c = t;
    }
    fft();
    powers();
    for (b = 0; b < bands; b++) {
        float m = 0.0f;
        for (i = edge[b]; i < edge[b + 1u] || i == edge[b]; i++)
            if (re[i] > m) m = re[i];
        out[b] = value(m * (8.0f / ((float)VIEW_N * (float)VIEW_N)));   /* (Hann's gain 1/2: a sine's power back) */
    }
}

static void levels(const int16_t *x, uint8_t *peak, uint8_t *rms)
{
    uint32_t i;
    float pk = 0.0f, sum = 0.0f;
    for (i = 0; i < VIEW_N; i++) {
        float v = (float)x[i] * (1.0f / 32768.0f);
        sum += v * v;
        v = v < 0.0f ? -v : v;
        if (v > pk) pk = v;
    }
    *peak = value(pk * pk * 0.5f);              /* (a peak as the power of a sine that high) */
    if (rms) *rms = value(sum * (0.5f / (float)VIEW_N) * 2.0f);
}

void view_poll(uint32_t now_ms)
{
    uint32_t b;
    if (view_block && now_ms - asked_ms > 3000u)
        view_watch(0, now_ms);                  /* the editor stopped asking */
    if (!view_full || ready || now_ms - last_ms < 66u)
        return;
    if (edge_for != fine + 1u) {                /* 30 Hz to 16 kHz (the fine ones, 200 Hz to 12 kHz), a bin at least each */
        const uint32_t n = fine ? 2u * VIEW_BANDS : VIEW_BANDS;
        for (b = 0; b <= n; b++)
            edge[b] = (uint16_t)((fine ? 200.0f * mfx_exp2((float)b / (float)n * 5.9068906f) : mfx_expo((float)b / (float)n, 30.0f, 16000.0f)) * (float)VIEW_N / MFX_SR + 0.5f);
        edge_for = fine + 1u;
    }
    if (fine)
        spectrum(view_pre, frame, 2u * VIEW_BANDS);
    else if (view_block == FX_EQ || view_block == FX_DERESO) {
        spectrum(view_pre, frame, VIEW_BANDS);
        spectrum(view_post, frame + VIEW_BANDS, VIEW_BANDS);
    } else
        for (b = 0; b < 2u * VIEW_BANDS; b++) frame[b] = 0;
    levels(view_pre, &frame[2u * VIEW_BANDS], &frame[2u * VIEW_BANDS + 2u]);
    levels(view_post, &frame[2u * VIEW_BANDS + 1u], 0);
    frame_of = (uint8_t)(view_block + (fine ? VIEW_FINE : 0u));
    ready = 1;
    last_ms = now_ms;
}

uint32_t view_which(void) { return frame_of; }
uint32_t view_frame(const uint8_t **f) { *f = frame; return ready ? VIEW_LEN : 0u; }
void view_sent(void) { ready = 0; view_full = 0; }
