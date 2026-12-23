/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 20. Resonance remover: four fixed cuts, for the resonances that stay (an amp's, a cabinet's: the editor finds them and
 * lets one zone be heard alone), then an automatic one, for those that come and go, and last a little of the highs back.
 *
 * Fixed: a bell each, 100 Hz to 12 kHz and 0 to 24 dB down, Q 1.5 to 16. Read raw (k->p) and glided
 * once a block, as the equaliser's; one at 0 dB is not worked out.
 * Highs back: a shelf at 3 kHz, 0 to 12 dB up, after both kinds of cuts; at 0, not worked out either.
 * Listening (mfx_listen): what comes in through two band-passes (Q 3) in a row and 6 dB up, nothing else, until the editor
 * lets go; it comes and goes through silence, a block each way.
 *
 * Automatic (nothing to do with a depth of 0: it does not even look): finds the narrow peaks that stick out of the
 * spectrum (the fizz and the whistles an amp capture or a cabinet can leave, a ringing room note) and cuts each with a
 * narrow filter while it is there.
 *   main  sensitivity: a peak counts once it stands 12 dB (at 0) to 3 dB (at 1) above its surroundings
 *   a     depth: the most it cuts, 0 to 18 dB                    c  release: how fast a cut lets go, 1 s to 50 ms
 *   b     from where it looks: 300 Hz to 4 kHz (up to 12 kHz)
 * Every fourth block (11.6 ms) it looks at the last 256 samples (Hann window, FFT: 172 Hz a bin; each bin's power
 * averaged over the last looks, 60 ms), compares each bin with the average of the bins around it (a third of an octave
 * to each side, four bins at least, without the bin itself and its two neighbours: the window spreads any peak over
 * them, and an amp's or a cabinet's resonance is as wide as that), and takes the four peaks that stand out most. Four
 * bell filters (Q 5) follow them: a filter that is cutting keeps its frequency while its peak stays within a bin and
 * a half; a free one moves to a new peak. A cut grows in about 20 ms and lets go as the release says. Under -80 dBFS
 * (the input shut, fx_hum.c) there is nothing to clean: no look, and the filters let go (they used to chase the peaks
 * of what an amp capture leaves in silence: 16 per mille for nothing). */
#include "fx_multi.h"
#include "fx_biquad.h"

#define N 256u
#define LOG2N 8u
#define BANDS 4u
#define LOOK_EVERY 4u                           /* blocks */
#define QUIET 1e-4f                             /* -80 dBFS */
#define CUTS 4u
#define BRIGHT CUTS                             /* the shelf, after the cuts in the arrays */
#define CUT_P (3u * CUTS + 1u)                  /* four of frequency and depth, four widths, and the highs */
#define TOP_MIN -44.0f                          /* the same for a sine, as a bin's power in dB: 36 dB more */

struct state {
    uint32_t started, pos, blocks, loud, begun; /* loud: over QUIET since the last look; begun: that look is on */
    float ring[N];
    float re[N], im[N], tw[N / 2][2];
    float pw[N / 2], db[N / 2], sum[N / 2 + 1];   /* each bin's power, averaged over the looks (60 ms) */
    float hz[BANDS], cut[BANDS], want[BANDS];   /* each filter: where, its cut now and the cut wanted (dB, <= 0) */
    struct bq f[BANDS];
    struct bq_st z[2][BANDS];
    float cp[CUT_P];                            /* the fixed cuts: their parameters gliding, 0..1 */
    struct bq cf[CUTS + 1u], was[CUTS + 1u], ear;   /* and their filters, now and in the last block; ear: the listening's */
    struct bq_st cz[2][CUTS + 1u], ez[2][2];
    uint8_t primed, glide, live[CUTS + 1u], ran[CUTS + 1u];     /* live: this one is not 0 dB; ran: nor was it */
    uint8_t heard, fade_in;                     /* what plays: mfx_listen as it was; coming back from silence */
};
volatile uint8_t mfx_listen;
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "resonance remover: more than the arena");

static inline float log2_fast(float x)          /* within 0.09 of log2 (the float's exponent, a straight mantissa) */
{
    union { float f; int32_t i; } u = {x};
    return (float)(u.i - 0x3F800000) * (1.0f / 8388608.0f);
}

