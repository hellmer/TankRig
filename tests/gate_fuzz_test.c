/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The noise gate and the fuzz (examples/tankg_fx/fx_m_gate.c, fx_m_fuzz.c) on a computer, in 128-frame blocks.
 *   cc -O2 -Iexamples/tankg_fx tests/gate_fuzz_test.c examples/tankg_fx/fx_m_gate.c examples/tankg_fx/fx_m_fuzz.c \
 *      examples/tankg_fx/fx_twice.c -lm -o gate_fuzz_test && ./gate_fuzz_test
 * Gate: the hiss between notes goes down by what the knob says; a note, a low B (31 Hz) ringing out included,
 * passes whole and does not chatter. Fuzz: both kinds, every knob at 0, in between and at 1, stay finite and
 * below +-2 (the Big Muff 5: its tone control lifts the highs well over its lows); a high note's harmonics folding back
 * (aliasing) stay far under the note, below 16 kHz (over it is the half-band's slope). Exit 0: all passed.
 * How close the Big Muff is to its circuit: tests/muff_spice.py. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx_multi.h"

#define SR 44118
#define B 128
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }

static void run(const struct mfx_effect *e, void *st, float *x, unsigned n, struct mfx_knobs k, int stereo)
{
    static float r[B];
    unsigned i;
    for (i = 0; i < n; i += B) {
        unsigned m = n - i < B ? n - i : B;
        if (stereo) { memcpy(r, x + i, m * sizeof *r); e->process(st, x + i, r, m, &k); }
        else e->process(st, x + i, x + i, m, &k);
    }
}

static float noise(void) { return (float)rand() / RAND_MAX * 2.0f - 1.0f; }

static double rms(const float *x, unsigned a, unsigned b)
{
    double s = 0;
    for (unsigned i = a; i < b; i++) s += (double)x[i] * x[i];
    return sqrt(s / (b - a));
}

static void gate(void)
{
    enum { N = SR * 4 };
    static float x[N], y[N];
    static char st[64];
    struct mfx_knobs k = {0.5f, 0.2f, 1.0f, 0.0f, 0.0f};   /* -55 dBFS, a short release, 90 dB down */
    unsigned i, chatter = 0;
    float prev = 1.0f;
    for (i = 0; i < N; i++) {                   /* hiss at -75 dBFS; a B0 from 1 s, falling 40 dB over 2 s */
        float t = (float)i / SR, env = t >= 1.0f && t < 3.0f ? 0.3f * powf(10.0f, -2.0f * (t - 1.0f) / 2.0f) : 0.0f;
        x[i] = 0.00018f * noise() + env * sinf(2.0f * 3.14159265f * 30.87f * t);
    }
    memcpy(y, x, sizeof x);
    memset(st, 0, sizeof st);
    run(&mfx_gate, st, y, N, k, 0);
    check(rms(y, SR / 2, SR) < rms(x, SR / 2, SR) * 1e-3, "gate: the hiss alone 60 dB down or more");
    check(fabs(rms(y, SR + SR / 10, 2 * SR) / rms(x, SR + SR / 10, 2 * SR) - 1.0) < 0.01, "gate: the low B passes whole");
    for (i = SR + SR / 20; i < SR * 29 / 10; i += 64) {     /* while the note is above the threshold, no dips */
        float g = fabsf(x[i]) > 1e-4f ? y[i] / x[i] : prev;
        if (g < 0.95f) chatter++;
        prev = g;
    }
    check(chatter == 0, "gate: no chatter on the B ringing out (down to -40 dB)");
    check(rms(y, SR * 7 / 2, N) < rms(x, SR * 7 / 2, N) * 1e-3, "gate: closed again after the note");
    memcpy(y, x, sizeof x);
    memset(st, 0, sizeof st);
    k.b = 0.0f;                                 /* closes only 10 dB */
    run(&mfx_gate, st, y, N, k, 1);
    check(fabs(rms(y, SR / 2, SR) / rms(x, SR / 2, SR) - 0.316) < 0.02, "gate: 'how far' at 0 closes 10 dB");
}

