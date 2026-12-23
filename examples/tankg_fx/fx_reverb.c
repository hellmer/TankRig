/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 David Hilowitz
 * tankg-fw (2026-12-20): float buffers in and out (rv_process_f), for the Tank-G effects chain; (2026-12-21) the
 * lines in memory the chain lends (rv_attach); the lines and the predelay 16-bit, rounded to the nearest step (half
 * the memory: against float lines the difference is 70 dB under the reverb, the tails as long, and a tail still
 * falls to silence); (2026-12-22) worked a stage at a time over 32 samples, the same output bit for bit
 * (tests/reverb_test.c), but for a predelay of 0, which was 120 ms; (2026-12-23) another size or predelay crossfades
 * from the old lengths over the block, without a click. */
/* Galaxia stereo reverb (see fx_reverb.h). The decay setting is the T60 before the tone filter in the
 * loop, which takes a little more each pass: at 1 kHz with the tone fully up, a 3.23 s setting predicts
 * 3.15 s. Measured on a Galaxia through its analog jacks: 3.09-3.14 s, L/R correlation 0.15, 12 % of the
 * audio block. It runs from flash, through the cache: from RAM (.ram_text) it took 13 %, the code's fetches
 * competing with the delay lines' reads. */
#include "fx_reverb.h"

#define SR 44118.0f
#define LINES 8
#define PREDELAY_MAX 5292u                         /* 120 ms */
#define AP_COUNT 2
#define SIZE_MIN 0.35f                             /* smallest room: 35 % of each length */

#define SUB 32u                                    /* samples a stage at a time: every delay in the loop is longer */

/* Mutually prime line lengths at the largest room size (about 34 to 99 ms). */
static const uint16_t line_max[LINES] = {1499, 1877, 2251, 2647, 3001, 3373, 3797, 4373};
static const uint16_t ap_len[AP_COUNT] = {347, 557};
#define LINE_TOTAL (1499 + 1877 + 2251 + 2647 + 3001 + 3373 + 3797 + 4373)

#define AP_TOTAL (347 + 557)
/* tankg-fw: the buffers live in the chain's shared memory while the reverb is in the chain (rv_attach) */
static float *ap_mem;
static int16_t *line_mem, *pre_buf;
const uint32_t rv_bytes = AP_TOTAL * sizeof(float) + (LINE_TOTAL + PREDELAY_MAX) * sizeof(int16_t);
#define Q 8192.0f                                   /* full scale at a quarter of the 16-bit range: 12 dB of headroom */
/* Inside, the signal is in those units (full scale is Q): no scaling at the lines. To and from 16 bits through the
 * float's mantissa (adding 1.5 x 2^23 leaves the rounded integer in its low bits): integer work instead of the FPU's
 * conversions, which cost more here */
#define MAGIC 12582912.0f
static inline int16_t q16(float x)
{
    union { float f; int32_t i; } u = {x + MAGIC};
    int32_t v = u.i - 0x4B400000;
#if defined(__PI32V2__)
    __asm__("%0 = sat16(%0)(s)" : "=r"(v) : "0"(v));
#else
    v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
#endif
    return (int16_t)v;
}
static inline float f16(int16_t v)
{
    union { int32_t i; float f; } u = {0x4B400000 + v};
    return u.f - MAGIC;
}

static int16_t *line_buf[LINES];
static float *ap_buf[AP_COUNT];
static uint16_t line_pos[LINES], ap_pos[AP_COUNT], pre_pos;
static float line_lp[LINES];
static float s_mix, s_level, s_bypass;
static struct { uint32_t key; float gain[LINES], damp; uint16_t len[LINES], pre; } co;   /* the controls' coefficients */
static uint8_t fresh = 1;                          /* the lines are empty: no old length to come from */

struct rv_controls rv_ctl = {512, 512, 0, 400, 512, 6, 0, 0};

/* tankg-fw: fully bypassed (the crossfade done): the chain then skips it */
int rv_bypassed(void) { return s_bypass >= 1.0f; }

/* tankg-fw: silence every line, for a clean start after being skipped */
void rv_clear(void)
{
    uint32_t i;
    for (i = 0; i < rv_bytes / 4u; i++) ap_mem[i] = 0.0f;   /* (all of it, a word at a time) */
    for (i = 0; i < LINES; i++) line_lp[i] = 0.0f;
    fresh = 1;
}

