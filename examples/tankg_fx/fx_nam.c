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
 * Everything between the block's input and the head is in integers, because of what the Tank-G's pi32v2 does per cycle
 * (360 MHz): a float add or multiply takes two; a 64-bit multiply-add, two; two 16-bit multiply-adds in one instruction,
 * one; a load of a word, two. So the convolutions (nine tenths of the multiplies) are in 16 bits, one instruction doing a
 * weight for two frames, and the rest in 32 with 64-bit products. The work goes in sub-blocks of 32 frames. */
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
/* each layer's ring: (K - 1) * dilation + SUB columns of 3 words, then its first SUB columns again, so that no read of a
 * sub-block wraps. In all 7803 columns, 91 KB */
#define HIST_COLS 7803u

/* one set of weights: while a new model arrives the block is silent (it starts from an empty history anyway) */
static union { uint32_t u[NAM_WEIGHTS]; float f[NAM_WEIGHTS]; } wbuf __attribute__((section(".bss.ram2")));
#define W_NONE 0u                               /* no model: the signal passes */
#define W_LOADING 1u                            /* weights being written: the block outputs silence */
#define W_NEW 2u                                /* a model is complete: the audio starts it from silence */
#define W_RUN 3u
static volatile uint8_t w_state = W_NONE;
static volatile uint8_t loaded;
static uint8_t rx_bad;

static uint32_t *hist;                          /* HIST_COLS * CH words of the chain's shared memory (nam_attach) */
static uint32_t *h_base[LAYERS];
static uint16_t h_size[LAYERS], h_wp[LAYERS];
static int32_t head_hist[(HEAD_K - 1 + SUB) * CH];
static int32_t head_k[HEAD_K * CH], in_k[CH];  /* the head's weights, the input's (prepare) */
static float head_scale;                        /* 1 / (the head weights' scale and its sums') */
/* a sub-block on its way through the layers: per frame, the layers' running input (3, x sl), the block's input (x SC)
 * and the head's sum (3, x sz). Two of them, so the second core can run the first half of one while this core runs the
 * second half of the one before (nam_process) */
static int32_t rec0[SUB * 7u], rec1[SUB * 7u];
#define REC(S) ((S) ? rec1 : rec0)
#define SPLIT 13u                               /* layers 0..12 | 13..22 and the head: about 820 | 830 MACs a frame */
/* two cores: the sub-block whose second half is still to do (its frames; 0: none), its slot, and the output waiting,
 * which starts as SUB samples of silence: the two-core pipeline's latency */
static float obuf[NAM_FRAMES + SUB] __attribute__((section(".bss.ram3")));
static uint32_t o_n, pend_nf, pend_S;
static float fade;                              /* fades in after a new model (its history starts empty) */
/* no clicks: nam_quiet(1) fades the output out over 512 samples (quiet_ack once silent); a load waits for it, so the
 * old model fades instead of stopping; nam_restart() starts the history over (a stale one would click) */
static volatile uint8_t quiet_req, quiet_ack, restart_req;
static float q_gain = 1.0f;
void nam_quiet(int on) { quiet_req = (uint8_t)(on != 0); if (!on) quiet_ack = 0; }
int nam_is_quiet(void) { return quiet_ack; }
void nam_restart(void) { restart_req = 1; }
int nam_loading(void) { return w_state == W_LOADING; }

/* The convolutions' numbers: weights scaled by a power of two per layer, so that a sum can not overflow 32 bits; inputs
 * by one that starts high and halves when a sample does not fit (h_scale), with the rounding error carried to the next
 * sample. Compared with the float model on seven captures, the error stays under what noise of -87 dBFS at the input
 * makes. */
#define W16_WORDS 703                            /* two weights a word, each layer from a new one: (9 K + 1) / 2 */
#define LAYER_WORDS(l) ((kern[l] * 9u + 1u) / 2u)
#define KN 20                                   /* a layer's constants: 0 layer1x1 [out][in], 9 mixin, 12 sums -> sz,
                                                 * 13 the leak, 14 biases (each twice: the two frames of a pair) */
