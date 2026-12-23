/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The equaliser and the resonance remover (examples/tankg_fx/fx_m_eq.c, fx_m_dereso.c) on a computer.
 *   cc -O2 -Iexamples/tankg_fx tests/eq_dereso_test.c examples/tankg_fx/fx_m_eq.c examples/tankg_fx/fx_m_dereso.c \
 *      -lm -o eq_dereso_test && ./eq_dereso_test
 * Equaliser: each band's response at its extremes (the cookbook filters, fx_biquad.h). Resonance remover: a whistle
 * standing 15 dB out of noise is cut, so is a resonance as wide as a cabinet's (Q 8), a note below its range untouched;
 * on noise alone, at its default settings, it hardly cuts. Its fixed cuts and what it lets be heard alone. Exit 0: all passed. */
#include <complex.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx_multi.h"
#include "fx_biquad.h"

#define SR 44118
#define B 128u
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }

static double resp(struct bq f, double hz)
{
    double complex z = cexp(-I * 2 * M_PI * hz / SR);
    return 20 * log10(cabs((f.b0 + f.b1 * z + f.b2 * z * z) / (1 + f.a1 * z + f.a2 * z * z)));
}

static double tone_db(const float *y, unsigned n, double f)
{
    double re = 0, im = 0;
    for (unsigned i = 0; i < n; i++) {
        double w = 0.5 - 0.5 * cos(2 * M_PI * i / n);
        re += y[i] * w * cos(2 * M_PI * f * i / SR);
        im += y[i] * w * sin(2 * M_PI * f * i / SR);
    }
    return 20 * log10(sqrt(re * re + im * im) + 1e-12);
}

static float noise(void) { return (float)rand() / RAND_MAX * 2.0f - 1.0f; }