/* the energy not on a harmonic of f (what aliasing adds), against the whole, in dB: a DFT at each bin */
static double alias_db(const float *y, unsigned n, double f)
{
    double all = 0, off = 0;
    for (unsigned b = 1; b < n / 2; b++) {              /* (all: the whole band; off: up to 16 kHz) */
        double re = 0, im = 0, w = 2 * M_PI * b / n, hz = (double)b * SR / n, h = hz / f;
        for (unsigned i = 0; i < n; i++) {
            double win = 0.5 - 0.5 * cos(2 * M_PI * i / n);
            re += y[i] * win * cos(w * i); im += y[i] * win * sin(w * i);
        }
        all += re * re + im * im;
        if (hz < 16000.0 && fabs(h - floor(h + 0.5)) * f > 40.0) off += re * re + im * im;
    }
    return 10 * log10(off / all);
}

static void fuzz(void)
{
    enum { N = SR, M = 4096 };
    static float x[N];
    static char st[2048];
    const float knob[3] = {0.0f, 0.5f, 1.0f};
    unsigned kind, a, b, c, i;
    char line[96];
    check(mfx_fuzz.bytes <= sizeof st, "fuzz: its state fits");
    for (kind = 0; kind < 2; kind++) {
        float worst = 0;
        int finite = 1;
        for (a = 0; a < 3; a++) for (b = 0; b < 3; b++) for (c = 0; c < 3; c++) {
            struct mfx_knobs k = {knob[a], knob[b], knob[c], kind ? 0.75f : 0.25f, 0};
            for (i = 0; i < N; i++) x[i] = (i < N / 2 ? 0.9f : 0.02f) * sinf(2 * 3.14159265f * 82.4f * i / SR) + 0.001f * noise();
            memset(st, 0, sizeof st);
            run(&mfx_fuzz, st, x, N, k, 1);
            for (i = 0; i < N; i++) { if (!isfinite(x[i])) finite = 0; if (fabsf(x[i]) > worst) worst = fabsf(x[i]); }
        }
        snprintf(line, sizeof line, "fuzz (%s): finite, peak %.2f under %d", kind ? "Fuzz Face" : "Big Muff", worst, kind ? 2 : 5);
        check(finite && worst < (kind ? 2.0f : 5.0f), line);
        {                                         /* a note, then nothing: true silence, or NAM behind it would not rest */
            struct mfx_knobs k = {1.0f, 0.5f, 1.0f, kind ? 0.75f : 0.25f, 0};
            float left = 0;
            for (i = 0; i < N; i++) x[i] = i < N / 10 ? 0.5f * sinf(2 * 3.14159265f * 41.2f * i / SR) : 0.0f;
            memset(st, 0, sizeof st);
            run(&mfx_fuzz, st, x, N, k, 0);
            for (i = N * 9 / 10; i < N; i++) if (fabsf(x[i]) > left) left = fabsf(x[i]);
            snprintf(line, sizeof line, "fuzz (%s): silence after a note (%.1g)", kind ? "Fuzz Face" : "Big Muff", left);
            check(left < 1e-6f, line);
        }
        for (a = 0; a < 2; a++) {                 /* played normally, and as loud as it goes */
            const double f = 2489.0, most = kind ? -35.0 : a ? -28.0 : -45.0;   /* a high D# at full fuzz */
            struct mfx_knobs k = {1.0f, 1.0f, 0.8f, kind ? 0.75f : 0.25f, 0};
            double db;
            for (i = 0; i < N; i++) x[i] = (a ? 0.5f : 0.05f) * sinf(2 * 3.14159265f * f * i / SR);
            memset(st, 0, sizeof st);
            run(&mfx_fuzz, st, x, N, k, 0);
            db = alias_db(x + N - M, M, f);
            snprintf(line, sizeof line, "fuzz (%s): aliasing on a %s 2.5 kHz note %.1f dB (under %.0f)", kind ? "Fuzz Face" : "Big Muff", a ? "loud" : "normal", db, most);
            check(db < most, line);
        }
    }
}

int main(void)
{
    gate();
    fuzz();
    return bad;
}
