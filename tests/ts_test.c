/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The Tube Screamer (examples/tankg_fx/fx_m_ts.c) on a computer, in 128-frame blocks.
 *   cc -O2 -Iexamples/tankg_fx tests/ts_test.c examples/tankg_fx/fx_m_ts.c examples/tankg_fx/fx_twice.c -lm -o ts_test && ./ts_test
 * Any knobs stay finite and below 4 (with the mix half way and all of the loudest square wave); both sides the same as one; silence after a note; a high note's harmonics folding
 * back (aliasing) far under it; the mix all clean is the input, late and nothing else, and half way it has no holes.
 * How close it is to its circuit: tests/ts_spice.py. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fx_multi.h"

#define SR 44118
#define B 128
#define LATE 19
enum { N = SR / B * B, M = 4096 };
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static float x[N], y[N], z[N];
static float st[1024];

static void run(float drive, float tone, float level, float mix, int two)
{
    struct mfx_knobs k = {drive, tone, level, mix, 0, 0};
    unsigned i;
    memset(st, 0, sizeof st);
    memcpy(y, x, sizeof x);
    memcpy(z, x, sizeof x);
    for (i = 0; i < N; i += B) mfx_ts.process(st, y + i, two ? z + i : y + i, B, &k);
}
static float peak(const float *a, unsigned from) { float p = 0; for (; from < N; from++) if (!(fabsf(a[from]) <= p)) p = fabsf(a[from]); return p; }
static void sine(double hz, double amp) { for (unsigned i = 0; i < N; i++) x[i] = (float)(amp * sin(2 * M_PI * hz * i / SR)); }

/* what is on no harmonic of f, up to 16 kHz, against the whole, in dB */
static double alias_db(const float *a, double f)
{
    double all = 0, off = 0;
    for (unsigned b = 1; b < M / 2; b++) {
        double re = 0, im = 0, w = 2 * M_PI * b / M, hz = (double)b * SR / M, h = hz / f;
        for (unsigned i = 0; i < M; i++) {
            const double v = a[i] * (0.5 - 0.5 * cos(2 * M_PI * i / M));
            re += v * cos(w * i); im += v * sin(w * i);
        }
        all += re * re + im * im;
        if (hz < 16000 && fabs(h - floor(h + 0.5)) * f > 40) off += re * re + im * im;
    }
    return 10 * log10(off / all);
}

int main(void)
{
    const float knob[3] = {0, 0.5f, 1};
    char t[160];
    unsigned a, b, c, i;
    float top = 0;
    int alike = 1;
    snprintf(t, sizeof t, "its state fits: %u bytes", mfx_ts.bytes); check(mfx_ts.bytes <= sizeof st, t);
    for (a = 0; a < 3; a++) for (b = 0; b < 3; b++) for (c = 0; c < 3; c++) {
        for (i = 0; i < N; i++) x[i] = (i < N / 2 ? 1.0f : 0.02f) * (i / 268 & 1 ? 1.0f : -1.0f);     /* a square, as loud as it goes */
        run(knob[a], knob[b], 1, knob[c], 1);
        top = fmaxf(top, isfinite(peak(y, 0)) ? peak(y, 0) : 1e9f);
        if (memcmp(y, z, sizeof y)) alike = 0;
    }
    snprintf(t, sizeof t, "any knobs: finite, %.2f at most (under 4)", top); check(top < 4, t);
    check(alike, "both sides alike");

    sine(41.2, 0.5); memset(x + N / 10, 0, sizeof x - N / 10 * sizeof *x);
    run(1, 0.5f, 1, 1, 0);
    check(peak(y, N * 9 / 10) == 0, "silence after a note");

    for (i = 0; i < 3; i++) {
        static const double amp[3] = {0.05, 0.2, 0.5};
        double d;
        sine(2489, amp[i]); run(1, 1, 1, 1, 0);
        d = alias_db(y + N - M, 2489);
        snprintf(t, sizeof t, "a high D# at %.2f, full drive and tone: aliasing %.1f dB (under -45)", amp[i], d); check(d < -45, t);
    }

    sine(110, 0.3); run(0.5f, 0.5f, 0.7f, 0, 0);
    for (i = LATE, top = 0; i < N; i++) top = fmaxf(top, fabsf(y[i] - x[i - LATE]));
    check(top == 0, "the mix all clean: the input, 19 samples late");
    {                                           /* quiet, so both are linear: no note much quieter than the clean alone */
        double low = 1e9, at = 0, hz;
        for (hz = 40; hz < 12000; hz *= 1.12) {
            double r;
            sine(hz, 0.001); run(0, 0.5f, 0.5f, 0.5f, 0);
            r = 20 * log10(peak(y, N / 2) / 0.001);
            if (r < low) { low = r; at = hz; }
        }
        snprintf(t, sizeof t, "the mix half way: %.1f dB at the lowest, %.0f Hz (over -6)", low, at); check(low > -6, t);
    }
    puts(bad ? "FAIL" : "ok");
    return bad;
}
