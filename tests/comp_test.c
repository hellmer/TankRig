/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The compressor (examples/tankg_fx/fx_m_comp.c) on a computer, in 128-frame blocks.
 *   cc -O2 -Iexamples/tankg_fx tests/comp_test.c examples/tankg_fx/fx_m_comp.c -lm -o comp_test && ./comp_test
 * The curve is the one on the knobs, to a tenth of a dB; the attack and the release take what they say; a bass's low notes
 * come out clean with the fastest knobs; a note that dies away lasts longer; switched on over a note it does not
 * jump; both sides get one gain; any knobs and any signal stay finite. Exit 0: all passed. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx_multi.h"

#define SR 44118
#define B 128
enum { N = SR * 4 / B * B };
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }

static float x[N], y[N], z[N];
static uint32_t st[64];
static uint16_t par[6] = {1};
static double lin(double db) { return pow(10, db / 20); }
static double dB(double a) { return 20 * log10(a + 1e-30); }
static int raw(double v) { return (int)lrint(1023 * (v < 0 ? 0 : v > 1 ? 1 : v)); }
/* the knobs, in their units */
static void knobs(double thr, double ratio, double att, double rel, double level)
{
    par[1] = (uint16_t)raw((thr + 50) / 50);
    par[2] = (uint16_t)raw(log(ratio / 1.5) / log(20 / 1.5));
    par[3] = (uint16_t)raw(log(att / 0.0005) / log(100));
    par[4] = (uint16_t)raw(log(rel / 0.04) / log(25));
    par[5] = (uint16_t)raw((level + 10) / 40);
}
static void run(float *l, float *r, unsigned n)
{
    struct mfx_knobs k = {par[1] / 1023.0f, par[2] / 1023.0f, par[3] / 1023.0f, par[4] / 1023.0f, 0, par};
    unsigned i;
    memset(st, 0, sizeof st);
    for (i = 0; i < n; i += B) mfx_comp.process(st, l + i, r + i, B, &k);
}
static double peak(const float *a, unsigned from, unsigned to)
{
    double p = 0;
    for (; from < to; from++) p = fmax(p, fabs(a[from]));
    return p;
}
static void sine(float *a, double hz, double amp) { for (unsigned i = 0; i < N; i++) a[i] = (float)(amp * sin(2 * M_PI * hz * i / SR)); }

/* what is not the note itself, against it, in dB: a fit of its sine over the last second */
static double residue(const float *a, double hz)
{
    double ss = 0, cc = 0, sc = 0, s = 0, c = 0, a1, b1, all = 0, off = 0;
    unsigned i;
    for (i = N - SR; i < N; i++) {
        const double u = sin(2 * M_PI * hz * i / SR), v = cos(2 * M_PI * hz * i / SR);
        ss += u * u; cc += v * v; sc += u * v; s += u * a[i]; c += v * a[i];
    }
    a1 = (s * cc - c * sc) / (ss * cc - sc * sc);
    b1 = (c * ss - s * sc) / (ss * cc - sc * sc);
    for (i = N - SR; i < N; i++) {
        const double w = a1 * sin(2 * M_PI * hz * i / SR) + b1 * cos(2 * M_PI * hz * i / SR);
        all += w * w; off += (a[i] - w) * (a[i] - w);
    }
    return 10 * log10(off / all + 1e-20);
}