/* in place, radix 2, s->re / s->im: the bit reversal and the stages from first_len up to last_len (2 .. N) */
static void fft(struct state *s, uint32_t first_len, uint32_t last_len)
{
    uint32_t i, j, len, k;
    for (i = 1, j = 0; first_len == 2u && i < N; i++) {   /* bit reversal */
        uint32_t bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            float t = s->re[i]; s->re[i] = s->re[j]; s->re[j] = t;
            t = s->im[i]; s->im[i] = s->im[j]; s->im[j] = t;
        }
    }
    for (len = first_len; len <= last_len; len <<= 1) {
        const uint32_t half = len >> 1, step = N / len;
        for (i = 0; i < N; i += len)
            for (k = 0; k < half; k++) {
                const float wr = s->tw[k * step][0], wi = s->tw[k * step][1];
                float *ar = &s->re[i + k], *ai = &s->im[i + k], *br = &s->re[i + k + half], *bi = &s->im[i + k + half];
                const float tr = wr * *br - wi * *bi, ti = wr * *bi + wi * *br;
                *br = *ar - tr; *bi = *ai - ti;
                *ar += tr; *ai += ti;
            }
    }
}

static void look_begin(struct state *s)        /* the window and the FFT's first four stages */
{
    uint32_t i;
    for (i = 0; i < N; i++) {                   /* the window, oldest first */
        float w = 0.5f - 0.5f * s->tw[i & (N / 2 - 1u)][0] * (i < N / 2 ? 1.0f : -1.0f);   /* cos(2 pi i / N) */
        s->re[i] = s->ring[(s->pos + i) & (N - 1u)] * w;
        s->im[i] = 0.0f;
    }
    fft(s, 2u, 16u);
}

static void look(struct state *s, const struct mfx_knobs *k, uint32_t listen)   /* the rest of the FFT, the peaks, the filters */
{
    const float thr = 12.0f - 9.0f * k->main, depth = 18.0f * k->a;
    const float rel = 1.0f - mfx_expo(k->c, 0.0116f, 0.21f);     /* per look: 11.6 ms against 1 s .. 55 ms */
    const uint32_t lo = (uint32_t)(mfx_expo(k->b, 300.0f, 4000.0f) * (float)N / MFX_SR) + 1u;
    const uint32_t hi = (uint32_t)(12000.0f * (float)N / MFX_SR);
    uint32_t i, b, npk = 0;
    float top = -200.0f, ex[BANDS] = {0}, at[BANDS] = {0};
    if (listen) fft(s, 32u, N);
    s->sum[0] = 0.0f;
    for (i = 0; listen && i < N / 2; i++) {     /* each bin's level in dB, and a running sum for the averages */
        s->pw[i] += 0.2f * (s->re[i] * s->re[i] + s->im[i] * s->im[i] - s->pw[i]);   /* (one look of noise is too
                                                 * jagged: its bins scatter by 5 to 10 dB) */
        s->db[i] = 3.0103f * log2_fast(s->pw[i] + 1e-12f);
        if (i >= lo && s->db[i] > top) top = s->db[i];
        s->sum[i + 1] = s->sum[i] + s->db[i];
    }
    for (i = lo; top > TOP_MIN && i <= hi && i + 1u < N / 2; i++) {
        uint32_t w = i / 4u > 4u ? i / 4u : 4u, a = i > w ? i - w : 0u, z = i + w + 1u < N / 2 ? i + w + 1u : N / 2;
        float around, e;
        if (s->db[i] < s->db[i - 1] || s->db[i] < s->db[i + 1] || s->db[i] < top - 50.0f)
            continue;                           /* not a peak, or in the noise */
        around = (s->sum[z] - s->sum[a] - (s->sum[i + 2u] - s->sum[i - 1u])) / (float)(z - a - 3u);
        e = s->db[i] - around - thr;
        if (e <= 0.0f)
            continue;
        if (npk == BANDS && e <= ex[BANDS - 1u])
            continue;                           /* keep the four largest, largest first */
        b = npk < BANDS ? npk++ : BANDS - 1u;
        for (; b && ex[b - 1u] < e; b--) { ex[b] = ex[b - 1u]; at[b] = at[b - 1u]; }
        {
            float d = s->db[i - 1] - 2.0f * s->db[i] + s->db[i + 1];   /* the peak between bins (a parabola) */
            ex[b] = e;
            at[b] = ((float)i + (d < 0.0f ? 0.5f * (s->db[i - 1] - s->db[i + 1]) / d : 0.0f)) * MFX_SR / (float)N;
        }
    }
    for (b = 0; b < BANDS; b++)
        s->want[b] = 0.0f;
    for (i = 0; i < npk; i++) {                 /* each peak to the filter on it, else to a free one */
        uint32_t use = BANDS;
        float c = -(ex[i] + 3.0f > depth ? depth : ex[i] + 3.0f);
        for (b = 0; b < BANDS; b++)
            if (s->hz[b] > 0.0f && (s->hz[b] - at[i] < 260.0f && at[i] - s->hz[b] < 260.0f)) { use = b; break; }
        for (b = 0; use == BANDS && b < BANDS; b++)
            if (s->cut[b] > -0.5f && s->want[b] == 0.0f) { use = b; s->hz[b] = at[i]; }
        if (use < BANDS && c < s->want[use])
            s->want[use] = c;
    }
    for (b = 0; b < BANDS; b++) {
        float c = s->cut[b];
        c = s->want[b] < c ? c + 0.45f * (s->want[b] - c) : s->want[b] + rel * (c - s->want[b]);
        c = c > -0.05f && s->want[b] == 0.0f ? 0.0f : c;
        if (s->cut[b] == 0.0f && c != 0.0f)     /* waking up: from a clean state */
            s->z[0][b] = s->z[1][b] = (struct bq_st){0.0f, 0.0f};
        s->cut[b] = c;
        if (s->hz[b] > 0.0f)
            s->f[b] = bq_design(0, s->hz[b], s->cut[b], 5.0f);
    }
}