int main(void)
{
    enum { N = SR * 2 / B * B };
    static float x[N], y[N];
    static char st[8192];
    struct mfx_knobs k;
    char line[120];
    unsigned i, b;
    double d;

    /* the equaliser's bands */
    d = resp(bq_design(1, 100, 15, 0), 20);
    check(fabs(d - 15) < 0.3, "eq: lows +15 dB well below 100 Hz");
    d = resp(bq_design(0, 1000, -15, 0.9f), 1000);
    check(fabs(d + 15) < 0.1, "eq: mids -15 dB at their frequency");
    d = resp(bq_design(2, 3500, 15, 0), 15000);
    check(fabs(d - 15) < 0.5, "eq: highs +15 dB at 15 kHz");
    d = resp(bq_design(0, 1000, 0, 0.9f), 1000);
    check(fabs(d) < 0.01, "eq: flat at 0 dB");
    check(mfx_eq.bytes <= sizeof st && mfx_dereso.bytes <= sizeof st, "both states fit");
    {   /* the block itself: its defaults flat; then the lows full up (shelf at 100 Hz), bell 1 at 1 kHz full down */
        static const double f[3] = {50, 1000, 6000}, want[2][3] = {{0, 0, 0}, {13.7, -15, 0}};
        static uint16_t prm[2][12] = {{0, 438, 512, 427, 512, 375, 725, 512, 375, 662, 512, 512},
                                      {0, 438, 1023, 587, 0, 375, 725, 512, 375, 1023, 512, 512}};
        unsigned c, j;
        for (c = 0; c < 2; c++)
            for (j = 0; j < 3; j++) {
                for (i = 0; i < N; i++) x[i] = 0.1f * sinf(2 * 3.14159265f * f[j] * i / SR);
                memcpy(y, x, sizeof x);
                memset(st, 0, sizeof st);
                k = (struct mfx_knobs){0};
                k.p = prm[c];
                prm[1][9] = 0;                  /* (highs at 12 kHz, 0 dB: the 6 kHz probe stays flat) */
                prm[1][10] = 512;
                for (i = 0; i < N; i += B) mfx_eq.process(st, y + i, y + i, B, &k);
                d = tone_db(y + SR, SR / 2, f[j]) - tone_db(x + SR, SR / 2, f[j]);
                snprintf(line, sizeof line, "eq block, %s: %.0f Hz %+.2f dB (%+.1f expected)", c ? "moved" : "defaults",
                         f[j], d, want[c][j]);
                check(fabs(d - want[c][j]) < (c ? 0.6 : 0.05), line);
            }
    }

    /* the resonance remover */
    static uint16_t none[19] = {1, 512, 600, 600, 400, 1023, 344, 0, 492, 0, 640, 0, 770, 0, 520, 520, 520, 520, 0};
    srand(2);
    {
        float lp = 0;
        for (i = 0; i < N; i++) {
            float w = noise();
            lp += 0.05f * (w - lp);
            x[i] = 0.3f * lp + 0.05f * w + 0.06f * sinf(2 * 3.14159265f * 5300.0f * i / SR) +
                   0.1f * sinf(2 * 3.14159265f * 220.0f * i / SR);
        }
    }
    memcpy(y, x, sizeof x);
    memset(st, 0, sizeof st);
    k = (struct mfx_knobs){0.5f, 0.6f, 0.5f, 0.4f, 0, none};    /* its defaults, no fixed cuts */
    for (i = 0; i < N; i += B) mfx_dereso.process(st, y + i, y + i, B, &k);
    d = tone_db(y + SR, SR / 2, 5300) - tone_db(x + SR, SR / 2, 5300);
    snprintf(line, sizeof line, "remover: a whistle at 5.3 kHz cut by %.1f dB (8 or more)", -d);
    check(d < -8.0, line);
    d = tone_db(y + SR, SR / 2, 220) - tone_db(x + SR, SR / 2, 220);
    snprintf(line, sizeof line, "remover: a note at 220 Hz (below its range) moved %.2f dB", d);
    check(fabs(d) < 0.2, line);
    for (b = 1, i = 0; i < N; i++) if (!isfinite(y[i])) b = 0;
    check(b, "remover: finite");
    for (i = 0; i < N; i++) y[i] = 0.2f * noise();
    memcpy(x, y, sizeof y);
    memset(st, 0, sizeof st);
    for (i = 0; i < N; i += B) mfx_dereso.process(st, y + i, y + i, B, &k);
    {
        double ex = 0, ey = 0;
        for (i = SR; i < N; i++) { ex += (double)x[i] * x[i]; ey += (double)y[i] * y[i]; }
        d = 10 * log10(ey / ex);
        snprintf(line, sizeof line, "remover: white noise alone, at its defaults, loses %.2f dB (under 0.3)", -d);
        check(d > -0.3, line);
    }
    {   /* noise through a resonance of 12 dB, Q 8, at 3.2 kHz */
        struct bq f = bq_design(0, 3200, 12, 8);
        struct bq_st z = {0, 0};
        double ex = 0, ey = 0;
        srand(4);
        for (i = 0; i < N; i++) y[i] = x[i] = bq_run(&f, &z, 0.1f * noise());
        memset(st, 0, sizeof st);
        for (i = 0; i < N; i += B) mfx_dereso.process(st, y + i, y + i, B, &k);
        for (d = 3000; d < 3400; d += 5) {      /* (noise: the power over the peak's width) */
            ex += pow(10, tone_db(x + SR, SR / 2, d) / 10);
            ey += pow(10, tone_db(y + SR, SR / 2, d) / 10);
        }
        d = 10 * log10(ey / ex);
        snprintf(line, sizeof line, "remover: a resonance (12 dB, Q 8, 3.2 kHz) cut by %.1f dB (2 or more)", -d);
        check(d < -2.0, line);
    }
    {   /* a fixed cut: 12 dB at 2 kHz, Q 5, the automatic one off; then moved while it plays; then listening */
        static uint16_t p[19];
        const double u = log(2000 / 100.0) / log(120);
        double at, off, jump = 0;
        memcpy(p, none, sizeof p);
        p[6] = (uint16_t)lrint(1023 * u); p[7] = 512;
        k = (struct mfx_knobs){0.5f, 0, 0.5f, 0.4f, 0, p};
        for (b = 0; b < 2; b++) {
            const double f = b ? 1000 : 2000;
            for (i = 0; i < N; i++) y[i] = x[i] = 0.2f * sinf(2 * 3.14159265f * f * i / SR);
            memset(st, 0, sizeof st);
            for (i = 0; i < N; i += B) mfx_dereso.process(st, y + i, y + i, B, &k);
            d = tone_db(y + SR, SR / 2, f) - tone_db(x + SR, SR / 2, f);
            if (b) off = d; else at = d;
        }
        snprintf(line, sizeof line, "remover: a fixed cut of 12 dB at 2 kHz: %.1f dB there, %.1f at 1 kHz", at, off);
        check(fabs(at + 12) < 0.3 && off > -0.6 && off < 0.05, line);
        for (i = 0; i < N; i++) y[i] = 0.2f * sinf(2 * 3.14159265f * 300 * i / SR);
        memset(st, 0, sizeof st);
        for (i = 0; i < N; i += B) {            /* the cut jumps to 300 Hz, 24 dB down, and back */
            const int on = i / B / 100 & 1;
            p[6] = on ? 235 : 640; p[7] = on ? 1023 : 0;
            mfx_dereso.process(st, y + i, y + i, B, &k);
        }
        for (i = 2; i < N; i++) if (fabs(y[i] - 2 * y[i - 1] + y[i - 2]) > jump) jump = fabs(y[i] - 2 * y[i - 1] + y[i - 2]);
        d = 0.2 * pow(2 * 3.14159265 * 300 / SR, 2);
        snprintf(line, sizeof line, "remover: a fixed cut that jumps does not click (corner %.1f times the note's)", jump / d);
        check(jump < 2.5 * d, line);
        memcpy(p, none, sizeof p);
        for (i = 0; i < N; i++) x[i] = y[i] = 0.2f * sinf(2 * 3.14159265f * 82.4f * i / SR) + 0.02f * sinf(2 * 3.14159265f * 2000 * i / SR);
        memset(st, 0, sizeof st);
        jump = 0;
        for (i = 0; i < N; i += B) {
            mfx_listen = i > SR / 2 && i < SR * 7 / 4 ? (uint8_t)lrint(1 + 126 * u) : 0;
            mfx_dereso.process(st, y + i, y + i, B, &k);
        }
        at = tone_db(y + SR, SR / 2, 2000) - tone_db(x + SR, SR / 2, 2000);
        off = tone_db(y + SR, SR / 2, 82.4) - tone_db(x + SR, SR / 2, 82.4);
        snprintf(line, sizeof line, "remover: listening at 2 kHz: %+.1f dB there, %.0f at the bass's low E", at, off);
        check(fabs(at - 6) < 0.6 && off < -50, line);
        for (b = 1, i = N - B * 20; i < N; i++) if (fabs(y[i] - x[i]) > 1e-6) b = 0;
        check(b, "remover: as it was after listening");
        mfx_listen = 0;
        {   /* each cut its own width: 12 dB at 1 and 4 kHz, Q 1.5 and 16; heard a third of an octave away. And the highs back */
            static const double f[5] = {1000, 1260, 5040, 300, 10000}, want[2][5] = {{-12, -7.8, -0.5, -0.7, 0}, {0.2, 0.4, 10.5, 0, 11.9}};
            for (b = 0; b < 10; b++) {
                const unsigned hi = b / 5;
                memcpy(p, none, sizeof p);
                if (hi) p[18] = 1023;
                else { p[6] = (uint16_t)lrint(1023 * log(10) / log(120)); p[7] = p[9] = 512; p[8] = (uint16_t)lrint(1023 * log(40) / log(120)); p[14] = 0; p[15] = 1023; }
                for (i = 0; i < N; i++) y[i] = x[i] = 0.1f * sinf(2 * 3.14159265f * f[b % 5] * i / SR);
                memset(st, 0, sizeof st);
                for (i = 0; i < N; i += B) mfx_dereso.process(st, y + i, y + i, B, &k);
                d = tone_db(y + SR, SR / 2, f[b % 5]) - tone_db(x + SR, SR / 2, f[b % 5]);
                snprintf(line, sizeof line, "remover, %s: %.0f Hz %+.2f dB (%+.1f expected)", hi ? "highs back, all of it" : "Q 1.5 at 1 kHz, 16 at 4", f[b % 5], d, want[hi][b % 5]);
                check(fabs(d - want[hi][b % 5]) < 0.2, line);
            }
        }
    }
    return bad;
}