#ifdef __PI32V2__                               /* in the code's RAM, where there is room for it */
#define STR_(x) #x
#define STR(x) STR_(x)
extern uint32_t w16[];                          /* w1:w0 w3:w2... */
extern int32_t kc[][KN];
__asm__(".section .ram_text,\"ax\",@progbits\n.align 8\nw16:\n.space " STR(W16_WORDS) " * 4\n.align 8\nkc:\n.space " STR(LAYERS) " * " STR(KN) " * 4\n.text\n");
#else
static uint32_t w16[W16_WORDS];
static int32_t kc[LAYERS][KN];
#endif
static float w16_scale[LAYERS], h_scale[LAYERS];
static volatile uint8_t rescaling[LAYERS];
static uint8_t h_full[LAYERS];                  /* its ring has gone round since reset_history */

/* the scales, per half: a layer's output, and the running input (an eighth: so a layer1x1 weight can be up to 4). The
 * second half's numbers are larger, and its sums' scales smaller */
static const float sz[2] = {524288.0f, 262144.0f}, sl[2] = {65536.0f, 32768.0f};
#define HALF_SHIFT 1                            /* from the first's to the second's */
#define SC 33554432.0f                          /* 2^25: the block's input */
#define HALF(l) ((l) >= SPLIT)

int nam_loaded(void) { return loaded; }
const uint32_t nam_bytes = HIST_COLS * CH * sizeof(uint32_t);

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
extern uint32_t fx_ticks(void);
void nam_rx_begin(void)
{
    uint32_t t0 = fx_ticks();
    nam_quiet(1);                               /* the old model fades out first (at most 30 ms: it may not be running) */
    while (w_state == W_RUN && !quiet_ack && fx_ticks() - t0 < 720000u)
        ;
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
    nam_quiet(0);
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
        h_scale[l] = sl[HALF(l)] < 32768.0f ? sl[HALF(l)] : 32768.0f;
        rescaling[l] = h_full[l] = 0;
        at += h_size[l] + SUB;
    }
    for (i = 0; i < HIST_COLS * CH; i++)
        hist[i] = 0;
    for (i = 0; i < (HEAD_K - 1 + SUB) * CH; i++)
        head_hist[i] = 0;
    for (i = 0; i < SUB; i++)
        obuf[i] = 0.0f;
    o_n = SUB;
    pend_nf = pend_S = 0;
    fade = 0.0f;
}

static uint8_t clean;                           /* the history is as reset_history leaves it: nothing to do again */
void nam_attach(float *mem)
{
    hist = (uint32_t *)mem;
    reset_history();
    clean = 1;
}

#define NOINLINE __attribute__((noinline))       /* (inlined, its copies only take room in the code cache) */

static uint32_t w_at[LAYERS + 1u];              /* each layer's first weight; [LAYERS]: the head's */

/* a float in +-2^22 rounded to an integer: the low bits of this sum */
static inline __attribute__((always_inline)) uint32_t round_bits(float v)
{
    union { float f; uint32_t u; } b = {v + 12582912.0f};
    return b.u;                                 /* 0x4B400000 + the integer */
}

static float kc_scale[LAYERS];                  /* the h_scale they are for (0: none) */
/* The layer1x1 biases are left out of the running input and added, through the convolution, to the later layers'
 * biases: they are constants. What is left out of each layer's input: */
static float lin_bias[LAYERS][CH];
static int32_t fix(float v)                     /* (saturated) */
{
    return v >= 2147483520.0f ? 2147483520 : v <= -2147483520.0f ? -2147483520 : (int32_t)(v + (v < 0.0f ? -0.5f : 0.5f));
}

/* a new model's weights: the convolutions' in 16 bits; the head's in 27, so that 48 products by 32 bits fit in 64 */
static void prepare(const float *w)
{
    const float *hw = w + w_at[LAYERS];
    float hs = 67108864.0f, ht = 0.0f;
    uint32_t l, k, i, o, n = 0;
    for (i = 0; i < CH; i++) in_k[i] = fix(w[i] * (sl[0] / SC * 4294967296.0f));
    for (i = 0; i < HEAD_K * CH; i++) {
        float a = hw[i] < 0.0f ? -hw[i] : hw[i];
        if (a > ht) ht = a;
    }
    while (hs > 1.0f / 1048576.0f && ht * hs > 67108864.0f) hs *= 0.5f;
    for (i = 0; i < HEAD_K * CH; i++) head_k[i] = fix(hw[i] * hs);
    head_scale = 1.0f / (hs * sz[1]);
    for (l = 0; l < LAYERS; l++) {
        const float *c = w + w_at[l];
        float s = 16384.0f, top = 0.0f, sum = 0.0f;
        kc_scale[l] = 0.0f;
        for (i = 0; i < 3u; i++)                /* (the bias is the last three of the layer before) */
            lin_bias[l][i] = l ? lin_bias[l - 1u][i] + c[(int)i - 3] : 0.0f;
        for (o = 0; o < 3u; o++) {              /* the largest weight, the largest sum of an output's weights */
            float t = 0.0f;
            for (i = o; i < kern[l] * 9u; i += 3u) {
                float a = c[i] < 0.0f ? -c[i] : c[i];
                t += a;
                if (a > top) top = a;
            }
            if (t > sum) sum = t;
        }
        while (s > 1.0f / 1048576.0f && (top * s > 32767.0f || sum * s > 65000.0f))
            s *= 0.5f;
        w16_scale[l] = s;
        for (k = 0; k < kern[l] * 9u; k += 2u)
            w16[n++] = (round_bits(c[k] * s) & 0xFFFFu) | (k + 1u < kern[l] * 9u ? round_bits(c[k + 1u] * s) << 16 : 0u);
    }
}

