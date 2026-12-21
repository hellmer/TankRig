/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* NAM A2-Lite inference (see fx_nam.h).
 *
 * The model, per sample x:
 *   layer input  l = rechannel * x                                   (3 channels)
 *   each layer   z = conv_K,dilation(l history) + bias + mixin * x
 *                a = LeakyReLU(z, 0.01);  head += a;  l += layer1x1 a + bias   (the last layer skips the 1x1)
 *   output       y = (conv_16(head history) + bias) * head_scale
 *
 * Fixed point (2026-12-21): on the pedal the float version took 174 % of an audio block. The pi32v2's float unit
 * takes about four cycles an operation, one after the other; its integer unit multiplies two 32-bit words into a
 * 64-bit sum in one instruction (r1_r0 += a * b). So the signals are 32-bit Q23 (23 fractional bits: steps of
 * 1.2e-7, range +-256; the largest seen on a capture driven +24 dB with a full-scale square wave: 110), the head's
 * sum Q21 (range +-1024; seen: 390), and each layer's weights 32-bit with their own scale (the largest of the layer
 * at 2^28: 28 bits, more than a float's 24), summed in 64 bits, rounded once per output. Stored values saturate
 * instead of wrapping. Against a float64 reference the error stays 117 dB below full scale with a -40 dB input
 * and 134 dB at full level (the float version: 122 and 138).
 * Each frame keeps its three sums in registers through all of a layer's taps; the frames go in runs where no tap's
 * read wraps the ring, so a tap's read is a pointer and an offset. The work goes in sub-blocks of 32 frames, so
 * each layer's history ring needs only lookback + 32 columns. */
#include "fx_nam.h"
#include <stdint.h>

#define CH 3
#define LAYERS 23
#define HEAD_K 16
#define SUB 32u                                 /* frames per pass */

static const uint8_t kern[LAYERS] = {6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 15, 15, 6, 6, 6, 6, 6, 6, 6};
static const uint16_t dil[LAYERS] = {1, 3, 7, 17, 41, 101, 239, 1, 3, 7, 17, 41, 101, 239, 1, 13, 1, 3, 7, 17, 41,
                                     101, 239};
/* ring sizes, (K - 1) * dilation + SUB, in columns of 3 words: 7067 columns, 83 KB */
#define HIST_COLS 7067u

/* one set of weights: while a new model arrives the block is silent (it starts from an empty history anyway) */
static union { uint32_t u[NAM_WEIGHTS]; float f[NAM_WEIGHTS]; } wbuf;
#define W_NONE 0u                               /* no model: the signal passes */
#define W_LOADING 1u                            /* weights being written: the block outputs silence */
#define W_NEW 2u                                /* a model is complete: the audio starts it from silence */
#define W_RUN 3u
static volatile uint8_t w_state = W_NONE;
static volatile uint8_t loaded;
static uint8_t rx_bad;
/* the same weights in fixed point (nam_rx_end): layer l's at wq[w_at[l]..], scaled by 2^sh[l] (sh[LAYERS]: the
 * head's); its two biases and the rechannel in Q20; the head's bias and scale stay float (wbuf) */
static int32_t wq[NAM_WEIGHTS];
static uint8_t sh[LAYERS + 1u];
static uint32_t w_at[LAYERS + 1u];              /* each layer's first weight; [LAYERS]: the head's */
#ifndef Q
#define Q 23                                    /* the signals' fractional bits (range +-256) */
#endif
#ifndef QH
#define QH 21                                   /* the head's sum's (range +-1024: it adds up all 23 layers) */
#endif
_Static_assert(Q > QH, "the head's sum takes the signals scaled down");
#define W_TOP 28                                /* the largest weight of a layer at 2^28 */

static int32_t *hist;                           /* HIST_COLS * CH words of the chain's shared memory (nam_attach) */
static int32_t *h_base[LAYERS];
static uint16_t h_size[LAYERS], h_wp[LAYERS];
static int32_t head_hist[(HEAD_K - 1 + SUB) * CH];
/* a sub-block between the two halves of the model (SPLIT): its input, the layers' running input and the head's
 * sum; two of them, so the second core can run the first half of one while this core runs the second half of the
 * one before (nam_process) */
