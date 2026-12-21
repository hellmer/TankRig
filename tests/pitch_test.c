/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors
 * The pitch shifter's high quality mode on the computer: notes and a fifth, shifted, from very quiet to far too loud.
 * What is not at the shifted notes' harmonics must stay well below them.
 *
 *   cc -O2 -g -fsanitize=address,undefined -fno-sanitize=shift -Iexamples/tankg_fx tests/pitch_test.c -lm -o /tmp/pt && /tmp/pt
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../examples/tankg_fx/fx_pitch.c"

#define SR 44100
#define N (SR * 3 / 128 * 128)
#define H 8

/* dB between the shifted partials (least squares, the last second) and the rest */
static double clean(const float *x, const double *f, int nf)
{
    static double e[SR];
    double all = 0, rest = 0, w = 0;
    int i, k, pass;
    for (i = 0; i < SR; i++) { e[i] = x[N - SR + i]; all += e[i] * e[i]; w += .5 - .5 * cos(2 * M_PI * i / SR); }
    for (pass = 0; pass < 6; pass++)
        for (k = 0; k < nf; k++) {
            double c = 0, s = 0;
            for (i = 0; i < SR; i++) {
                const double g = .5 - .5 * cos(2 * M_PI * i / SR), p = 2 * M_PI * f[k] * i / SR;
                c += g * e[i] * cos(p); s += g * e[i] * sin(p);
            }
            for (i = 0; i < SR; i++) { const double p = 2 * M_PI * f[k] * i / SR; e[i] -= 2 * (c * cos(p) + s * sin(p)) / w; }
        }
    for (i = 0; i < SR; i++) rest += e[i] * e[i];
    return 10 * log10(all / (rest + 1e-30));
}

int main(void)
{
    static const struct { double f[2]; int semis; double amp, least; } T[] = {
        {{82.41, 0}, 12, .3, 30}, {{82.41, 0}, -12, .3, 30}, {{220, 0}, 7, .3, 30}, {{659.3, 0}, -5, .3, 30},
        {{82.41, 123.47}, 7, .3, 15}, {{41.2, 0}, 12, .3, 30}, {{41.2, 61.73}, 12, .3, 15}, {{55, 73.42}, 12, .3, 15}, {{41.2, 61.73}, 24, .3, 10},
        {{110, 0}, 24, .3, 30}, {{110, 0}, -24, .3, 30}, {{220, 0}, 0, .3, 30},
        {{220, 0}, 5, .003, 30}, {{220, 0}, 5, 5, 25}, {{220, 0}, 5, 400, -99}};
    static float x[N];
    float *mem = aligned_alloc(16, (pitch_bytes + 15) & ~15u);
    int t, i, k, bad = 0;
    for (t = 0; t < (int)(sizeof T / sizeof *T); t++) {
        const double r = pow(2, T[t].semis / 12.);
        double f[2 * H], got;
        int nf = 0;
        for (i = 0; i < N; i++) x[i] = 0;
        for (k = 0; k < 2 * H; k++) {
            const double a = T[t].f[k / H] * (k % H + 1);
            if (a == 0) continue;
            f[nf++] = a * r;
            for (i = 0; i < N; i++) x[i] += (float)(T[t].amp / 2 / (k % H + 1) * sin(2 * M_PI * a * i / SR + k));
        }
        pitch_attach(mem);
        for (i = 0; i < N; i += 128) {
            pitch_hq(x + i, 128, (float)r, 1.0f);
            if (i / 128 % 7 == 6) pitch_hq_detect();
        }
        for (i = 0; i < N; i++) if (!(fabsf(x[i]) < 1000)) { printf("not a number, or far too large\n"); bad = 1; break; }
        got = clean(x, f, nf);
        printf("%6.1f %6.1f Hz %+3d, level %g: %.1f dB (at least %g)\n", T[t].f[0], T[t].f[1], T[t].semis, T[t].amp, got, T[t].least);
        if (!(got >= T[t].least)) bad = 1;
    }
    free(mem);
    puts(bad ? "FAILED" : "ok");
    return bad;
}
