/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Silence when nobody plays: a gate on the input that learns the noise by itself, 50 Hz mains hum above all, so it
 * needs no threshold (the block FX_GATE has one, and a louder hum than it holds that gate open).
 *
 * Two detectors open it:
 *   peak   the input's peak, against twice (6 dB over) the learned noise's: at once, for the attack of a note
 *   comb   the input less itself 80 ms before. Whatever repeats at 50 Hz and its multiples cancels, so a note stands out
 *          of a hum louder than itself: it holds the gate open while the note dies away under the hum
 * It closes 60 ms after both have gone quiet, over about 0.1 s.
 *
 * What counts as noise: one second (ten looks of 0.1 s) of a steady level that is either hum (the comb cancels 10 dB or
 * more; under -36 dBFS, within 3 dB) or just faint (under -60 dBFS, within 6 dB). A note is neither: it dies away, and
 * its pitch is not a multiple of 12.5 Hz. The last second of noise heard sets both thresholds, so a new cable, guitar
 * or position is learned in a second.
 *
 * The comb works at an eighth of the rate (5.5 kHz; averaging folds hum onto hum), on 16 bits: 0.9 KiB. */
#include "fx_hum.h"
#include "fx_dsp.h"

#define DEC 8u
#define RING 448u                               /* (more than LAG + 1) */
#define LAG 441u                                /* 80 ms at 44118 / 8 Hz: 441.18 */
#define LAG_F 0.18f
#define SCALE 262144.0f                         /* the ring's full scale: -18 dBFS */
#define LOOK 34u                                /* blocks of 128 in a look: 0.1 s */
#define LOOKS 10u
#define HOLD 20u                                /* blocks: 60 ms */
#define FAINT 0.001f                            /* -60 dBFS */
#define HUM_MAX 0.0158f                         /* -36 dBFS */
#define MIN_PEAK 0.00025f                       /* the least thresholds: -72 dBFS */
#define MIN_COMB 1.5e-8f

volatile uint32_t hum_level;
volatile uint8_t hum_open;

static int16_t ring[RING];
static uint32_t pos, hold, looks_n, blocks;
static float gain = 1.0f, comb;                 /* comb: its mean square, over about 20 ms */
static float thr_peak = FAINT, thr_comb = 5e-7f;   /* until the first second of noise */
static float lk_peak, lk_comb, lk_e, lk_r;      /* this look: the largest peak and comb, energy, what the comb leaves */
static float run_max, run_min, run_comb;        /* the run of steady looks so far */
static uint8_t run_hum;

static void look(void)
{
    const uint8_t hum = lk_r < 0.1f * lk_e;
    const float p = lk_peak;
    float hi = p > run_max ? p : run_max, lo = p < run_min ? p : run_min;
    if (!looks_n || !((hum && run_hum && hi < HUM_MAX && hi < 1.41f * lo) || (hi < FAINT && hi <= 2.0f * lo))) {
        looks_n = 0;                            /* start over from this look */
        hi = lo = p;
        run_comb = 0.0f;
        run_hum = 1;
    }
    run_max = hi;
    run_min = lo;
    run_hum &= hum;
    if (lk_comb > run_comb) run_comb = lk_comb;
    if (++looks_n >= LOOKS) {
        thr_peak = 2.0f * hi > MIN_PEAK ? 2.0f * hi : MIN_PEAK;
        thr_comb = 4.0f * run_comb > MIN_COMB ? 4.0f * run_comb : MIN_COMB;
        hum_level = (uint32_t)(hi * 1e6f);
        looks_n = 0;
    }
    lk_peak = lk_comb = lk_e = lk_r = 0.0f;
}

void hum_process(float *x, uint32_t frames, uint32_t on)
{
    const float up = 1.0f / (0.0005f * MFX_SR), down = 1.0f / (0.03f * MFX_SR);
    float peak = 0.0f, e = 0.0f, r = 0.0f, g = gain;
    uint32_t n, i;
    if (!on && g == 1.0f) {                     /* off: no work at all */
        hum_open = 1;
        return;
    }
    for (n = 0; n + DEC <= frames; n += DEC) {
        float s = 0.0f, o, d;
        uint32_t a, b;
        for (i = 0; i < DEC; i++) {
            const float v = x[n + i], m = v < 0.0f ? -v : v;
            if (m > peak) peak = m;
            s += v;
        }
        s = mfx_clamp(s * (SCALE / (float)DEC), -32000.0f, 32000.0f);
        a = pos >= LAG ? pos - LAG : pos + RING - LAG;
        b = a ? a - 1u : RING - 1u;
        o = (float)ring[a] + LAG_F * (float)(ring[b] - ring[a]);
        ring[pos] = (int16_t)s;
        if (++pos >= RING) pos = 0;
        d = s - o;
        e += s * s;
        r += d * d;
    }
    e *= 1.0f / (SCALE * SCALE);
    r *= 1.0f / (SCALE * SCALE);
    comb += 0.14f * (r * ((float)DEC / (float)frames) - comb);
    lk_e += e;
    lk_r += r;
    if (peak > lk_peak) lk_peak = peak;
    if (comb > lk_comb) lk_comb = comb;
    if (++blocks >= LOOK) { blocks = 0; look(); }

    if (!on || peak > thr_peak || comb > thr_comb)
        hold = HOLD;
    else if (hold)
        hold--;
    hum_open = hold != 0u;
    if (hold) {
        if (g == 1.0f)
            return;                             /* open: nothing to do to the signal */
        for (n = 0; n < frames; n++) {
            g += up * (1.0f - g);
            x[n] *= g;
        }
        gain = g > 0.9999f ? 1.0f : g;
    } else if (g == 0.0f) {                     /* shut */
        for (n = 0; n < frames; n++) x[n] = 0.0f;
    } else {
        for (n = 0; n < frames; n++) {
            g -= down * g;
            x[n] *= g;
        }
        gain = g < 1e-5f ? 0.0f : g;
    }
}
