/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* NAM A2-Lite inference (see fx_nam.h).
 *
 * The model, per sample x:
 *   layer input  l = rechannel * x                                   (3 channels)
 *   each layer   z = conv_K,dilation(l history) + bias + mixin * x
 *                a = LeakyReLU(z, 0.01);  head += a;  l += layer1x1 a + bias   (the last layer skips the 1x1)
 *   output       y = (conv_16(head history) + bias) * head_scale
 * Each layer keeps its input history in a ring (lookback + one block), processed a block at a time, tap by tap,
 * so a tap's nine weights stay in registers over the whole block. */
#include "fx_nam.h"

#define CH 3
#define LAYERS 23
#define HEAD_K 16
#define FR 128u                                 /* frames per call, at most */

static const uint8_t kern[LAYERS] = {6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 15, 15, 6, 6, 6, 6, 6, 6, 6};
static const uint16_t dil[LAYERS] = {1, 3, 7, 17, 41, 101, 239, 1, 3, 7, 17, 41, 101, 239, 1, 13, 1, 3, 7, 17, 41,
                                     101, 239};
/* ring sizes, (K - 1) * dilation + FR, in columns of 3 floats: 9275 columns, 111 KB */
#define HIST_COLS 9275u

uint32_t nam_stage[NAM_WEIGHTS];
static union { uint32_t u[2][NAM_WEIGHTS]; float f[2][NAM_WEIGHTS]; } wbuf;   /* two sets: one in use */
static volatile uint8_t w_ready = 0xFF;         /* the set the main loop has ready (0xFF: none new) */
static volatile uint8_t loaded;
static int8_t w_use = -1;                       /* the set the audio uses (-1: no model) */

static float hist[HIST_COLS * CH];
static float *h_base[LAYERS];
static uint16_t h_size[LAYERS], h_wp[LAYERS];
static float head_hist[(HEAD_K - 1 + FR) * CH];
static float lin[FR * CH], zb[FR * CH], cond[FR];
static float fade;                              /* fades in after a new model (its history starts empty) */

int nam_loaded(void) { return loaded; }
const uint32_t nam_bytes = sizeof hist + sizeof wbuf + sizeof nam_stage + sizeof head_hist + sizeof lin + sizeof zb + sizeof cond;

/* the stream order (NeuralAmpModelerCore's loader) into ours, per layer: conv [k][in][out], l1x1 [in][out],
 * head [k][in]. Plain 32-bit moves: no float in the main loop. */
int nam_publish(void)
{
    uint32_t i, l, set = w_use == 0 ? 1u : 0u, at = 0;
    uint32_t *d = wbuf.u[set];
    const uint32_t *s = nam_stage;
    for (i = 0; i < NAM_WEIGHTS; i++) {
        uint32_t e = (s[i] >> 23) & 0xFFu;
        if (e == 0xFFu || e > 127u + 20u)       /* NaN, infinity, or above 2^20: not a model */
            return 0;
    }
    if (w_ready != 0xFF)
        return 0;                               /* the previous one is not taken yet */
    for (i = 0; i < CH; i++)
        d[at + i] = s[at + i];                  /* rechannel */
    at += CH;
    for (l = 0; l < LAYERS; l++) {
        uint32_t K = kern[l], o, j, k;
        for (o = 0; o < CH; o++)                /* conv: stream [out][in][k] -> [k][in][out] */
            for (j = 0; j < CH; j++)
                for (k = 0; k < K; k++)
                    d[at + k * 9u + j * 3u + o] = s[at + o * CH * K + j * K + k];
        at += K * 9u;
        for (i = 0; i < 6u; i++)                /* conv bias, mixin */
            d[at + i] = s[at + i];
        at += 6u;
        for (o = 0; o < CH; o++)                /* layer1x1: [out][in] -> [in][out] */
            for (j = 0; j < CH; j++)
                d[at + j * 3u + o] = s[at + o * CH + j];
        at += 9u;
        for (i = 0; i < CH; i++)
            d[at + i] = s[at + i];
        at += CH;
    }
    {
        uint32_t j, k;                          /* head: [in][k] -> [k][in] */
        for (j = 0; j < CH; j++)
            for (k = 0; k < HEAD_K; k++)
                d[at + k * 3u + j] = s[at + j * HEAD_K + k];
        at += HEAD_K * CH;
    }
    d[at] = s[at];                              /* head bias */
    d[at + 1] = s[at + 1];                      /* head scale */
    __asm__ volatile("" ::: "memory");
    w_ready = (uint8_t)set;
    loaded = 1;
    return 1;
}

static void reset_history(void)
{
    uint32_t l, at = 0, i;
    for (l = 0; l < LAYERS; l++) {
        h_base[l] = &hist[at * CH];
        h_size[l] = (uint16_t)((kern[l] - 1u) * dil[l] + FR);
        h_wp[l] = 0;
        at += h_size[l];
    }
    for (i = 0; i < HIST_COLS * CH; i++)
        hist[i] = 0.0f;
    for (i = 0; i < (HEAD_K - 1 + FR) * CH; i++)
        head_hist[i] = 0.0f;
    fade = 0.0f;
}