int main(void)
{
    char line[160];
    unsigned i, k;
    double worst;
    check(mfx_comp.bytes <= sizeof st, "its state fits");
    printf("     %u bytes\n", mfx_comp.bytes);

    /* ---- the curve ---- */
    worst = 0;
    static const double set[][3] = {{-30, 4, 0}, {-50, 20, 30}, {-20, 1.5, -10}, {-10, 8, 6}};
    for (k = 0; k < 4; k++)
        for (double in = -70; in <= 0; in += 5) {
            const double thr = -50 + 50 * raw((set[k][0] + 50) / 50) / 1023.0, over = in - thr;
            const double c = over <= -3 ? 0 : over >= 3 ? over : (over + 3) * (over + 3) / 12;
            const double want = in - c * (1 - 1 / set[k][1]) + set[k][2];
            knobs(set[k][0], set[k][1], 0.005, 0.1, set[k][2]);
            sine(x, 441.18, lin(in));           /* (100 samples a turn: its peaks are samples) */
            run(x, x, N);
            worst = fmax(worst, fabs(dB(peak(x, N - SR, N)) - want));
        }
    snprintf(line, sizeof line, "the curve: within %.3f dB of the knobs (under 0.1)", worst);
    check(worst < 0.1, line);

    /* ---- low notes, with everything as fast as it goes ---- */
    static const double note[] = {30.87, 41.2, 55, 82.41, 220};
    worst = -200;
    for (k = 0; k < 5; k++) {
        double r;
        knobs(-50, 20, 0.0005, 0.04, 20);
        sine(x, note[k], 0.5);
        run(x, x, N);
        r = residue(x, note[k]);
        printf("     %6.2f Hz: %.1f dB\n", note[k], r);
        worst = fmax(worst, r);
    }
    check(worst < -80, "low notes come out clean with the fastest attack and release: distortion under -80 dB");

    /* ---- the times: 20 dB up at 1 s, and back at 2 s ---- */
    for (k = 0; k < 2; k++) {
        const double att = k ? 0.03 : 0.003, rel = k ? 0.5 : 0.1;
        double from, to, ta = 0, tr = 0;
        knobs(-40, 20, att, rel, 0);
        for (i = 0; i < N; i++) x[i] = (float)((i < SR || i >= 2 * SR ? 0.01 : 0.5) * (i & 1 ? 1 : -1));   /* (its level is every sample) */
        memcpy(y, x, sizeof x);
        run(y, y, N);
        from = dB(fabs(y[SR - 9] / x[SR - 9]));   /* (the tick at SR hears what comes) */
        to = dB(fabs(y[2 * SR - 1] / x[2 * SR - 1]));
        for (i = SR; !ta && i < 2 * SR; i++) if (dB(fabs(y[i] / x[i])) < from + 0.632 * (to - from)) ta = (i - SR) / (double)SR;
        for (i = 2 * SR; !tr && i < N; i++) if (dB(fabs(y[i] / x[i])) > to + 0.632 * (from - to)) tr = (i - 2 * SR) / (double)SR;
        snprintf(line, sizeof line, "attack %.0f ms: %.1f; release %.0f ms: %.0f, the 33 to 44 of the peaks included", att * 1e3, ta * 1e3, rel * 1e3, tr * 1e3);
        check(fabs(ta / att - 1) < 0.12 && tr > rel + 0.030 && tr < rel + 0.047, line);
    }

    /* ---- a note that dies away: 12 dB a second ---- */
    knobs(-40, 4, 0.01, 0.2, 12);
    for (i = 0; i < N; i++) x[i] = (float)(0.5 * lin(-12.0 * i / SR) * sin(2 * M_PI * 110 * i / SR));
    memcpy(y, x, sizeof x);
    run(y, y, N);
    {
        const double in = dB(peak(x, SR / 2, SR)) - dB(peak(x, N - SR / 2, N)), out = dB(peak(y, SR / 2, SR)) - dB(peak(y, N - SR / 2, N));
        snprintf(line, sizeof line, "a note that falls %.0f dB falls %.0f", in, out);
        check(out < in / 2.5, line);
    }

    /* ---- switched on over a note, at any point of it, with the level well up ---- */
    worst = -100;
    knobs(-50, 20, 0.05, 0.2, 30);
    for (k = 0; k < 32; k++) {
        double steady;
        for (i = 0; i < N; i++) x[i] = (float)(0.3 * sin(2 * M_PI * 82.41 * i / SR + k * M_PI / 16));
        run(x, x, SR / B * B);
        steady = peak(x, SR / 2, SR);
        worst = fmax(worst, dB(peak(x, 0, SR / 2) / steady));
    }
    snprintf(line, sizeof line, "switched on over a note: %.1f dB over its steady level at most (under 6)", worst);
    check(worst < 6, line);

    /* ---- two sides ---- */
    knobs(-40, 8, 0.002, 0.1, 6);
    sine(x, 110, 0.4);
    for (i = 0; i < N; i++) y[i] = 0.1f * x[i];
    memcpy(z, x, sizeof x);
    run(x, y, N);
    for (i = 0, worst = 0; i < N; i++) worst = fmax(worst, fabs(y[i] - 0.1 * x[i]));
    run(z, z, N);
    check(worst < 1e-6 && !memcmp(x, z, sizeof x), "both sides get one gain, the louder one's; one side alone, bit for bit the same");

    /* ---- anything ---- */
    {
        int finite = 1;
        srand(1);
        for (k = 0; k < 300; k++) {
            const float a = (float)lin(rand() % 160 - 140);
            for (i = 1; i < 6; i++) par[i] = (uint16_t)(rand() % 3 == 0 ? 0 : rand() % 2 ? 1023 : rand() % 1024);
            for (i = 0; i < SR / 4; i++) x[i] = i / 2000 & 1 ? 0.0f : a * ((float)rand() / RAND_MAX * 2 - 1);
            run(x, x, SR / 4 / B * B);
            for (i = 0; i < SR / 4 / B * B; i++) if (!isfinite(x[i]) || fabsf(x[i]) > 40.0f * a) finite = 0;
        }
        check(finite, "any knobs, noise and silence from -140 to +20 dBFS: finite, never over the level knob");
    }
    puts(bad ? "FAIL" : "ok");
    return bad;
}