static int32_t lin0[SUB * CH], cond0[SUB], hh0[SUB * CH];
static int32_t lin1[SUB * CH], cond1[SUB], hh1[SUB * CH];
#define LIN(S) ((S) ? lin1 : lin0)
#define COND(S) ((S) ? cond1 : cond0)
#define HH(S) ((S) ? hh1 : hh0)
#define SPLIT 13u                               /* layers 0..12 | 13..22 and the head: about 820 | 830 MACs a frame */
static float fade;                              /* fades in after a new model (its history starts empty) */

int nam_loaded(void) { return loaded; }
const uint32_t nam_bytes = HIST_COLS * CH * sizeof(int32_t);

/* ---- receiving (main loop: integers only) ---- */

/* where the .nam's weight i goes in our layout: per layer, conv [k][in][out] (the .nam: [out][in][k]),
 * layer1x1 [in][out] (the .nam: [out][in]); the head [k][in] (the .nam: [in][k]); the rest in place */
static uint32_t place(uint32_t i)
{
    uint32_t at = CH, l;
    if (i < CH) return i;
    for (l = 0; l < LAYERS; l++) {
        uint32_t K = kern[l], conv = K * 9u, n = conv + 18u;
        if (i < at + n) {
            uint32_t r = i - at;
            if (r < conv) {                     /* r = (out * 3 + in) * K + k */
                uint32_t k = r % K, oi = r / K, in = oi % 3u, out = oi / 3u;
                return at + k * 9u + in * 3u + out;
            }
            r -= conv;
            if (r >= 6u && r < 15u) {           /* layer1x1: r - 6 = out * 3 + in */
                uint32_t q = r - 6u;
                return at + conv + 6u + (q % 3u) * 3u + q / 3u;
            }
            return i;                           /* biases, mixin */
        }
        at += n;
    }
    if (i < at + HEAD_K * CH) {                 /* head: (in * 16 + k) */
        uint32_t r = i - at;
        return at + (r % HEAD_K) * 3u + r / HEAD_K;
    }
    return i;                                   /* head bias, head scale */
}

/* the audio interrupt only reads the weights in W_NEW/W_RUN, and it preempts this loop, never the other way round,
 * so once w_state is W_LOADING the main loop owns them */
void nam_rx_begin(void)
{
    w_state = W_LOADING;
    __asm__ volatile("" ::: "memory");
    loaded = 0;
    rx_bad = 0;
}

/* the weights in our layout, word by word (for saving a model to flash, and loading it back: nam_rx_raw) */
uint32_t nam_word(uint32_t i) { return i < NAM_WEIGHTS ? wbuf.u[i] : 0u; }

void nam_rx_raw(uint32_t i, uint32_t bits)
{
    uint32_t e = (bits >> 23) & 0xFFu;
    if (w_state != W_LOADING || i >= NAM_WEIGHTS || e == 0xFFu || e > 127u + 20u) {
        rx_bad = 1;
        return;
    }
    wbuf.u[i] = bits;
}

void nam_rx_word(uint32_t index, uint32_t bits)
{
    uint32_t e = (bits >> 23) & 0xFFu;
    if (w_state != W_LOADING || index >= NAM_WEIGHTS || e == 0xFFu || e > 127u + 20u) {   /* NaN, infinity, above 2^20: not a model */
        rx_bad = 1;
        return;
    }
    wbuf.u[place(index)] = bits;
}