/* columns [start, start + n) of a ring of `size`, as at most two runs */
#define RUNS(start, n, size, ...)                                           \
    do {                                                                    \
        uint32_t r0_ = (start), n1_ = (size) - r0_, f_ = 0, c_;             \
        if (n1_ > (n)) n1_ = (n);                                           \
        for (c_ = r0_; f_ < n1_; f_++, c_++) { __VA_ARGS__ }                      \
        for (c_ = 0; f_ < (n); f_++, c_++) { __VA_ARGS__ }                        \
    } while (0)

static void layer(const float *w, uint32_t l, uint32_t nf, int last)
{
    const uint32_t K = kern[l], D = dil[l], size = h_size[l];
    float *h = h_base[l];
    const float *cb = w + K * 9u, *mw = cb + 3, *lw = mw + 3, *lb = lw + 9;
    uint32_t wp = h_wp[l], k, f;

    RUNS(wp, nf, size, {                        /* the block's input into the ring */
        h[c_ * 3u] = lin[f_ * 3u];
        h[c_ * 3u + 1u] = lin[f_ * 3u + 1u];
        h[c_ * 3u + 2u] = lin[f_ * 3u + 2u];
    });
    wp += nf;
    if (wp >= size) wp -= size;
    h_wp[l] = (uint16_t)wp;

    for (f = 0; f < nf; f++) {
        zb[f * 3u] = cb[0] + mw[0] * cond[f];
        zb[f * 3u + 1u] = cb[1] + mw[1] * cond[f];
        zb[f * 3u + 2u] = cb[2] + mw[2] * cond[f];
    }
    for (k = 0; k < K; k++) {
        const float *wk = w + k * 9u;
        const float w0 = wk[0], w1 = wk[1], w2 = wk[2], w3 = wk[3], w4 = wk[4], w5 = wk[5];
        const float w6 = wk[6], w7 = wk[7], w8 = wk[8];
        uint32_t back = (K - 1u - k) * D + nf, start = wp >= back ? wp - back : wp + size - back;
        RUNS(start, nf, size, {
            const float *s = &h[c_ * 3u];
            float *z = &zb[f_ * 3u];
            const float s0 = s[0], s1 = s[1], s2 = s[2];
            z[0] += w0 * s0 + w3 * s1 + w6 * s2;
            z[1] += w1 * s0 + w4 * s1 + w7 * s2;
            z[2] += w2 * s0 + w5 * s1 + w8 * s2;
        });
    }
    {
        const float l00 = lw[0], l01 = lw[1], l02 = lw[2], l10 = lw[3], l11 = lw[4], l12 = lw[5];
        const float l20 = lw[6], l21 = lw[7], l22 = lw[8], b0 = lb[0], b1 = lb[1], b2 = lb[2];
        float *hh = &head_hist[(HEAD_K - 1u) * CH];
        for (f = 0; f < nf; f++) {
            float a0 = zb[f * 3u], a1 = zb[f * 3u + 1u], a2 = zb[f * 3u + 2u];
            a0 = a0 >= 0.0f ? a0 : 0.01f * a0;
            a1 = a1 >= 0.0f ? a1 : 0.01f * a1;
            a2 = a2 >= 0.0f ? a2 : 0.01f * a2;
            if (l == 0) {
                hh[f * 3u] = a0; hh[f * 3u + 1u] = a1; hh[f * 3u + 2u] = a2;
            } else {
                hh[f * 3u] += a0; hh[f * 3u + 1u] += a1; hh[f * 3u + 2u] += a2;
            }
            if (!last) {
                lin[f * 3u] += b0 + l00 * a0 + l10 * a1 + l20 * a2;
                lin[f * 3u + 1u] += b1 + l01 * a0 + l11 * a1 + l21 * a2;
                lin[f * 3u + 2u] += b2 + l02 * a0 + l12 * a1 + l22 * a2;
            }
        }
    }
}

void nam_process(float *x, uint32_t frames, float in_gain, float out_gain)
{
    const float *w;
    uint32_t f, l, k, at;
    float hb, hs;
    if (w_ready != 0xFF) {                      /* a new model: take it, start from silence */
        w_use = (int8_t)w_ready;
        __asm__ volatile("" ::: "memory");
        w_ready = 0xFF;
        reset_history();
    }
    if (w_use < 0 || frames > FR)
        return;                                 /* no model: the signal passes */
    w = wbuf.f[w_use];
    for (f = 0; f < frames; f++) {
        float v = x[f] * in_gain;
        cond[f] = v;
        lin[f * 3u] = w[0] * v;
        lin[f * 3u + 1u] = w[1] * v;
        lin[f * 3u + 2u] = w[2] * v;
    }
    at = CH;
    for (l = 0; l < LAYERS; l++) {
        layer(w + at, l, frames, l == LAYERS - 1u);
        at += kern[l] * 9u + 18u;
    }
    hb = w[at + HEAD_K * CH];
    hs = w[at + HEAD_K * CH + 1u] * out_gain;
    for (f = 0; f < frames; f++) {
        float y = hb;
        const float *hw = w + at;
        for (k = 0; k < HEAD_K; k++) {
            const float *s = &head_hist[(f + k) * CH];
            y += hw[k * 3u] * s[0] + hw[k * 3u + 1u] * s[1] + hw[k * 3u + 2u] * s[2];
        }
        if (fade < 1.0f) fade += 1.0f / 8192.0f;   /* 0.19 s */
        x[f] = y * hs * fade;
    }
    for (f = 0; f < (HEAD_K - 1u) * CH; f++)       /* keep the last 15 columns for the next block */
        head_hist[f] = head_hist[frames * CH + f];
}
