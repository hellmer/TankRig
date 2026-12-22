/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The cabinet's convolution (see fx_ir.h).
 *
 * The transform: 256 real samples (the block before and this one) as 128 complex points, z[n] = (x[n] - j x[n + 128])
 * e^(-j pi n / 256). Its DFT is x's spectrum halfway between the usual bins, where a real signal has 128 independent
 * values: no DC or Nyquist apart, no split into even and odd. Products there give a circular convolution whose wrap
 * changes sign, and overlap-save throws the wrapped half away. The bins stay in the order the forward transform leaves
 * them (radix 4, 4, 4, 2, decimation in frequency); the inverse takes them so: no reordering.
 *
 * Spectra in 32-bit integers, products summed in 64 (2 cycles each on this chip, a float multiply and add 4), bin by
 * bin over the partitions, so the sums stay in registers. X at 2^20 (up to 8 times full scale), H scaled by the sum of
 * |h|, which no bin of any partition's spectrum passes even added up: the sums cannot overflow. */
#include "fx_ir.h"
#include "fx_ir_tw.h"

#define RAM3 __attribute__((section(".bss.ram3")))
#define X_ONE 1048576.0f                        /* 2^20 */
#define X_TOP 7.9f
#define H_TOP 2145000000.0f                     /* a little under 2^31 */

struct state {
    int32_t x[IR_PART][IR_PARTS][2];            /* the input's spectra, a ring per bin: the newest at `at` */
    int32_t h[IR_PART][IR_PARTS][2];            /* the response's */
    float z[IR_PART * 2u], tw[96u * 2u], half[IR_PART * 2u];   /* the work, the tables in RAM */
    float last[IR_PART];
};
const uint32_t ir_bytes = sizeof(struct state);

static struct state *s;
static uint32_t at, np, quiet;                  /* np: partitions in use; quiet: blocks of silence in a row */
static float open, level, scale;                /* the fade, the gain (gliding), the response's scale */
static uint8_t resting;

volatile uint8_t ir_want = IR_NONE, ir_have = IR_NONE;
static uint8_t rx[IR_PART * 3u] RAM3;           /* a partition on its way from the main loop */
static volatile uint8_t rx_on, rx_full, rx_p;   /* full: 1 partition p, 2 the end: response p is in */
static volatile uint32_t rx_n, rx_sum, rx_gain;

/* ---- the main loop ---- */

#define ORDER() __asm__ volatile("" ::: "memory")
void ir_rx_begin(uint32_t samples, uint32_t sum, uint32_t gain_bits)
{
    ir_have = IR_NONE;
    rx_full = 0;
    rx_n = samples;
    rx_sum = sum;
    rx_gain = gain_bits;
    ORDER();
    rx_on = 1;
}
int ir_rx_on(void) { return rx_on; }
uint8_t *ir_rx_buf(void) { return rx_full ? 0 : rx; }
void ir_rx_part(uint32_t p) { rx_p = (uint8_t)p; ORDER(); rx_full = 1; }
void ir_rx_end(uint32_t id) { rx_p = (uint8_t)id; ORDER(); rx_full = 2; }

/* ---- the transforms, on s->z ---- */

static void forward(float *z)
{
    uint32_t q, b, k, step;
    for (q = 32u, step = 1u; q >= 2u; q >>= 2, step <<= 2)
        for (b = 0; b < IR_PART; b += 4u * q) {
            float *p = z + 2u * b;
            const float *w = s->tw;
            for (k = 0; k < q; k++, p += 2, w += 6u * step) {
                float *p1 = p + 2u * q, *p2 = p1 + 2u * q, *p3 = p2 + 2u * q;
                const float ar = p[0] + p2[0], ai = p[1] + p2[1], br = p[0] - p2[0], bi = p[1] - p2[1];
                const float cr = p1[0] + p3[0], ci = p1[1] + p3[1], dr = p1[1] - p3[1], di = p3[0] - p1[0];
                float ur, ui;
                p[0] = ar + cr; p[1] = ai + ci;
                ur = br + dr; ui = bi + di;
                p1[0] = ur * w[0] - ui * w[1]; p1[1] = ur * w[1] + ui * w[0];
                ur = ar - cr; ui = ai - ci;
                p2[0] = ur * w[2] - ui * w[3]; p2[1] = ur * w[3] + ui * w[2];
                ur = br - dr; ui = bi - di;
                p3[0] = ur * w[4] - ui * w[5]; p3[1] = ur * w[5] + ui * w[4];
            }
        }
    for (k = 0; k < IR_PART / 2u; k++, z += 4) {
        const float ar = z[0], ai = z[1], br = z[2], bi = z[3];
        z[0] = ar + br; z[1] = ai + bi; z[2] = ar - br; z[3] = ai - bi;
    }
}