/* a float's bits times 2^s, rounded, saturated to 32 bits (integers only) */
static int32_t fix(uint32_t bits, int32_t s)
{
    int32_t e = (int32_t)(bits >> 23 & 0xFFu), sh_ = e - 150 + s;
    uint32_t m = (bits & 0x7FFFFFu) | 0x800000u, v;
    if (e == 0)
        return 0;                               /* zero (or a denormal: as good as zero) */
    if (sh_ >= 0)
        v = sh_ >= 7 ? 0x7FFFFFFFu : m << sh_;  /* (m < 2^24: up to 2^31 - 1) */
    else
        v = sh_ <= -25 ? 0u : (m + (1u << (-sh_ - 1))) >> -sh_;
    if (v > 0x7FFFFFFFu) v = 0x7FFFFFFFu;
    return bits >> 31 ? -(int32_t)v : (int32_t)v;
}

/* the fixed-point copy: per layer, the scale that puts its largest weight just under 2^W_TOP */
static void to_fixed(void)
{
    uint32_t l, i, at = CH;
    for (l = 0; l <= LAYERS; l++) {
        uint32_t n = l < LAYERS ? kern[l] * 9u + 18u : HEAD_K * CH, emax = 0;
        w_at[l] = at;
        for (i = 0; i < n; i++) {
            uint32_t r = i;                     /* (the layer's weights: conv, mixin, 1x1; not its biases) */
            uint32_t e = wbuf.u[at + i] >> 23 & 0xFFu;
            if (l < LAYERS && ((r >= kern[l] * 9u && r < kern[l] * 9u + 3u) || r >= kern[l] * 9u + 15u))
                continue;
            if (e > emax) emax = e;
        }
        /* |w| < 2^(emax - 126): scale 2^(W_TOP - (emax - 126)) */
        sh[l] = (uint8_t)(emax ? (int32_t)W_TOP - ((int32_t)emax - 126) : W_TOP);
        if (sh[l] > W_TOP) sh[l] = W_TOP;       /* (small weights: 2^-28 steps are enough; and the 64-bit sums keep room) */
        for (i = 0; i < n; i++) {
            uint32_t bias = l < LAYERS && ((i >= kern[l] * 9u && i < kern[l] * 9u + 3u) || i >= kern[l] * 9u + 15u);
            wq[at + i] = fix(wbuf.u[at + i], bias ? Q : (int32_t)sh[l]);
        }
        at += n;
    }
    for (i = 0; i < CH; i++)
        wq[i] = fix(wbuf.u[i], Q);              /* (the rechannel: unused, the audio uses the floats) */
}

int nam_rx_end(uint32_t count)
{
    if (rx_bad || count != NAM_WEIGHTS || w_state != W_LOADING) {
        w_state = W_NONE;                       /* half a model is no model: the signal passes */
        return 0;
    }
    to_fixed();
    __asm__ volatile("" ::: "memory");
    w_state = W_NEW;
    loaded = 1;
    return 1;
}

/* ---- the audio ---- */

static void reset_history(void)
{
    uint32_t l, at = 0, i;
    for (l = 0; l < LAYERS; l++) {
        h_base[l] = &hist[at * CH];
        h_size[l] = (uint16_t)((kern[l] - 1u) * dil[l] + SUB);
        h_wp[l] = 0;
        at += h_size[l];
    }
    for (i = 0; i < HIST_COLS * CH; i++)
        hist[i] = 0;
    for (i = 0; i < (HEAD_K - 1 + SUB) * CH; i++)
        head_hist[i] = 0;
    fade = 0.0f;
}

void nam_attach(float *mem)
{
    hist = (int32_t *)mem;
    reset_history();
}

static inline int32_t sat(int64_t v) { return v > 0x7FFFFFFF ? 0x7FFFFFFF : v < -0x7FFFFFFF ? -0x7FFFFFFF : (int32_t)v; }
/* LeakyReLU, slope 0.01 below zero: 0.01 = 42949673 / 2^32 */
static inline int32_t leaky(int32_t a) { return a >= 0 ? a : (int32_t)(((int64_t)a * 42949673) >> 32); }

/* after the convolution (sums at 2^(Q + s), rounding already in them): LeakyReLU, into the head's sum, and the
 * layer's 1x1 back into its input */