static float cut_hz(float x) { return 100.0f * mfx_exp2(6.9068906f * x); }      /* (mfx_expo would be 3 % off) */

/* the cuts and the shelf for this block, once */
static void design(struct state *s, const volatile uint16_t *p)
{
    uint32_t i, moved = !s->primed;
    for (i = 0; i < CUT_P; i++) {
        const float t = (float)p[i] * (1.0f / 1023.0f), d = t - s->cp[i];
        if (!s->primed || (d < 2e-4f && d > -2e-4f)) {
            moved |= s->cp[i] != t;
            s->cp[i] = t;
        } else {
            s->cp[i] += 0.3f * d;
            moved = 1;
        }
    }
    s->glide = moved && s->primed;
    s->primed = 1;
    for (i = 0; i <= BRIGHT && moved; i++) {
        const float dB = i == BRIGHT ? 12.0f * s->cp[CUT_P - 1u] : -24.0f * s->cp[2u * i + 1u];
        const uint8_t on = dB < -0.1f || dB > 0.1f;
        s->was[i] = s->cf[i];
        s->ran[i] = s->live[i];
        if (on && !s->ran[i]) {                 /* waking: from silence, and from flat */
            s->cz[0][i] = s->cz[1][i] = (struct bq_st){0.0f, 0.0f};
            s->was[i] = (struct bq){1.0f, 0, 0, 0, 0};
        }
        s->live[i] = on;
        s->cf[i] = !on ? (struct bq){1.0f, 0, 0, 0, 0} : i == BRIGHT ? bq_design(2, 3000.0f, dB, 0.0f) :
                   bq_design(0, cut_hz(s->cp[2u * i]), dB, mfx_expo(s->cp[2u * CUTS + i], 1.5f, 16.0f));
    }
}

static void filter(struct state *s, uint32_t i, float *l, float *r, uint32_t frames)
{
    uint32_t n, side;
    const uint8_t glide = s->glide && (s->live[i] || s->ran[i]);
    if (!glide && !s->live[i])
        return;
    for (side = 0; side < (r == l ? 1u : 2u); side++) {
        float *x = side ? r : l;
        if (glide)
            bq_glide(s->was[i], &s->cf[i], &s->cz[side][i], x, frames);
        else {
            const struct bq f = s->cf[i];
            struct bq_st z = s->cz[side][i];
            for (n = 0; n < frames; n++)
                x[n] = bq_run(&f, &z, x[n]);
            s->cz[side][i] = z;
        }
    }
}