static void inverse(float *z)                   /* (128 times the inverse) */
{
    uint32_t q, b, k, step;
    float *y = z;
    for (k = 0; k < IR_PART / 2u; k++, y += 4) {
        const float ar = y[0], ai = y[1], br = y[2], bi = y[3];
        y[0] = ar + br; y[1] = ai + bi; y[2] = ar - br; y[3] = ai - bi;
    }
    for (q = 2u, step = 16u; q <= 32u; q <<= 2, step >>= 2)
        for (b = 0; b < IR_PART; b += 4u * q) {
            float *p = z + 2u * b;
            const float *w = s->tw;
            for (k = 0; k < q; k++, p += 2, w += 6u * step) {
                float *p1 = p + 2u * q, *p2 = p1 + 2u * q, *p3 = p2 + 2u * q;
                const float br = p1[0] * w[0] + p1[1] * w[1], bi = p1[1] * w[0] - p1[0] * w[1];
                const float cr = p2[0] * w[2] + p2[1] * w[3], ci = p2[1] * w[2] - p2[0] * w[3];
                const float dr = p3[0] * w[4] + p3[1] * w[5], di = p3[1] * w[4] - p3[0] * w[5];
                const float er = p[0] + cr, ei = p[1] + ci, fr = p[0] - cr, fi = p[1] - ci;
                const float gr = br + dr, gi = bi + di, hr = di - bi, hi = br - dr;
                p[0] = er + gr; p[1] = ei + gi;
                p1[0] = fr + hr; p1[1] = fi + hi;
                p2[0] = er - gr; p2[1] = ei - gi;
                p3[0] = fr - hr; p3[1] = fi - hi;
            }
        }
}

/* each bin's sum over the partitions: x from byte `skip` of its ring on n1 values, then from the ring's start n2, by
 * h from its start; to out as floats, in units of 2^32 (the high word alone would leave noise at -88 dB) */
struct mac { const int32_t *x, *h; uint32_t skip; float *out; uint32_t n1, n2, bins; };
#ifdef __PI32V2__
#include "fx_ir_mac.h"                          /* the same in assembly */
#else
static void ir_mac(struct mac *j)
{
    for (; j->bins; j->bins--, j->x += 2u * IR_PARTS, j->h += 2u * IR_PARTS) {
        const int32_t *x = j->x + j->skip / 4u, *h = j->h;
        int64_t re = 0, im = 0;
        uint32_t n;
        for (n = 0; n < j->n1 + j->n2; n++, x += 2, h += 2) {
            if (n == j->n1) x = j->x;
            re += (int64_t)x[0] * h[0]; re -= (int64_t)x[1] * h[1];
            im += (int64_t)x[0] * h[1]; im += (int64_t)x[1] * h[0];
        }
        *j->out++ = (float)(int32_t)(re >> 32) + (float)(int32_t)((uint32_t)re >> 1) * (1.0f / 2147483648.0f);
        *j->out++ = (float)(int32_t)(im >> 32) + (float)(int32_t)((uint32_t)im >> 1) * (1.0f / 2147483648.0f);
    }
}
#endif

/* ---- the audio ---- */

static void fresh(void)                         /* silence behind it */
{
    uint32_t n;
    int32_t *x = &s->x[0][0][0];
    for (n = 0; n < IR_PART * IR_PARTS * 2u; n++) x[n] = 0;
    for (n = 0; n < IR_PART; n++) s->last[n] = 0.0f;
    at = 0;
    quiet = IR_PARTS + 1u;
    open = 0.0f;
}

void ir_attach(float *mem)
{
    uint32_t n;
    s = (struct state *)mem;
    for (n = 0; n < 192u; n++) s->tw[n] = ir_tw[n];
    for (n = 0; n < IR_PART * 2u; n++) s->half[n] = ir_half[n];
    ir_have = IR_NONE;                          /* (the main loop sees it, and loads it again) */
    rx_on = rx_full = 0;
    np = 0;
    resting = 0;
    fresh();
}

