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
 * Cost, for the Tank-G's pi32v2 (floats live in the 16 general registers, no fused multiply-add): each frame keeps
 * its three sums in registers through all of a layer's taps; the frames go in runs where no tap's read wraps the
 * ring, so a tap's read is a pointer and an offset. No partial sums go back to memory and nothing spills in the
 * tap loop (checked in the compiler's output: two frames at a time, sharing the weight loads, spilled and was
 * slower). The work goes in sub-blocks of 32 frames, so each layer's history ring needs only lookback + 32
 * columns. */
#include "fx_nam.h"
#ifdef __PI32V2__
#include "fx_nam_conv.h"
#endif
#include <stdint.h>

#define CH 3
#define LAYERS 23
#define HEAD_K 16
#define SUB 32u                                 /* frames per pass */

static const uint8_t kern[LAYERS] = {6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 15, 15, 6, 6, 6, 6, 6, 6, 6};
static const uint16_t dil[LAYERS] = {1, 3, 7, 17, 41, 101, 239, 1, 3, 7, 17, 41, 101, 239, 1, 13, 1, 3, 7, 17, 41,
                                     101, 239};
/* ring sizes, (K - 1) * dilation + SUB, in columns of 3 floats: 7067 columns, 83 KB */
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

static float *hist;                             /* HIST_COLS * CH floats of the chain's shared memory (nam_attach) */
static float *h_base[LAYERS];
static uint16_t h_size[LAYERS], h_wp[LAYERS];
static float head_hist[(HEAD_K - 1 + SUB) * CH];
/* a sub-block between the two halves of the model (SPLIT): its input, the layers' running input and the head's
 * sum; two of them, so the second core can run the first half of one while this core runs the second half of the
 * one before (nam_process) */
static float lin0[SUB * CH], cond0[SUB], hh0[SUB * CH];
static float lin1[SUB * CH], cond1[SUB], hh1[SUB * CH];
#define LIN(S) ((S) ? lin1 : lin0)
#define COND(S) ((S) ? cond1 : cond0)
#define HH(S) ((S) ? hh1 : hh0)
#define SPLIT 13u                               /* layers 0..12 | 13..22 and the head: about 820 | 830 MACs a frame */
/* two cores: the sub-block whose second half is still to do (its frames; 0: none), its slot, and the output waiting,
 * which starts as SUB samples of silence: the two-core pipeline's latency */
static float obuf[128u + SUB];
static uint32_t o_n, pend_nf, pend_S;
static float fade;                              /* fades in after a new model (its history starts empty) */

int nam_loaded(void) { return loaded; }
const uint32_t nam_bytes = HIST_COLS * CH * sizeof(float);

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

int nam_rx_end(uint32_t count)
{
    if (rx_bad || count != NAM_WEIGHTS || w_state != W_LOADING) {
        w_state = W_NONE;                       /* half a model is no model: the signal passes */
        return 0;
    }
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
        hist[i] = 0.0f;
    for (i = 0; i < (HEAD_K - 1 + SUB) * CH; i++)
        head_hist[i] = 0.0f;
    for (i = 0; i < SUB; i++)
        obuf[i] = 0.0f;
    o_n = SUB;
    pend_nf = pend_S = 0;
    fade = 0.0f;
}

void nam_attach(float *mem)
{
    hist = mem;
    reset_history();
}

/* after the convolution: LeakyReLU, into the head's sum, and the layer's 1x1 back into its input */
static inline __attribute__((always_inline)) void post(uint32_t f, float a0, float a1, float a2, int first, int last,
                                                       float *hh, const float *lw, const float *lb, const uint32_t S)
{
    a0 = a0 >= 0.0f ? a0 : 0.01f * a0;
    a1 = a1 >= 0.0f ? a1 : 0.01f * a1;
    a2 = a2 >= 0.0f ? a2 : 0.01f * a2;
    if (first) {
        hh[f * 3u] = a0; hh[f * 3u + 1u] = a1; hh[f * 3u + 2u] = a2;
    } else {
        hh[f * 3u] += a0; hh[f * 3u + 1u] += a1; hh[f * 3u + 2u] += a2;
    }
    if (!last) {
        float *li = &LIN(S)[f * 3u];
        li[0] += lb[0] + lw[0] * a0 + lw[3] * a1 + lw[6] * a2;
        li[1] += lb[1] + lw[1] * a0 + lw[4] * a1 + lw[7] * a2;
        li[2] += lb[2] + lw[2] * a0 + lw[5] * a1 + lw[8] * a2;
    }
}

