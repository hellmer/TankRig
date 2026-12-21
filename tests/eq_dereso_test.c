/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The equaliser and the resonance remover (examples/tankg_fx/fx_m_eq.c, fx_m_dereso.c) on a computer.
 *   cc -O2 -Iexamples/tankg_fx tests/eq_dereso_test.c examples/tankg_fx/fx_m_eq.c examples/tankg_fx/fx_m_dereso.c \
 *      -lm -o eq_dereso_test && ./eq_dereso_test
 * Equaliser: each band's response at its extremes (the cookbook filters, fx_biquad.h). Resonance remover: a whistle
 * standing 15 dB out of noise is cut, a note below its range untouched; on noise alone, at its default settings, it
 * hardly cuts. Exit 0: all passed. */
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
    k = (struct mfx_knobs){0.5f, 0.6f, 0.5f, 0.4f, 0};    /* its defaults */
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
    return bad;
}