/* only the zone round where the editor points */
static void listen(struct state *s, float *l, float *r, uint32_t frames)
{
    const struct bq was = s->ear;
    const uint32_t want = mfx_listen ? mfx_listen : s->heard;
    uint32_t side, i;
    if (want != s->heard || s->ear.b0 == 0.0f) {
        float sn, cs, al, a0;                   /* the cookbook's band-pass, 0 dB at its middle */
        bq_sincos(2.0f * MFX_PI * cut_hz((float)(want - 1u) * (1.0f / 126.0f)) / MFX_SR, &sn, &cs);
        al = sn / 6.0f;
        a0 = 1.0f / (1.0f + al);
        s->ear = (struct bq){al * a0, 0.0f, -al * a0, -2.0f * cs * a0, (1.0f - al) * a0};
    }
    for (side = 0; side < (r == l ? 1u : 2u); side++) {
        float *x = side ? r : l;
        for (i = 0; i < 2u; i++)
            bq_glide(was.b0 == 0.0f ? s->ear : was, &s->ear, &s->ez[side][i], x, frames);
        for (i = 0; i < frames; i++)
            x[i] *= 2.0f;
    }
    s->heard = (uint8_t)want;
}

static void ramp(float *l, float *r, uint32_t frames, float g, float to)
{
    const float d = (to - g) / (float)frames;
    uint32_t n;
    for (n = 0; n < frames; n++) {
        g += d;
        l[n] *= g;
        if (r != l) r[n] *= g;
    }
}

static void automatic(struct state *s, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    uint32_t n, b, side, moved = 0;
    struct bq was[BANDS];
    if (!s->started) {                          /* the FFT's turns: e^(-2 pi i k / N) */
        for (n = 0; n < N / 2; n++) {
            float sn, cs;
            bq_sincos(2.0f * MFX_PI * (float)n / (float)N, &sn, &cs);
            s->tw[n][0] = cs;
            s->tw[n][1] = -sn;
        }
        s->started = 1;
    }
    for (n = 0; n < frames; n++) {              /* what it listens to: the left side (or the only one) */
        s->ring[s->pos] = l[n];
        s->pos = (s->pos + 1u) & (N - 1u);
        if (l[n] > QUIET || l[n] < -QUIET) s->loud = 1;
    }
    if (++s->blocks == LOOK_EVERY - 1u) {       /* (split over two blocks: half the peak load) */
        s->begun = s->loud;
        s->loud = 0;
        if (s->begun) look_begin(s);
    }
    else if (s->blocks >= LOOK_EVERY) {
        s->blocks = 0;
        for (b = 0; b < BANDS; b++)
            was[b] = s->cut[b] == 0.0f ? (struct bq){1.0f, 0, 0, 0, 0} : s->f[b];
        look(s, k, s->begun);
        moved = 1;                              /* the new filters come in over this block: a cut that jumps clicks */
    }
    for (b = 0; b < BANDS; b++) {
        if (s->cut[b] == 0.0f)
            continue;                           /* a filter at rest: nothing to do */
        for (side = 0; side < (r == l ? 1u : 2u); side++) {
            float *x = side ? r : l;
            if (moved) bq_glide(was[b], &s->f[b], &s->z[side][b], x, frames);
            else for (n = 0; n < frames; n++)
                x[n] = bq_run(&s->f[b], &s->z[side][b], x[n]);
        }
    }
}

static int resting(const struct state *s, const struct mfx_knobs *k)      /* the automatic one has nothing to cut or let go */
{
    return k->a < 1e-3f && s->cut[0] == 0.0f && s->cut[1] == 0.0f && s->cut[2] == 0.0f && s->cut[3] == 0.0f;
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    const uint8_t ear = mfx_listen != 0, was = s->heard != 0, in = s->fade_in;
    uint32_t i;
    if (was)
        listen(s, l, r, frames);
    else {
        design(s, k->p + 6);
        for (i = 0; i < CUTS; i++) filter(s, i, l, r, frames);
        if (!resting(s, k))
            automatic(s, l, r, frames, k);
        filter(s, BRIGHT, l, r, frames);
    }
    s->fade_in = ear != was;
    if (in || ear != was)                       /* (both: it changed its mind; silence then) */
        ramp(l, r, frames, in ? 0.0f : 1.0f, ear != was ? 0.0f : 1.0f);
    if (ear == was)
        return;
    s->heard = ear ? mfx_listen : 0u;           /* from the next block on, the other, from a clean state */
    if (ear) {
        s->ear = (struct bq){0};
        s->ez[0][0] = s->ez[0][1] = s->ez[1][0] = s->ez[1][1] = (struct bq_st){0.0f, 0.0f};
    } else
        for (s->primed = 0, i = 0; i <= BRIGHT; i++) s->live[i] = 0;
}

const struct mfx_effect mfx_dereso = {"Resonance remover", sizeof(struct state), process};