void rv_attach(float *mem)
{
    uint32_t i, at = 0;
    ap_mem = mem;
    line_mem = (int16_t *)(mem + AP_TOTAL);
    pre_buf = line_mem + LINE_TOTAL;
    for (i = 0; i < LINES; i++) {
        line_buf[i] = &line_mem[at];
        at += line_max[i];
    }
    ap_buf[0] = &ap_mem[0];
    ap_buf[1] = &ap_mem[347];
    rv_clear();
}

/* e^x: 2^(x log2 e), the integer part in the float exponent, a 5th-order polynomial for the
 * fraction (relative error under 1e-4 over the range used here). No libm in this build. */
static float rv_expf(float x)
{
    float y = x * 1.44269504f, f, p;
    int i;
    union { uint32_t u; float f; } s;
    if (y < -126.0f)
        return 0.0f;
    if (y > 127.0f)
        y = 127.0f;
    i = (int)y;
    if ((float)i > y)
        i--;
    f = y - (float)i;
    p = 1.0f + f * (0.69314718f + f * (0.24022650f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    s.u = (uint32_t)(i + 127) << 23;
    return p * s.f;
}

/* the stages, each over m samples (up to SUB). A line's run ends at its end: the rest, from its start.
 * Four samples a turn: a quarter of the turns' own cost, and more to choose from for what goes together
 * (tools/pi32v2_post.py) */
#define BY_FOUR(n, ...) do { \
        uint32_t turns = (n) >> 2, rest = (n) & 3u; \
        for (; turns; turns--) { __VA_ARGS__ __VA_ARGS__ __VA_ARGS__ __VA_ARGS__ } \
        for (; rest; rest--) { __VA_ARGS__ } \
    } while (0)
/* in a loop: what its pointers point at is never the same memory (for tools/pi32v2_post.py) */
#define APART __asm__ volatile("/* @apart */")
/* a constant the compiler does not know: it keeps it in a register, where it would write it again at each use */
static inline float held(float x) { __asm__("" : "+r"(x)); return x; }
/* a pointer that moves here and now: not one move of all four samples at the end, whose places would be too far away */
#define NOW(p) __asm__("" : "+r"(p))

static void predelay(float *x, const float *l, const float *r, uint32_t m, uint32_t pre)
{
    uint32_t p = pre_pos, q = p >= pre ? p - pre : p + PREDELAY_MAX - pre;
    while (m) {
        uint32_t run = PREDELAY_MAX - (p > q ? p : q);
        int16_t *w = pre_buf + p;
        const int16_t *b = pre_buf + q;
        if (run > m) run = m;
        m -= run;
        p += run;
        q += run;
        BY_FOUR(run, *w++ = q16(0.5f * Q * (*l++ + *r++)); *x++ = f16(*b++););     /* (in first, out after: a predelay of 0 is none) */
        if (p >= PREDELAY_MAX) p = 0;
        if (q >= PREDELAY_MAX) q = 0;
    }
    pre_pos = (uint16_t)p;
}

/* the same two while a length changes: from what it was to the new one, t from 0 to 1 over the audio block (a sample at a
 * time: it is one block) */
static void predelay_x(float *x, const float *l, const float *r, uint32_t m, uint32_t was, uint32_t pre, uint32_t at, float inv)
{
    uint32_t p = pre_pos, q0 = p >= was ? p - was : p + PREDELAY_MAX - was, q = p >= pre ? p - pre : p + PREDELAY_MAX - pre;
    for (; m; m--) {
        float a;
        pre_buf[p] = q16(0.5f * Q * (*l++ + *r++));
        a = f16(pre_buf[q0]);
        *x++ = a + (float)++at * inv * (f16(pre_buf[q]) - a);
        if (++p >= PREDELAY_MAX) p = 0;
        if (++q0 >= PREDELAY_MAX) q0 = 0;
        if (++q >= PREDELAY_MAX) q = 0;
    }
    pre_pos = (uint16_t)p;
}

static void line_read_x(uint32_t i, float *y, uint32_t m, uint32_t was, uint32_t len, float damp, uint32_t at, float inv)
{
    const uint32_t p = line_pos[i], top = line_max[i];
    uint32_t q0 = p >= was ? p - was : p + top - was, q = p >= len ? p - len : p + top - len;
    float lp = line_lp[i];
    for (; m; m--, y += LINES) {
        const float a = f16(line_buf[i][q0]);
        lp += damp * (a + (float)++at * inv * (f16(line_buf[i][q]) - a) - lp);
        *y = lp;
        if (++q0 >= top) q0 = 0;
        if (++q >= top) q = 0;
    }
    line_lp[i] = lp;
}

static void allpass(uint32_t i, float *x, uint32_t m)
{
    const float g = 0.6f;
    uint32_t p = ap_pos[i];
    while (m) {
        uint32_t run = ap_len[i] - p;
        float *b = ap_buf[i] + p;
        if (run > m) run = m;
        m -= run;
        p += run;
        BY_FOUR(run, { APART; const float d = *b, v = *x + g * d; *b++ = v; *x++ = d - g * v; });
        if (p >= ap_len[i]) p = 0;
    }
    ap_pos[i] = (uint16_t)p;
}

static void line_read(uint32_t i, float *y, uint32_t m, uint32_t len, float damp)   /* y: every LINES-th */
{
    uint32_t p = line_pos[i], q = p >= len ? p - len : p + line_max[i] - len;
    float lp = line_lp[i];
    while (m) {
        uint32_t run = line_max[i] - q;
        const int16_t *b = line_buf[i] + q, *end;
        if (run > m) run = m;
        m -= run;
        q = 0;
#define ONE(at) lp += damp * (f16(*b++) - lp); NOW(b); y[at] = lp;
        for (end = b + (run & ~3u); b != end; ) {
            ONE(0) ONE(LINES) y += 2 * LINES; NOW(y);
            ONE(0) ONE(LINES) y += 2 * LINES; NOW(y);
        }
        for (end = b + (run & 3u); b != end; y += LINES) { ONE(0) }
#undef ONE
    }
    line_lp[i] = lp;
}

/* lines i and j = i + LINES / 2: their inputs, the transform's last stage (h[0] + and - h[LINES / 2]; h: every LINES-th),
 * and x, subtracted for the odd ones */
static inline __attribute__((always_inline)) void line_write(uint32_t i, const float *h, const float *x, uint32_t m,
                                                             float gi, float gj, int odd)
{
    const uint32_t j = i + LINES / 2;
    const float scale = held(0.35355339f);
    uint32_t p = line_pos[i], q = line_pos[j];
    while (m) {
        uint32_t run = line_max[i] - p, n = line_max[j] - q;
        int16_t *a = line_buf[i] + p, *b = line_buf[j] + q;
        if (run > n) run = n;
        if (run > m) run = m;
        m -= run;
        p += run;
        q += run;
        for (n = run; n; n--, h += LINES) {
            const float u = h[0], v = h[LINES / 2], in = *x++;
            const float s = (u + v) * scale * gi, d = (u - v) * scale * gj;
            *a++ = q16(odd ? s - in : s + in);
            *b++ = q16(odd ? d - in : d + in);
        }
        if (p >= line_max[i]) p = 0;
        if (q >= line_max[j]) q = 0;
    }
    line_pos[i] = (uint16_t)p;
    line_pos[j] = (uint16_t)q;
}

/* the two outputs from the eight lines (y) */
static void outputs(const float *y, float *wl, float *wr, uint32_t m)
{
    for (; m; m--, y += LINES) {
        const float b = y[1], c = y[2], f = y[5], g = y[6];
        *wl++ = (0.5f / Q) * (y[0] - c + y[4] - g + b + f);
        *wr++ = (0.5f / Q) * (b - y[3] + f - y[7] + c + g);
    }
}

/* the lines through the fast Hadamard transform, in place: four at a time, then the two halves (all eight at once do
 * not fit the registers) */
static void hadamard(float *y, uint32_t m)
{
    for (m *= 2u; m; m--, y += LINES / 2) {
        const float a = y[0] + y[1], b = y[0] - y[1], c = y[2] + y[3], d = y[2] - y[3];
        y[0] = a + c; y[1] = b + d; y[2] = a - c; y[3] = b - d;
    }
}

void rv_process_f(float *l, float *r, uint32_t frames)
{
    const float k = 1.0f / 1023.0f;
    uint32_t i, n, m, at, pre, size_step, key, freeze = rv_ctl.freeze != 0;
    float size, decay, t60, cutoff;
    float mix_t, level_t, byp_t, d_mix, d_level, d_byp;
    const float inv = 1.0f / (float)frames;
    uint32_t was_pre, resized = 0;
    const uint32_t start = fresh;
    uint16_t was[LINES];

    /* Coefficients, worked out again only when a control moves (eight exponentials). */
    size_step = rv_ctl.size > 8u ? 8u : rv_ctl.size;
    key = (uint32_t)rv_ctl.decay | (uint32_t)rv_ctl.tone << 10 | size_step << 20 | freeze << 24 | 1u << 31;
    if (key != co.key) {
        const uint32_t dc = key & 1023u, tn = key >> 10 & 1023u;   /* (each control read once) */
        co.key = key;
        size = SIZE_MIN + (1.0f - SIZE_MIN) * (float)size_step * 0.125f;
        decay = (float)dc * k;
        t60 = 0.3f + 11.7f * decay * decay;               /* 0.3 .. 12 s */
        for (i = 0; i < LINES; i++) {
            const uint32_t len = (uint32_t)((float)line_max[i] * size);
            was[i] = co.len[i];
            resized |= len != co.len[i] && !fresh;
            co.len[i] = (uint16_t)len;
            co.gain[i] = freeze ? 1.0f : rv_expf(-6.90775528f * (float)len / (t60 * SR));   /* 10^(-3 len / (t60 fs)) */
        }
        cutoff = 1500.0f * rv_expf(2.07944154f * (float)tn * k);                       /* 1.5 .. 12 kHz */
        co.damp = freeze ? 1.0f : 1.0f - rv_expf(-6.2831853f * cutoff / SR);
    }
    pre = (uint32_t)((float)rv_ctl.predelay * k * (float)(PREDELAY_MAX - 1u));
    was_pre = fresh ? pre : co.pre;
    co.pre = (uint16_t)pre;
    fresh = 0;
    mix_t = (float)rv_ctl.mix * k;
    level_t = (float)rv_ctl.level * k * 2.0f;
    byp_t = rv_ctl.bypass ? 1.0f : 0.0f;
    d_mix = (mix_t - s_mix) / (float)frames;
    d_level = (level_t - s_level) / (float)frames;
    d_byp = (byp_t - s_bypass) / (float)frames;

    for (at = 0; at < frames; at += m, l += m, r += m) {
        float x[SUB], wl[SUB], wr[SUB], y[SUB * LINES];
        const float *il = l, *ir = r;
        m = frames - at < SUB ? frames - at : SUB;
        if (start) {                            /* empty lines: the sound comes in over a block, not cut in */
            for (n = 0; n < m; n++) {
                const float t = (float)(at + n + 1u) * inv;
                wl[n] = t * l[n];
                wr[n] = t * r[n];
            }
            il = wl;
            ir = wr;
        }
        if (pre == was_pre) predelay(x, il, ir, m, pre);
        else predelay_x(x, il, ir, m, was_pre, pre, at, inv);
        allpass(0, x, m);
        allpass(1, x, m);
        if (freeze)
            for (n = 0; n < m; n++) x[n] = 0.0f;
        if (!resized)
            for (i = 0; i < LINES; i++) line_read(i, &y[i], m, co.len[i], co.damp);
        else
            for (i = 0; i < LINES; i++) line_read_x(i, &y[i], m, was[i], co.len[i], co.damp, at, inv);
        outputs(y, wl, wr, m);
        hadamard(y, m);
        for (i = 0; i < LINES / 2; i += 2) {
            line_write(i, &y[i], x, m, co.gain[i], co.gain[i + 4], 0);
            line_write(i + 1, &y[i + 1], x, m, co.gain[i + 1], co.gain[i + 5], 1);
        }
        if (d_mix == 0.0f && d_level == 0.0f && d_byp == 0.0f && s_bypass == 0.0f) {   /* nothing moving */
            const float wet = s_mix, dry = 1.0f - s_mix, level = s_level;
            float *a = l, *b = r;
            const float *u = wl, *v = wr;
            BY_FOUR(m, *a = (dry * *a + wet * *u++) * level; a++; *b = (dry * *b + wet * *v++) * level; b++;);
        } else
            for (n = 0; n < m; n++) {
                float dry, ol, or_;
                s_mix += d_mix;
                s_level += d_level;
                s_bypass += d_byp;
                dry = 1.0f - s_mix;
                ol = (dry * l[n] + s_mix * wl[n]) * s_level;
                or_ = (dry * r[n] + s_mix * wr[n]) * s_level;
                l[n] = s_bypass * l[n] + (1.0f - s_bypass) * ol;
                r[n] = s_bypass * r[n] + (1.0f - s_bypass) * or_;
            }
    }
    s_mix = mix_t;
    s_level = level_t;
    s_bypass = byp_t;
}