static void take(void)                          /* a partition of a new response, while the block is silent */
{
    union { uint32_t u; float f; } g;
    float *z = s->z, k, sum;
    const uint8_t *b = rx;
    uint32_t n, p = rx_p;
    if (!rx_on || !rx_full)
        return;
    if (rx_full == 2u) {
        ir_have = (uint8_t)p;
        rx_on = rx_full = 0;
        return;
    }
    if (p >= IR_PARTS)
        return;
    sum = (float)rx_sum * 4096.0f;              /* (in units of a 24-bit sample's step) */
    k = H_TOP / sum;
    for (n = 0; n < IR_PART; n++, b += 3) {
        const float v = (float)((int32_t)((uint32_t)b[0] << 8 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 24) >> 8) * k;
        z[2u * n] = v * s->half[2u * n];
        z[2u * n + 1u] = v * s->half[2u * n + 1u];
    }
    forward(z);
    for (n = 0; n < IR_PART; n++) {
        s->h[n][p][0] = (int32_t)z[2u * n];
        s->h[n][p][1] = (int32_t)z[2u * n + 1u];
    }
    g.u = rx_gain;
    /* undo it all: H's scale, the sums' 2^32, X's, the inverse's 128 */
    scale = g.f * (sum / 8388608.0f / H_TOP) * (4294967296.0f / X_ONE / 128.0f);
    np = (rx_n + IR_PART - 1u) / IR_PART;
    ORDER();
    rx_full = 0;
}

void ir_rest(void)
{
    resting = 1;
    open = 0.0f;
    take();
}

void ir_process(float *x, float gain)
{
    const uint32_t ready = !rx_on && ir_have == ir_want && ir_have != IR_NONE && np != 0u;
    float *z = s->z, g, d, to;
    uint32_t n, loud = 0;

    if (resting) {                              /* back on: from silence, not from what it heard last time */
        fresh();
        resting = 0;
        level = gain;
    }
    /* the input's spectrum */
    for (n = 0; n < IR_PART; n++) {
        float v = x[n];
        const float a = s->last[n], c = s->half[2u * n], t = s->half[2u * n + 1u];
        if (v > 1e-7f || v < -1e-7f) loud = 1;
        v = v > X_TOP ? X_TOP : v < -X_TOP ? -X_TOP : v;
        s->last[n] = v;
        z[2u * n] = a * c + v * t;              /* (a - j v) (c + j t) */
        z[2u * n + 1u] = a * t - v * c;
    }
    quiet = loud ? 0u : quiet <= IR_PARTS ? quiet + 1u : quiet;
    if (quiet > IR_PARTS) {                     /* nothing but silence in the whole ring: silence out, for free */
        for (n = 0; n < IR_PART; n++) x[n] = 0.0f;
        if (!ready) { open = 0.0f; take(); }
        else open = 1.0f;
        level = gain;
        return;
    }
    forward(z);
    at = (at - 1u) & (IR_PARTS - 1u);
    for (n = 0; n < IR_PART; n++) {
        s->x[n][at][0] = (int32_t)(z[2u * n] * X_ONE);
        s->x[n][at][1] = (int32_t)(z[2u * n + 1u] * X_ONE);
    }
    if (!ready && open == 0.0f) {
        for (n = 0; n < IR_PART; n++) x[n] = 0.0f;
        level = gain;
        take();
        return;
    }
    {
        struct mac j;
        j.x = &s->x[0][0][0];
        j.h = &s->h[0][0][0];
        j.skip = at * 8u;
        j.out = z;
        j.n1 = np < IR_PARTS - at ? np : IR_PARTS - at;
        j.n2 = np - j.n1;
        j.bins = IR_PART;
        ir_mac(&j);
    }
    inverse(z);
    to = open + (ready ? 0.25f : -0.25f);       /* a new response fades out and in over 12 ms each way */
    to = to > 1.0f ? 1.0f : to < 0.0f ? 0.0f : to;
    g = level * open * scale;
    d = (gain * to * scale - g) * (1.0f / (float)IR_PART);
    for (n = 0; n < IR_PART; n++) {             /* the later half: -Im(z e^(j pi n / 256)) */
        g += d;
        x[n] = g * (z[2u * n] * s->half[2u * n + 1u] - z[2u * n + 1u] * s->half[2u * n]);
    }
    open = to;
    level = gain;
}