static inline __attribute__((always_inline)) void post(uint32_t f, int64_t z0, int64_t z1, int64_t z2, int first,
                                                       int last, int32_t *hh, const int32_t *lw, const int32_t *lb,
                                                       uint32_t s, const uint32_t S)
{
    const int32_t a0 = leaky(sat(z0 >> s)), a1 = leaky(sat(z1 >> s)), a2 = leaky(sat(z2 >> s));
    int32_t *h = &hh[f * 3u];
    const int64_t hr = (int64_t)1 << (Q - QH - 1);   /* (to the head's scale, rounded) */
    const int32_t c0 = (int32_t)((a0 + hr) >> (Q - QH)), c1 = (int32_t)((a1 + hr) >> (Q - QH)),
                  c2 = (int32_t)((a2 + hr) >> (Q - QH));
    if (first) {
        h[0] = c0; h[1] = c1; h[2] = c2;
    } else {
        h[0] = sat((int64_t)h[0] + c0); h[1] = sat((int64_t)h[1] + c1); h[2] = sat((int64_t)h[2] + c2);
    }
    if (!last) {
        int32_t *li = &LIN(S)[f * 3u];
        const int64_t one = (int64_t)1 << s, r = one >> 1;
        int64_t u0 = lb[0] * one + r, u1 = lb[1] * one + r, u2 = lb[2] * one + r;
        u0 += (int64_t)lw[0] * a0; u1 += (int64_t)lw[1] * a0; u2 += (int64_t)lw[2] * a0;
        u0 += (int64_t)lw[3] * a1; u1 += (int64_t)lw[4] * a1; u2 += (int64_t)lw[5] * a1;
        u0 += (int64_t)lw[6] * a2; u1 += (int64_t)lw[7] * a2; u2 += (int64_t)lw[8] * a2;
        li[0] = sat((int64_t)li[0] + (u0 >> s));
        li[1] = sat((int64_t)li[1] + (u1 >> s));
        li[2] = sat((int64_t)li[2] + (u2 >> s));
    }
}

/* one layer over nf frames; K is a constant at each call */
static inline __attribute__((always_inline)) void layer_k(const int32_t *w, uint32_t l, uint32_t nf, int first,
                                                          int last, const uint32_t K, const uint32_t S)
{
    const uint32_t D = dil[l], size = h_size[l], s = sh[l];
    int32_t *h = h_base[l];
    const int32_t *cb = w + K * 9u, *mw = cb + 3, *lw = mw + 3, *lb = lw + 9;
    int32_t *hh = HH(S), *lin = LIN(S);
    const int32_t *cond = COND(S);
    uint32_t wp = h_wp[l], k, f, start[15];
    const int64_t one = (int64_t)1 << s, r = one >> 1;   /* (r: rounding, once per output) */
    const int64_t b0 = cb[0] * one + r, b1 = cb[1] * one + r, b2 = cb[2] * one + r;

    for (f = 0; f < nf; f++) {                  /* the block's input into the ring */
        uint32_t c = wp + f >= size ? wp + f - size : wp + f;
        h[c * 3u] = lin[f * 3u];
        h[c * 3u + 1u] = lin[f * 3u + 1u];
        h[c * 3u + 2u] = lin[f * 3u + 2u];
    }
    wp += nf;
    if (wp >= size) wp -= size;
    h_wp[l] = (uint16_t)wp;
    for (k = 0; k < K; k++) {                   /* each tap's first column */
        uint32_t back = (K - 1u - k) * D + nf;
        start[k] = wp >= back ? wp - back : wp + size - back;
    }

    /* frames in runs where no tap's read wraps around the ring: inside a run each tap reads straight on */
    f = 0;
    while (f < nf) {
        const int32_t *p[15];
        uint32_t end = nf, fr;
        for (k = 0; k < K; k++) {
            uint32_t c = start[k] + f;
            if (c >= size) c -= size;
            if (size - c < end - f) end = f + (size - c);   /* this tap wraps at frame f + (size - c) */
            p[k] = &h[c * 3u];
        }
        for (fr = f; fr < end; fr++) {
            const int32_t x = cond[fr];
            int64_t z0 = b0 + (int64_t)mw[0] * x, z1 = b1 + (int64_t)mw[1] * x, z2 = b2 + (int64_t)mw[2] * x;
            const int32_t *wk = w;
            const uint32_t o = (fr - f) * 3u;
            for (k = 0; k < K; k++, wk += 9) {
                const int32_t *sp = p[k] + o;
                const int32_t s0 = sp[0], s1 = sp[1], s2 = sp[2];
                z0 += (int64_t)wk[0] * s0; z1 += (int64_t)wk[1] * s0; z2 += (int64_t)wk[2] * s0;
                z0 += (int64_t)wk[3] * s1; z1 += (int64_t)wk[4] * s1; z2 += (int64_t)wk[5] * s1;
                z0 += (int64_t)wk[6] * s2; z1 += (int64_t)wk[7] * s2; z2 += (int64_t)wk[8] * s2;
            }
            post(fr, z0, z1, z2, first, last, hh, lw, lb, s, S);
        }
        f = end;
    }
}

