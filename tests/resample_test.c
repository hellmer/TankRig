/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 44.1 -> 48 -> 44.1 kHz on a computer: tones and blocks of changing size come back as one delayed tone.
 *   gcc -m32 -O2 -fsanitize=address,undefined -I. tests/resample_test.c -o /tmp/rs_test -lm && /tmp/rs_test */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef RS
#define RS "examples/tankg_fx/fx_resample.c"
#endif
#define sinpi rs_sinpi                          /* (newer math.h has its own) */
#define cospi rs_cospi
#include RS

static uint32_t made;
static void same(float *y, uint32_t n, void *arg) { (void)y; (void)arg; assert(n <= 160); made += n; }
/* the gain and what is left without the tone (dB), over the second half; vary: blocks of 1..128 */
static double tone(double hz, double amp, int vary, double *gain, double *delay)
{
    enum { N = 128 * 300 };
    static float x[N];
    double w = 2 * M_PI * round(hz * (N / 2) / 44100) / (N / 2), c = 0, s = 0, e = 0;
    uint32_t i, n;
    for (i = 0; i < N; i++) x[i] = (float)(amp * sin(w * i));
    rs_reset();
    made = 0;
    for (i = 0; i < N; i += n) {
        n = vary ? 1 + (uint32_t)rand() % 128 : 128;
        if (n > N - i) n = N - i;
        rs_process(x + i, n, same, 0);
    }
    assert(fabs(made - N * 160.0 / 147) < 12);
    for (i = N / 2; i < N; i++) { s += x[i] * sin(w * i); c += x[i] * cos(w * i); }
    s /= N / 4; c /= N / 4;
    for (i = N / 2; i < N; i++) e += pow(x[i] - s * sin(w * i) - c * cos(w * i), 2);
    *gain = 20 * log10(sqrt(s * s + c * c) / amp);
    *delay = fmod(-atan2(c, s) / w * 1000 / 44100 + 1e3 / hz, 1e3 / hz);
    return 10 * log10(e / (N / 4) / (amp * amp) + 1e-30);
}
int main(void)
{
    static const double hz[] = {82.4, 440, 1000, 5000, 10000, 15000};
    double g, d, r;
    int v;
    uint32_t i;
    rs_attach(malloc(rs_bytes));
    for (v = 0; v < 2; v++)
        for (i = 0; i < 6; i++) {
            r = tone(hz[i], 0.5, v, &g, &d);
            printf("%s %7.1f Hz: gain %6.3f dB, rest %6.1f dB, delay %.3f ms\n", v ? "vary" : "128 ", hz[i], g, r, d);
#ifndef SHOW
            assert(fabs(g) < 0.5 && r < -58);
#endif
        }
    r = tone(1000, 20.0, 0, &g, &d);            /* (far over full scale) */
    printf("20x: gain %.3f dB, rest %.1f dB\n", g, r);
    return 0;
}