#ifndef NAM_FAST
#define NAM_FAST 1
#endif
/* one layer over nf frames; K is a constant at each call */
static inline __attribute__((always_inline)) void layer_k(const float *w, uint32_t l, uint32_t nf, int first, int last,
                                                          const uint32_t K, const uint32_t S)
{
    const uint32_t D = dil[l], size = h_size[l];
    float *h = h_base[l];
    const float *cb = w + K * 9u, *mw = cb + 3, *lw = mw + 3, *lb = lw + 9;
    float *hh = HH(S), *lin = LIN(S);
    const float *cond = COND(S);
    uint32_t wp = h_wp[l], k, f, start[15];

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
        const float *p[15];
        uint32_t end = nf, fr;
        for (k = 0; k < K; k++) {
            uint32_t c = start[k] + f;
            if (c >= size) c -= size;
            if (size - c < end - f) end = f + (size - c);   /* this tap wraps at frame f + (size - c) */
            p[k] = &h[c * 3u];
        }
        fr = f;
#ifdef __PI32V2__
        for (; NAM_FAST && fr + 2u <= end; fr += 2u) {      /* two frames at a time; an odd one goes below */
            const float x0 = cond[fr], x1 = cond[fr + 1u];
            float z[6] = {cb[0] + mw[0] * x0, cb[1] + mw[1] * x0, cb[2] + mw[2] * x0,
                          cb[0] + mw[0] * x1, cb[1] + mw[1] * x1, cb[2] + mw[2] * x1};
            if (K == 6u) nam_conv6(w, z, p); else nam_conv15(w, z, p);
            for (k = 0; k < K; k++) p[k] += 6;
            post(fr, z[0], z[1], z[2], first, last, hh, lw, lb, S);
            post(fr + 1u, z[3], z[4], z[5], first, last, hh, lw, lb, S);
        }
#endif
        for (k = 0; k < K; k++) p[k] -= (fr - f) * 3u;
        for (; fr < end; fr++) {
            const float x = cond[fr];
            float a0 = cb[0] + mw[0] * x, a1 = cb[1] + mw[1] * x, a2 = cb[2] + mw[2] * x;
            const float *wk = w;
            const uint32_t o = (fr - f) * 3u;
            for (k = 0; k < K; k++, wk += 9) {
                const float *sp = p[k] + o;
                const float s0 = sp[0], s1 = sp[1], s2 = sp[2];
                a0 += wk[0] * s0; a1 += wk[1] * s0; a2 += wk[2] * s0;
                a0 += wk[3] * s1; a1 += wk[4] * s1; a2 += wk[5] * s1;
                a0 += wk[6] * s2; a1 += wk[7] * s2; a2 += wk[8] * s2;
            }
            post(fr, a0, a1, a2, first, last, hh, lw, lb, S);
        }
        f = end;
    }
}

#define LAYER_FNS(S)                                                                                            \
    static void layer6_first_##S(const float *w, uint32_t nf) { layer_k(w, 0, nf, 1, 0, 6u, S); }                \
    static void layer6_##S(const float *w, uint32_t l, uint32_t nf) { layer_k(w, l, nf, 0, 0, 6u, S); }          \
    static void layer6_last_##S(const float *w, uint32_t l, uint32_t nf) { layer_k(w, l, nf, 0, 1, 6u, S); }     \
    static void layer15_##S(const float *w, uint32_t l, uint32_t nf) { layer_k(w, l, nf, 0, 0, 15u, S); }
LAYER_FNS(0)
LAYER_FNS(1)

static uint32_t w_at[LAYERS + 1u];              /* each layer's first weight; [LAYERS]: the head's */

