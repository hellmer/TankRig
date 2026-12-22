/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The idle-noise remover (examples/tankg_fx/fx_hum.c) on a computer.
 *   cc -O2 -Iexamples/tankg_fx tests/hum_test.c examples/tankg_fx/fx_hum.c -lm -o /tmp/hum_test && /tmp/hum_test
 * Exit 0: all passed. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "fx_hum.h"

#define SR 44118.0
#define B 128
static int bad;
static double t;                                /* the time, running on through the tests */
static double mains = 50.0, hum_db = -44.0, hiss = 0.00015;
static void check(int ok, const char *what, double v) { printf("%s %s (%.2f)\n", ok ? "ok  " : "FAIL", what, v); bad |= !ok; }

static double hum(double u)                     /* mains with a buzz: harmonics up to 1 kHz; peak near hum_db */
{
    double s = 0;
    int k;
    for (k = 1; k <= 20; k++) s += sin(2 * M_PI * mains * k * u + k * k) / (k == 2 ? 1.5 : k);
    return s * pow(10, hum_db / 20) / 2.6 + hiss * (2.0 * rand() / RAND_MAX - 1);
}

/* secs of hum plus a note (f 0: none; its level at the start and its decay in dB/s). In: the RMS out over in, in dB,
 * over the last `tail` seconds; closed_at: when the output first fell 40 dB under the input for good */
static double play(double secs, double f, double lev_db, double decay, double tail, uint32_t on, double *closed_at, double *first)
{
    float x[B], y[B];
    double in = 0, out = 0, u = 0, last_open = 0;
    int i, k;
    if (first) *first = -1;
    while (u < secs) {
        double pi = 0, po = 0;
        for (i = 0; i < B; i++, t += 1 / SR, u += 1 / SR) {
            double v = hum(t), a = pow(10, (lev_db - decay * u) / 20);
            if (f > 0) for (k = 1; k <= 5; k++) v += a * sin(2 * M_PI * f * k * u) / (k * 1.5);
            x[i] = y[i] = (float)v;
        }
        hum_process(y, B, on);
        for (i = 0; i < B; i++) { pi += x[i] * x[i]; po += y[i] * y[i]; }
        if (po > pi * 1e-4) last_open = u;
        if (first && *first < 0 && po > 0.5 * pi) *first = u;
        if (u > secs - tail) { in += pi; out += po; }
    }
    if (closed_at) *closed_at = last_open;
    return 10 * log10((out + 1e-20) / (in + 1e-20));
}

int main(void)
{
    static const double notes[] = {30.87, 41.2, 49.0, 55.0, 61.74, 73.42, 82.41, 98.0, 110.0, 146.83, 196.0, 246.94, 293.66, 587.33};
    static const double levels[] = {-70, -60, -52, -44, -38};
    static const double freqs[] = {49.95, 50.0, 50.05};
    unsigned i, j;
    double c, f, w;
    char s[96];
    for (i = 0; i < 5; i++)
        for (j = 0; j < 3; j++) {
            hum_db = levels[i]; mains = freqs[j];
            play(3, 0, 0, 0, 1, 1, 0, 0);
            snprintf(s, sizeof s, "hum at %.0f dBFS, %.2f Hz: silent", hum_db, mains);
            w = play(20, 0, 0, 0, 20, 1, 0, 0);
            check(w < -60, s, w);
        }
    mains = 50.02; hum_db = -44;
    for (i = 0; i < sizeof notes / sizeof *notes; i++) {   /* a note from -12 dBFS, 10 dB/s: how far down it is heard */
        play(3, 0, 0, 0, 1, 1, 0, 0);
        play(6, notes[i], -12, 10, 1, 1, &c, &f);
        snprintf(s, sizeof s, "%.2f Hz over a -44 dBFS hum: heard down to, dBFS", notes[i]);
        check(-12 - 10 * c < -44, s, -12 - 10 * c);
        check(f >= 0 && f < 0.006, "   its attack passes within, s", f);
    }
    for (i = 0; i < sizeof notes / sizeof *notes; i++) {   /* a long steady note stays open */
        play(3, 0, 0, 0, 1, 1, 0, 0);
        w = play(8, notes[i], -20, 1.5, 7, 1, &c, 0);
        snprintf(s, sizeof s, "%.2f Hz held 8 s at 1.5 dB/s: whole", notes[i]);
        check(w > -0.05, s, w);
    }
    hum_db = -60; play(5, 0, 0, 0, 1, 1, 0, 0);
    hum_db = -42;                               /* the cable moves: learned again */
    w = play(4, 0, 0, 0, 1.5, 1, &c, 0);
    check(w < -60, "a louder hum all of a sudden: silent again", w);
    check(c < 2.5, "   after, s", c);
    w = play(3, 0, 0, 0, 2, 0, 0, 0);
    check(w > -0.01, "switched off: passes whole", w);
    return bad;
}