/* ---- the layers ---- */
static NOINLINE void constants(const float *w, uint32_t l)
{
    const uint32_t K = kern[l];
    const float *cb = w + K * 9u, *mw = cb + 3, *lw = mw + 3, z = sz[HALF(l)];
    const float sum = h_scale[l] * w16_scale[l];    /* a sum's scale */
    int32_t *k = kc[l];
    uint32_t i, o;
    for (o = 0; o < 3u; o++) {
        float b = cb[o];
        for (i = 0; i < K * 3u; i++) b += w[i * 3u + o] * lin_bias[l][i % 3u];
        k[14u + 2u * o] = k[15u + 2u * o] = fix(b * sum);
        k[9u + o] = fix(mw[o] * (z / SC * 4294967296.0f));
        for (i = 0; i < 3u; i++)                /* (the last layer has no layer1x1) */
            k[o * 3u + i] = l == LAYERS - 1u ? 0 : fix(lw[i * 3u + o] * (4294967296.0f / 8.0f));
    }
    k[12] = fix(4294967296.0f * z / sum);
    k[13] = 42949673;                           /* 0.01 * 2^32 */
    kc_scale[l] = h_scale[l];
}

static int32_t log2_of(float v)                 /* (of a power of two) */
{
    union { float f; uint32_t u; } b = {v};
    return (int32_t)(b.u >> 23) - 127;
}

/* a sample does not fit: the whole ring at a smaller scale. Until the ring has gone round once, only what has been
 * written: the rest is zeros. A model that starts settles its scales in its first block, several halvings a layer, and
 * whole rings each time made that block late */
static void shrink_cols(uint32_t *w, const uint32_t *end, uint32_t by)
{
    for (; w != end; w++)                       /* two samples a word */
        *w = ((uint32_t)((int32_t)*w >> by) & 0xFFFF0000u) | ((uint32_t)((int32_t)(*w << 16) >> by) >> 16);
}
static NOINLINE void shrink_ring(uint32_t l, uint32_t by)
{
    uint32_t *const h = h_base[l];
    const uint32_t size = h_size[l], to = h_wp[l] + 1u;
    rescaling[l] = 1;
    __asm__ volatile("" ::: "memory");
    if (h_full[l] || to >= size - 1u)
        shrink_cols(h, h + (size + SUB) * 3u, by);
    else {                                      /* columns 0..wp, and the last one with the copies after it */
        shrink_cols(h, h + (to > SUB ? to : SUB) * 3u, by);
        shrink_cols(h + (size - 1u) * 3u, h + (size + SUB) * 3u, by);
    }
    h_scale[l] *= 1.0f / (float)(1u << by);
    __asm__ volatile("" ::: "memory");
    rescaling[l] = 0;
}

/* (the inner loops are in assembly; the C here is the same, bit for bit, for tests on a computer) */
#ifndef __PI32V2__
/* nf frames of the running input into a ring, 16 bits, from the column before them (little endian: a word's low half is
 * its frame, the high half the next one). Each sample's rounding error is added to the next. Over 16 bits: one did not
 * fit */
static uint32_t ring_c(int16_t *p, const int32_t *rec, uint32_t nf, uint32_t sh)
{
    const int32_t mask = (int32_t)((1u << sh) - 1u);
    int32_t e[3] = {mask >> 1, mask >> 1, mask >> 1};
    uint32_t over = 0, i;
    for (; nf; nf--, rec += 7, p += 6)
        for (i = 0; i < 3u; i++) {
            int32_t n;
            e[i] += rec[i];
            n = e[i] >> sh;
            e[i] &= mask;
            p[i * 2u + 1u] = p[i * 2u + 6u] = (int16_t)n;
            over |= (uint32_t)(n + 32768);
        }
    return over;
}
#define nam_ring ring_c
#endif