#define LAYER_FNS(S)                                                                                            \
    static void layer6_first_##S(const int32_t *w, uint32_t nf) { layer_k(w, 0, nf, 1, 0, 6u, S); }              \
    static void layer6_##S(const int32_t *w, uint32_t l, uint32_t nf) { layer_k(w, l, nf, 0, 0, 6u, S); }        \
    static void layer6_last_##S(const int32_t *w, uint32_t l, uint32_t nf) { layer_k(w, l, nf, 0, 1, 6u, S); }   \
    static void layer15_##S(const int32_t *w, uint32_t l, uint32_t nf) { layer_k(w, l, nf, 0, 0, 15u, S); }
LAYER_FNS(0)
LAYER_FNS(1)

static void layers(uint32_t S, uint32_t from, uint32_t to, uint32_t nf)
{
    uint32_t l;
    for (l = from; l < to; l++) {
        const int32_t *lw = wq + w_at[l];
        if (S) {
            if (l == 0) layer6_first_1(lw, nf);
            else if (l == LAYERS - 1u) layer6_last_1(lw, l, nf);
            else if (kern[l] == 15u) layer15_1(lw, l, nf);
            else layer6_1(lw, l, nf);
        } else {
            if (l == 0) layer6_first_0(lw, nf);
            else if (l == LAYERS - 1u) layer6_last_0(lw, l, nf);
            else if (kern[l] == 15u) layer15_0(lw, l, nf);
            else layer6_0(lw, l, nf);
        }
    }
}