static void layers(uint32_t S, const float *w, uint32_t from, uint32_t to, uint32_t nf)
{
    uint32_t l;
    for (l = from; l < to; l++) {
        const float *lw = w + w_at[l];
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

/* the first half: the sub-block's input, layers 0..SPLIT-1 (on either core) */
static void stage_a(uint32_t S, const float *w, const float *x, uint32_t nf, float in_gain)
{
    float *cond = COND(S), *lin = LIN(S);
    uint32_t f;
    for (f = 0; f < nf; f++) {
        float v = x[f] * in_gain;
        cond[f] = v;
        lin[f * 3u] = w[0] * v;
        lin[f * 3u + 1u] = w[1] * v;
        lin[f * 3u + 2u] = w[2] * v;
    }
    layers(S, w, 0, SPLIT, nf);
}

/* the second half: layers SPLIT..22, then the head over its last 16 columns, into x (this core) */
static void stage_b(uint32_t S, const float *w, float *x, uint32_t nf, float out)
{
    const float *hs = HH(S);
    uint32_t f, k, at = w_at[LAYERS];
    float hb;
    layers(S, w, SPLIT, LAYERS, nf);
    for (f = 0; f < nf * CH; f++)
        head_hist[(HEAD_K - 1u) * CH + f] = hs[f];
    hb = w[at + HEAD_K * CH];
    out *= w[at + HEAD_K * CH + 1u];            /* the head scale */
    for (f = 0; f < nf; f++) {
        const float *hw = w + at, *s = &head_hist[f * CH];
        float y0 = hb, y1 = 0.0f;               /* (two sums: shorter dependency chains) */
        for (k = 0; k < HEAD_K; k += 2u, hw += 6, s += 6) {
            y0 += hw[0] * s[0] + hw[1] * s[1] + hw[2] * s[2];
            y1 += hw[3] * s[3] + hw[4] * s[4] + hw[5] * s[5];
        }
        if (fade < 1.0f) fade += 1.0f / 8192.0f;   /* 0.19 s */
        x[f] = (y0 + y1) * out * fade;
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
static uint8_t use_cpu1, two, cpu1_state;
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
    if (!w_at[LAYERS]) {                        /* (once: where each layer's weights start) */
        uint32_t l, at = CH;
        for (l = 0; l < LAYERS; l++) { w_at[l] = at; at += kern[l] * 9u + 18u; }
        w_at[LAYERS] = at;
    }
    if (use_cpu1 != two) {                      /* one core <-> two: the pipeline starts empty */
        two = use_cpu1;
        reset_history();
    }
    if (!two) {
        cpu1_state = 0;
        for (n = 0; n < frames; n += SUB) {     /* each sub-block: both halves here */
            uint32_t nf = frames - n > SUB ? SUB : frames - n;
            stage_a(0, wbuf.f, x + n, nf, in_gain);
            stage_b(0, wbuf.f, x + n, nf, out_gain);
        }
        return;
    }
    /* two cores, a pipeline: while the second core runs the first half of a sub-block, this one runs the second half
     * of the one before (they touch different layers' rings and different slots). The last sub-block's second half
     * waits for the next call, so no step has a core idle; the output comes SUB samples later (0.7 ms). The same
     * arithmetic in the same order as on one core: the same output, bit for bit. frames <= 128. */
    for (n = 0; n < frames; n += SUB) {
        uint32_t l, S = pend_S ^ 1u;
        uint16_t wp_keep[SPLIT];
        int done;
        for (l = 0; l < SPLIT; l++)             /* (a job cut off part way is run again from here) */
            wp_keep[l] = h_wp[l];
        a_job = (struct a_job){S, frames - n > SUB ? SUB : frames - n, wbuf.f, x + n, in_gain};
        done = nam_hw_run(a_job_run, (uint32_t)(uintptr_t)&a_job);
        if (pend_nf) {
            stage_b(pend_S, wbuf.f, obuf + o_n, pend_nf, out_gain);
            o_n += pend_nf;
        }
        done = done && nam_hw_wait() == 0;
        if (!done) {                            /* not handed, or the second core retired (maybe part way): here.
                                                 * Each layer rewrites the same new columns from the same input, so
                                                 * with its write point back it gives the same result */
            for (l = 0; l < SPLIT; l++)
                h_wp[l] = wp_keep[l];
            a_job_run((uint32_t)(uintptr_t)&a_job);
        }
        cpu1_state = done ? 1u : 2u;
        pend_S = S;
        pend_nf = a_job.nf;
    }
    for (n = 0; n < frames; n++)
        x[n] = obuf[n];
    o_n -= frames;                              /* what is left: SUB - pend_nf samples */
    for (n = 0; n < o_n; n++)
        obuf[n] = obuf[n + frames];
}