/* the running input into a layer's ring, 16 bits: each word a frame (low half) and the next (high half) */
static inline void copy3(uint32_t *to, const uint32_t *from) { to[0] = from[0]; to[1] = from[1]; to[2] = from[2]; }
static NOINLINE void ring_write(uint32_t l, uint32_t nf, int32_t *rec)
{
    const uint32_t size = h_size[l], first = (h_wp[l] ? h_wp[l] : size) - 1u;
    uint32_t *const h = h_base[l];
    for (;;) {
        const uint32_t sh = (uint32_t)(log2_of(sl[HALF(l)]) - log2_of(h_scale[l]));
        uint32_t f;
        if (!(nam_ring((int16_t *)&h[first * 3u], rec, nf, sh) >> 16))
            break;
        {
            uint32_t by = 0, room = 0, i;       /* halvings to fit, and how many kc[12] has room for */
            float sum = h_scale[l] * w16_scale[l];
            int32_t top = (int32_t)(32767u << sh);
            for (f = 0; f < nf * 7u; f += 7u)
                for (i = 0; i < 3u; i++)
                    while (by < 16u && (rec[f + i] >> by > top || rec[f + i] >> by < -top)) by++;
            while (room < by && sum >= sz[HALF(l)] * 8.0f) { room++; sum *= 0.5f; }
            if (room < by) {                    /* louder than there is room for: clipped */
                top = (int32_t)(32767u << (sh + room));
                for (f = 0; f < nf * 7u; f += 7u)
                    for (i = 0; i < 3u; i++)
                        rec[f + i] = rec[f + i] > top ? top : rec[f + i] < -top ? -top : rec[f + i];
            }
            if (room) shrink_ring(l, room);
        }
    }
    {                                           /* what is in the first SUB columns or their copy: into the other */
        uint32_t c, end = first + nf + 1u;
        for (c = first; c < end && c < SUB; c++) copy3(&h[(c + size) * 3u], &h[c * 3u]);
        for (c = c < size ? size : c; c < end; c++) copy3(&h[(c - size) * 3u], &h[c * 3u]);
    }
}

/* pairs of frames, from rec to end; taps[k]: tap k's first column. */
struct pairs { const uint32_t *w; const uint32_t **taps; int32_t *rec; const int32_t *k; int32_t *end; };
#ifndef __PI32V2__
static void pairs_c(struct pairs *j, uint32_t K)
{
    for (; j->rec != j->end; j->rec += 14) {
        const uint32_t *w = j->w;
        const int32_t *kt = j->k;
        int32_t z[6];
        uint32_t low[2] = {0, 0}, k, i, fr;
        for (i = 0; i < 6u; i++) z[i] = kt[14u + i];
        for (k = 0; k < K; k++) {
            for (i = 0; i < 9u; i++)
                for (fr = 0; fr < 2u; fr++) {   /* (saturated) */
                    int64_t s = (int64_t)z[i % 3u * 2u + fr] + (int16_t)(w[(k * 9u + i) / 2u] >> ((k * 9u + i) % 2u * 16u)) * (int16_t)(j->taps[k][i / 3u] >> (fr * 16u));
                    z[i % 3u * 2u + fr] = s > 2147483647 ? 2147483647 : s < -2147483647 - 1 ? -2147483647 - 1 : (int32_t)s;
                }
            j->taps[k] += 6;
        }
        for (i = 0; i < 6u; i++) {              /* the mixin, LeakyReLU, the head's sum */
            int32_t *r = j->rec + i % 2u * 7u;
            int64_t v = (int64_t)z[i] * kt[12] + (int64_t)r[3] * kt[9u + i / 2u];
            if (v < 0) v = (v >> 32) * kt[13];
            z[i] = (int32_t)(v >> 32);
            r[4u + i / 2u] += z[i];
        }
        for (i = 0; i < 6u; i++) {              /* the layer1x1 (an output's low word goes on in the next) */
            int32_t *r = j->rec + i % 2u * 7u + i / 2u;
            int64_t s = (int64_t)*r * 4294967296 + low[i % 2u];
            for (k = 0; k < 3u; k++) s += (int64_t)z[k * 2u + i % 2u] * kt[i / 2u * 3u + k];
            *r = (int32_t)(s >> 32);
            low[i % 2u] = (uint32_t)s;
        }
    }
}
#define nam_pairs6(j) pairs_c(j, 6u)
#define nam_pairs15(j) pairs_c(j, 15u)
#endif