static inline int32_t to_q(float v)             /* float -> Q20, saturated */
{
    v *= (float)(1 << Q);
    return v >= 2147483520.0f ? 0x7FFFFFFF : v <= -2147483520.0f ? -0x7FFFFFFF : (int32_t)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

/* the first half: the sub-block's input, layers 0..SPLIT-1 (on either core) */
static void stage_a(uint32_t S, const float *w, const float *x, uint32_t nf, float in_gain)
{
    int32_t *cond = COND(S), *lin = LIN(S);
    uint32_t f;
    for (f = 0; f < nf; f++) {
        float v = x[f] * in_gain;
        cond[f] = to_q(v);
        lin[f * 3u] = to_q(w[0] * v);
        lin[f * 3u + 1u] = to_q(w[1] * v);
        lin[f * 3u + 2u] = to_q(w[2] * v);
    }
    layers(S, 0, SPLIT, nf);
}

/* the second half: layers SPLIT..22, then the head over its last 16 columns, into x (this core) */
static void stage_b(uint32_t S, const float *w, float *x, uint32_t nf, float out)
{
    const int32_t *hs = HH(S), *hw0 = wq + w_at[LAYERS];
    const uint32_t s = sh[LAYERS], at = w_at[LAYERS];
    const int64_t r = (int64_t)1 << (s - 1u);
    uint32_t f, k;
    float hb;
    layers(S, SPLIT, LAYERS, nf);
    for (f = 0; f < nf * CH; f++)
        head_hist[(HEAD_K - 1u) * CH + f] = hs[f];
    hb = w[at + HEAD_K * CH];
    out *= w[at + HEAD_K * CH + 1u];            /* the head scale */
    for (f = 0; f < nf; f++) {
        const int32_t *hw = hw0, *sp = &head_hist[f * CH];
        int64_t y = r;
        for (k = 0; k < HEAD_K * CH; k++)
            y += (int64_t)hw[k] * sp[k];
        if (fade < 1.0f) fade += 1.0f / 8192.0f;   /* 0.19 s */
        x[f] = ((float)sat(y >> s) * (1.0f / (float)(1 << QH)) + hb) * out * fade;
    }
    for (f = 0; f < (HEAD_K - 1u) * CH; f++)       /* keep the last 15 columns for the next pass */
        head_hist[f] = head_hist[nf * CH + f];
}

/* the second core's job: a first half */
static struct a_job { uint32_t S, nf; const float *w, *x; float gain; } a_job;
static void a_job_run(uint32_t arg)
{
    const struct a_job *j = (const struct a_job *)(uintptr_t)arg;
    stage_a(j->S, j->w, j->x, j->nf, j->gain);
}
static uint8_t use_cpu1, cpu1_state;
void nam_cpu1(int on) { use_cpu1 = (uint8_t)on; }
int nam_cpu1_state(void) { return cpu1_state; }

void nam_process(float *x, uint32_t frames, float in_gain, float out_gain)
{
    uint32_t n;
    uint8_t st = w_state;
    if (st == W_NONE)
        return;                                 /* no model: the signal passes */
    if (st == W_LOADING) {
        for (n = 0; n < frames; n++)
            x[n] = 0.0f;
        return;
    }
    if (st == W_NEW) {                          /* a new model: start from silence */
        reset_history();
        w_state = W_RUN;
    }
    if (!use_cpu1) {
        cpu1_state = 0;
        for (n = 0; n < frames; n += SUB) {     /* each sub-block: both halves here */
            uint32_t nf = frames - n > SUB ? SUB : frames - n;
            stage_a(0, wbuf.f, x + n, nf, in_gain);
            stage_b(0, wbuf.f, x + n, nf, out_gain);
        }
        return;
    }
    /* two cores, a pipeline: at step t the second core runs the first half of sub-block t while this one runs the
     * second half of sub-block t - 1 (they touch different layers' rings and different slots). The same arithmetic
     * in the same order as on one core: the same output, bit for bit. */
    {
        uint32_t t, m = (frames + SUB - 1u) / SUB;
        for (t = 0; t <= m; t++) {
            int handed = 0;
            uint16_t wp_keep[SPLIT];
            if (t < m) {
                uint32_t l;
                for (l = 0; l < SPLIT; l++)     /* (a job cut off part way is run again from here) */
                    wp_keep[l] = h_wp[l];
                a_job = (struct a_job){t & 1u, frames - t * SUB > SUB ? SUB : frames - t * SUB, wbuf.f, x + t * SUB,
                                       in_gain};
                handed = nam_hw_run(a_job_run, (uint32_t)(uintptr_t)&a_job);
            }
            if (t > 0u) {
                uint32_t b = t - 1u;
                stage_b(b & 1u, wbuf.f, x + b * SUB, frames - b * SUB > SUB ? SUB : frames - b * SUB, out_gain);
            }
            if (t < m) {
                int done = handed && nam_hw_wait() == 0;
                if (!done) {                    /* not handed, or the second core retired (maybe part way): here.
                                                 * Each layer rewrites the same new columns from the same input, so
                                                 * with its write point back it gives the same result */
                    uint32_t l;
                    for (l = 0; l < SPLIT; l++)
                        h_wp[l] = wp_keep[l];
                    a_job_run((uint32_t)(uintptr_t)&a_job);
                }
                cpu1_state = done ? 1u : 2u;
            }
        }
    }
}
