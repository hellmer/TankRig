/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The tuner and the hum of 50 Hz mains: hum alone, with some noise, is no note; the notes by it, the bass's low G above
 * all, still read right, and any note over -30 dBFS, 50 Hz too:
 *   gcc -O2 -Iexamples/tankg_fx tests/tuner_hum_test.c -lm -o /tmp/tuner_hum_test && /tmp/tuner_hum_test */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "fx_tuner.c"

static long k;

/* 2 s of a note (peak in dBFS, or none: f 0) with hum and noise: the readings from 0.4 s on, by kind */
static void play(double f, double db, double hum, double noise, int *right, int *wrong, int *none)
{
    const long k0 = k;
    const double amp = pow(10.0, db / 20.0) / 1.6;
    float x[128];
    *right = *wrong = *none = 0;
    while (k - k0 < 88200) {
        int i, h;
        for (i = 0; i < 128; i++, k++) {
            double v = 0.0;
            for (h = 1; f > 0.0 && h < 7; h++) v += amp * sin(2.0 * M_PI * f * h * k / 44118.0 + h) / h;
            for (h = 1; h < 6; h++) v += hum * sin(2.0 * M_PI * 50.03 * h * k / 44118.0 + h) / h;
            x[i] = (float)(v + noise * (2.0 * rand() / RAND_MAX - 1.0));
        }
        tuner_feed(x, 128);
        tuner_detect((uint32_t)(k * 1000 / 44118));
        if (k - k0 < 17640) continue;
        if (!tuner_chz) ++*none;
        else if (f > 0.0 && fabs(1200.0 * log2(tuner_chz / 100.0 / f)) < 3.0) ++*right;
        else ++*wrong;
    }
}

int main(void)
{
    static const double hums[] = {0.002, 0.004, 0.006, 0.01}, noises[] = {0.0, 0.0003, 0.001};
    static const double notes[] = {30.87, 41.2, 46.25, 48.44, 49.0, 49.48, 50.03, 51.91, 55.0, 73.42, 98.0, 99.9, 110.0};
    int bad = 0, r, w, n;
    unsigned i, j;
    for (i = 0; i < sizeof hums / sizeof *hums; i++)
        for (j = 0; j < sizeof noises / sizeof *noises; j++) {
            play(110.0, -12.0, hums[i], noises[j], &r, &w, &n);   /* (from a note into the hum) */
            play(0.0, 0.0, hums[i], noises[j], &r, &w, &n);
            if (r || w) { bad++; printf("hum %.3f noise %.4f: read as a note\n", hums[i], noises[j]); }
        }
    for (i = 0; i < sizeof notes / sizeof *notes; i++) {
        static const double levels[] = {-12.0, -20.0, -28.0, -36.0, -40.0};
        for (j = 0; j < sizeof levels / sizeof *levels; j++) {
            const double from50 = fabs(1200.0 * log2(notes[i] / (notes[i] > 70.0 ? 100.0 : 50.0)));
            if (levels[j] < -30.0 && from50 < 25.0) continue;     /* (quiet and on the mains' pitch: taken for hum) */
            play(0.0, 0.0, 0.0, 0.0, &r, &w, &n);
            play(notes[i], levels[j], 0.0, 0.0003, &r, &w, &n);
            if (w || n) { bad++; printf("%.2f Hz at %.0f dBFS: %d right, %d wrong, %d none\n", notes[i], levels[j], r, w, n); }
        }
    }
    puts(bad ? "FAILED" : "ok");
    return bad != 0;
}