static void layers(int32_t *rec, const float *w, uint32_t from, uint32_t to, uint32_t nf)
{
    uint32_t l;
    const uint32_t *w16_at = w16;
    for (l = 0; l < from; l++) w16_at += LAYER_WORDS(l);
    for (l = from; l < to; l++) {
        const uint32_t K = kern[l], size = h_size[l];
        const uint32_t *taps[15];
        struct pairs j = {w16_at, taps, rec, kc[l], rec + (nf + 1u) / 2u * 14u};    /* an odd last frame: its pair is scratch */
        uint32_t k, c;
        ring_write(l, nf, rec);
        if (kc_scale[l] != h_scale[l]) constants(w + w_at[l], l);
        c = h_wp[l] + size - (K - 1u) * dil[l]; /* the first tap's column */
        for (k = 0; k < K; k++, c += dil[l]) {
            if (c >= size) c -= size;
            taps[k] = &h_base[l][c * 3u];
        }
        if (h_wp[l] + nf >= size) h_full[l] = 1;
        h_wp[l] = (uint16_t)(h_wp[l] + nf >= size ? h_wp[l] + nf - size : h_wp[l] + nf);
        if (K == 6u) nam_pairs6(&j); else nam_pairs15(&j);
        w16_at += LAYER_WORDS(l);
    }
}

/* the first half: the sub-block's input, layers 0..SPLIT-1 (on either core) */
static void stage_a(uint32_t S, const float *w, const float *x, uint32_t nf, float in_gain)
{
    int32_t *r = REC(S);
    uint32_t f;
    in_gain *= SC;
    for (f = 0; f < nf; f++, r += 7) {
        const int32_t v = fix(x[f] * in_gain);
        const int64_t half = 0x80000000;
        r[0] = (int32_t)(((int64_t)v * in_k[0] + half) >> 32);
        r[1] = (int32_t)(((int64_t)v * in_k[1] + half) >> 32);
        r[2] = (int32_t)(((int64_t)v * in_k[2] + half) >> 32);
        r[3] = v;
        r[4] = r[5] = r[6] = 0;
    }
    layers(REC(S), w, 0, SPLIT, nf);
}

/* the head's convolution: n pairs of frames, s from the first one's oldest column. Two frames at once: sample i is under
 * weight i for the first and weight i - 3 for the second, so each is read once */
#ifndef __PI32V2__
static void head_c(const int32_t *s, const int32_t *k, float *y, uint32_t n)
{
    for (n *= 2u; n; n--, s += CH) {
        int64_t a = 0;
        uint32_t i;
        for (i = 0; i < HEAD_K * CH; i++) a += (int64_t)k[i] * s[i];
        *y++ = (float)(int32_t)(a >> 32) * 4294967296.0f + (float)(int32_t)((uint32_t)a >> 1) * 2.0f;
    }
}
#define nam_head head_c
#endif

/* the second half: layers SPLIT..22, then the head over its last 16 columns, into x (this core) */
static void stage_b(uint32_t S, const float *w, float *x, uint32_t nf, float out)
{
    int32_t *r = REC(S), *h = &head_hist[(HEAD_K - 1u) * CH];
    uint32_t f, k;
    const float hb = w[w_at[LAYERS] + HEAD_K * CH] / head_scale;
    float y[SUB];
    for (f = 0; f < nf * 7u; f += 7u)           /* to the second half's scales */
        for (k = 0; k < 7u; k++)
            if (k != 3u) r[f + k] >>= HALF_SHIFT;
    layers(r, w, SPLIT, LAYERS, nf);
    for (f = 0; f < nf; f++, r += 7, h += 3) {
        h[0] = r[4]; h[1] = r[5]; h[2] = r[6];
    }
    if (nf & 1u) h[0] = h[1] = h[2] = 0;           /* (its pair's second frame is scratch) */
    out *= w[w_at[LAYERS] + HEAD_K * CH + 1u] * head_scale;     /* the head scale */
    nam_head(head_hist, head_k, y, (nf + 1u) / 2u);
    for (f = 0; f < nf && fade < 1.0f; f++) {
        fade += 1.0f / 8192.0f;                    /* 0.19 s */
        x[f] = (y[f] + hb) * out * fade;
    }
    for (; f < nf; f++)
        x[f] = (y[f] + hb) * out;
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
uint32_t nam_late(void) { return two ? SUB : 0u; }

static void run(float *x, uint32_t frames, float in_gain, float out_gain)
{
    uint32_t n, sub;
    uint8_t st = w_state;
    if (st == W_NONE)
        return;                                 /* no model: the signal passes */
    if (st == W_LOADING) {
        for (n = 0; n < frames; n++)
            x[n] = 0.0f;
        return;
    }
    if (!w_at[LAYERS]) {                        /* (once: where each layer's weights start) */
        uint32_t l, at = CH;
        for (l = 0; l < LAYERS; l++) { w_at[l] = at; at += kern[l] * 9u + 18u; }
        w_at[LAYERS] = at;
    }
    /* start from silence: a new model; one core <-> two (the pipeline starts empty); back on. This block is that work
     * alone, silent (what follows fades in anyway): with the layers on top it came late */
    if (st == W_NEW || ((use_cpu1 != two || restart_req) && !clean)) {
        if (st == W_NEW) prepare(wbuf.f);
        reset_history();                        /* (a new model has other scales too, so also when it is clean) */
        clean = 1;
        two = use_cpu1;
        restart_req = 0;
        w_state = W_RUN;
        for (n = 0; n < frames; n++)
            x[n] = 0.0f;
        return;
    }
    two = use_cpu1;
    restart_req = 0;
    clean = 0;
    /* sub-blocks of about the same size: with two cores a short one saves nothing, as it goes at the same time as the
     * whole one before it (at 48 kHz, 139 frames: 5 of 28, not 4 of 32 and one of 11) */
    n = (frames + SUB - 1u) / SUB;
    sub = n ? ((frames + n - 1u) / n + 1u) & ~1u : SUB;                 /* (even: the layers go by pairs) */
    if (!two) {
        cpu1_state = 0;
        for (n = 0; n < frames; n += sub) {     /* each sub-block: both halves here */
            uint32_t nf = frames - n > sub ? sub : frames - n;
            stage_a(0, wbuf.f, x + n, nf, in_gain);
            stage_b(0, wbuf.f, x + n, nf, out_gain);
        }
        return;
    }
    /* two cores, a pipeline: while the second core runs the first half of a sub-block, this one runs the second half
     * of the one before (they touch different layers' rings and different slots). The last sub-block's second half
     * waits for the next call, so no step has a core idle; the output comes SUB samples later (0.7 ms). The same
     * arithmetic in the same order as on one core: the same output, bit for bit. */
    for (n = 0; n < frames; n += sub) {
        uint32_t l, S = pend_S ^ 1u;
        uint16_t wp_keep[SPLIT];
        int done;
        for (l = 0; l < SPLIT; l++)             /* (a job cut off part way is run again from here) */
            wp_keep[l] = h_wp[l];
        a_job = (struct a_job){S, frames - n > sub ? sub : frames - n, wbuf.f, x + n, in_gain};
        done = nam_hw_run(a_job_run, (uint32_t)(uintptr_t)&a_job);
        if (pend_nf) {
            stage_b(pend_S, wbuf.f, obuf + o_n, pend_nf, out_gain);
            o_n += pend_nf;
        }
        done = done && nam_hw_wait() == 0;
        if (!done) {                            /* not handed, or the second core retired (maybe part way): here.
                                                 * Each layer rewrites the same new columns from the same input, so
                                                 * with its write point back it gives the same result */
            for (l = 0; l < SPLIT; l++) {
                h_wp[l] = wp_keep[l];
                if (rescaling[l]) {             /* cut off while halving a ring: half of it is lost, so all of it */
                    uint32_t i;
                    for (i = 0; i < (h_size[l] + SUB) * 3u; i++) h_base[l][i] = 0;
                    rescaling[l] = 0;
                }
            }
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

void nam_process(float *x, uint32_t frames, float in_gain, float out_gain)
{
    uint32_t n;
    run(x, frames, in_gain, out_gain);
    if (!quiet_req) {
        q_gain = 1.0f;
        return;
    }
    for (n = 0; n < frames; n++) {              /* fading out for a load or a change of rate */
        q_gain = q_gain > 1.0f / 512.0f ? q_gain - 1.0f / 512.0f : 0.0f;
        x[n] *= q_gain;
    }
    if (q_gain == 0.0f || w_state != W_RUN)
        quiet_ack = 1;
}
