/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The saturation (examples/tankg_fx/fx_m_sat.c) on a computer, in 128-frame blocks.
 *   cc -O2 -w -Iexamples/tankg_fx tests/sat_test.c examples/tankg_fx/fx_m_sat.c examples/tankg_fx/fx_twice.c -lm -o sat_test && ./sat_test
 * Every kind: finite and bounded with any knobs; both sides the same as one; silence after a note; quiet, the note as it was;
 * about as loud at any drive; a high note's harmonics folding back (aliasing) far under it; a change of kind without a click; the
 * mix all clean is the input, late and nothing else; with a range, what is out of it passes clean. And that each does what its name says (fx_m_sat.c). With an argument: the harmonics of each. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fx_multi.h"

#define SR 44118
#define B 128
#define LATE 19
enum { N = SR / B * B, M = 4096 };
static const char *const name[5] = {"tape", "triode", "pentode", "transformer", "transistor"};
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static float x[N], y[N], z[N];
static float st[1024];
static uint16_t from = 0, to = 1023;             /* the range run() plays with */

static void run(int kind, float drive, float tone, float level, float mix, int two)
{
    uint16_t p[8] = {1, 0, 0, 0, 0, (uint16_t)kind, from, to};
    struct mfx_knobs k = {drive, tone, level, mix, 0, p};
    unsigned i;
    memset(st, 0, sizeof st);
    memcpy(y, x, sizeof x);
    memcpy(z, x, sizeof x);
    for (i = 0; i < N; i += B) mfx_sat.process(st, y + i, two ? z + i : y + i, B, &k);
}
static float peak(const float *a, unsigned from) { float p = 0; for (; from < N; from++) if (!(fabsf(a[from]) <= p)) p = fabsf(a[from]); return p; }
static void sine(double hz, double amp) { for (unsigned i = 0; i < N; i++) x[i] = (float)(amp * sin(2 * M_PI * hz * i / SR)); }

/* the size of what a holds at hz, over its last half (a Hann window) */
static double part(const float *a, double hz)
{
    double re = 0, im = 0, w = 2 * M_PI * hz / SR;
    const unsigned n = N / 2;
    for (unsigned i = 0; i < n; i++) {
        const double v = a[N - n + i] * (1 - cos(2 * M_PI * i / n));
        re += v * cos(w * i); im += v * sin(w * i);
    }
    return 2 * sqrt(re * re + im * im) / n;
}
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
        if (hz > 60 && hz < 16000 && fabs(h - floor(h + 0.5)) * f > 40) off += re * re + im * im;
    }
    return 10 * log10(off / all);
}
/* a note's harmonics h from..11 step 2 over the note, in dB */
static double harm(int kind, double hz, double amp, float drive, int from)
{
    double s = 0, a;
    sine(hz, amp); run(kind, drive, 0.5f, 0.625f, 1, 0);
    for (int h = from; h < 12; h += 2) { a = part(y, h * hz); s += a * a; }
    return 10 * log10(s) - 20 * log10(part(y, hz));
}

int main(int argc, char **argv)
{
    const float knob[3] = {0, 0.5f, 1};
    char t[200];
    unsigned a, b, c, i;
    int v;
    (void)argv;
    snprintf(t, sizeof t, "its state fits: %u bytes", mfx_sat.bytes); check(mfx_sat.bytes <= sizeof st, t);
    if (argc > 1)
        for (v = 0; v < 5; v++) for (a = 0; a < 5; a++) {
            sine(220, 0.2); run(v, (float)a / 4, 0.5f, 0.625f, 1, 0);
            printf("     %-11s drive %3u %%, 220 Hz, 2nd to 7th:", name[v], a * 25);
            for (i = 2; i < 8; i++) printf(" %4.0f", 20 * log10(part(y, 220 * i) / part(y, 220) + 1e-6));
            puts(" dB");
        }
    for (v = 0; v < 5; v++) {
        float top = 0;
        int alike = 1;
        double low = 0, high = 0, hz, d, soft = 0, loud = 0, r;
        for (a = 0; a < 3; a++) for (b = 0; b < 3; b++) for (c = 0; c < 3; c++) {
            for (i = 0; i < N; i++) x[i] = (i < N / 2 ? 1.0f : 0.02f) * (i / 268 & 1 ? 1.0f : -1.0f);     /* a square, as loud as it goes */
            run(v, knob[a], knob[b], 1, knob[c], 1);
            top = fmaxf(top, isfinite(peak(y, 0)) ? peak(y, 0) : 1e9f);
            if (memcmp(y, z, sizeof y)) alike = 0;
        }
        snprintf(t, sizeof t, "%s, any knobs: finite, %.2f at most (under 14); both sides alike", name[v], top); check(top < 14 && alike, t);

        sine(41.2, 0.5); memset(x + N / 10, 0, sizeof x - N / 10 * sizeof *x);
        run(v, 1, 0.5f, 1, 1, 0);
        check(peak(y, N * 9 / 10) == 0, "     silence after a note");

        sine(1000, 0.002); run(v, 0, 0.5f, 0.625f, 1, 0); d = part(y, 1000);
        for (hz = 80; hz < 7100; hz *= 1.25) {
            sine(hz, 0.002); run(v, 0, 0.5f, 0.625f, 1, 0);
            r = 20 * log10(part(y, hz) / d);
            if (r < low) low = r;
            if (r > high) high = r;
        }
        snprintf(t, sizeof t, "     quiet, flat from 80 Hz to 7 kHz: %+.1f %+.1f dB", low, high); check(low > -2 && high < 1.5, t);

        for (a = 0; a <= 4; a++) {
            double s = 0;
            for (i = 0; i < N; i++) x[i] = (float)(0.2 * (sin(2 * M_PI * 110 * i / SR) + 0.5 * sin(2 * M_PI * 220 * i / SR) + 0.3 * sin(2 * M_PI * 330 * i / SR + 1)));
            run(v, (float)a / 4, 0.5f, 0.625f, 1, 0);
            for (i = N / 2; i < N; i++) s += y[i] * y[i];
            r = 0; for (i = N / 2; i < N; i++) r += x[i] * x[i];
            r = 10 * log10(s / r);
            if (a == 0) soft = loud = r;
            soft = fmin(soft, r); loud = fmax(loud, r);
        }
        snprintf(t, sizeof t, "     as loud as what comes in at any drive: %+.1f to %+.1f dB", soft, loud); check(soft > -6 && loud < 4, t);

        for (i = 0; i < 2; i++) {
            sine(2489, i ? 0.5 : 0.1); run(v, 1, 0.5f, 0.625f, 1, 0);
            d = alias_db(y + N - M, 2489);
            snprintf(t, sizeof t, "     a high D# at %.1f, full drive: aliasing %.1f dB (under -49)", i ? 0.5 : 0.1, d); check(d < -49, t);
        }

        sine(110, 0.3); run(v, 0.5f, 0.5f, 0.7f, 0, 0);
        for (i = LATE, top = 0; i < N; i++) top = fmaxf(top, fabsf(y[i] - x[i - LATE]));
        check(top == 0, "     the mix all clean: the input, 19 samples late");

        {                                       /* to every other kind and back: no corner sharper than the two have alone */
            double worst = 0;
            for (int w = 0; w < 5; w++) {
                double jump[3] = {0, 0, 0};
                uint16_t p[8] = {1, 0, 0, 0, 0, (uint16_t)v, 0, 1023};
                struct mfx_knobs k = {0.6f, 0.5f, 0.625f, 1, 0, p};
                if (w == v) continue;
                sine(110, 0.2);
                for (int go = 0; go < 3; go++) {
                    memset(st, 0, sizeof st); memcpy(y, x, sizeof x);
                    for (i = 0; i < N; i += B) { p[5] = (uint16_t)(go == 0 ? v : go == 1 ? w : (i / B / 37 & 1) ? w : v); mfx_sat.process(st, y + i, y + i, B, &k); }
                    for (i = N / 8; i < N - 1; i++) jump[go] = fmax(jump[go], fabs(y[i + 1] - 2 * y[i] + y[i - 1]));
                }
                worst = fmax(worst, jump[2] - fmax(jump[0], jump[1]));
            }
            snprintf(t, sizeof t, "     changing kind: a corner of %.4f more than alone (under 0.003)", worst); check(worst < 0.003, t);
        }
    }
    {
        double e, o, lo, hi;
        e = harm(1, 220, 0.2, 0.5f, 2); o = harm(1, 220, 0.2, 0.5f, 3);
        snprintf(t, sizeof t, "triode: even harmonics %.0f dB, odd %.0f", e, o); check(e > -20 && e > o, t);
        for (v = 0; v < 3; v += 2) {
            e = harm(v, 220, 0.2, 0.5f, 2); o = harm(v, 220, 0.2, 0.5f, 3);
            snprintf(t, sizeof t, "%s: odd harmonics alone, %.0f dB (even %.0f)", name[v], o, e); check(e < -80 && o > -30, t);
        }
        sine(5000, 0.003); run(0, 0.5f, 0.5f, 0.625f, 1, 0); hi = -20 * log10(part(y, 5000)); sine(5000, 0.3); run(0, 0.5f, 0.5f, 0.625f, 1, 0); hi += 20 * log10(part(y, 5000)) - 40;
        sine(200, 0.003); run(0, 0.5f, 0.5f, 0.625f, 1, 0); lo = -20 * log10(part(y, 200)); sine(200, 0.3); run(0, 0.5f, 0.5f, 0.625f, 1, 0); lo += 20 * log10(part(y, 200)) - 40;
        snprintf(t, sizeof t, "tape: played hard, 200 Hz gives in by %.1f dB and 5 kHz by %.1f", -lo, -hi); check(hi < lo - 3, t);
        hi = harm(3, 1500, 0.2, 0.5f, 3); lo = harm(3, 80, 0.2, 0.5f, 3);
        snprintf(t, sizeof t, "transformer: at 80 Hz %.0f dB, at 1.5 kHz %.0f", lo, hi); check(lo > hi + 15, t);
        lo = harm(4, 220, 0.1, 0.4f, 3); hi = harm(4, 220, 0.3, 0.5f, 3);
        snprintf(t, sizeof t, "transistor: %.0f dB, and 14 dB louder %.0f", lo, hi); check(lo < -55 && hi > -30, t);
        sine(220, 0.3); run(2, 0.7f, 0.5f, 0.625f, 1, 0);
        lo = 0; hi = 0;
        for (i = 60; i < 400; i++) hi = fmax(hi, fabsf(y[i]));
        lo = peak(y, N / 2);
        snprintf(t, sizeof t, "pentode: the attack %.1f dB over what follows", 20 * log10(hi / lo)); check(hi > 1.12 * lo, t);
    }
    /* the range */
    for (a = 0; a < 2; a++) {                   /* no level: what is left is what goes around, the input less a Butterworth: 1.76 dB over it at the end's frequency */
        const double hz = a ? 200 * pow(80, 500 / 1023.) : 30 * pow(5000 / 30., 700 / 1023.);
        double r;
        from = a ? 0 : 700; to = a ? 500 : 1023;
        sine(hz, 0.1); run(0, 0.5f, 0.5f, 0, 1, 0); r = 20 * log10(part(y, hz) / 0.1);
        snprintf(t, sizeof t, "the %s end is at its %.0f Hz: %+.2f dB (+1.76)", a ? "high" : "low", hz, r); check(fabs(r - 1.76) < 0.1, t);
    }
    for (v = 0; v < 5; v++) {
        double low = 0, high = 0, hz, r, in, out, was;
        from = 400; to = 500;                   /* 222 Hz to 1.7 kHz */
        for (hz = 41; hz < 12000; hz *= 1.3) {
            sine(hz, 0.002); run(v, 0, 0.5f, 0.625f, 1, 0);
            r = 20 * log10(part(y, hz) / 0.002);
            low = fmin(low, r); high = fmax(high, r);
        }
        snprintf(t, sizeof t, "%s in a range, quiet: %+.1f %+.1f dB, 41 Hz to 12 kHz", name[v], low, high); check(low > -3 && high < 3, t);
        in = out = 0;
        sine(600, 0.2); run(v, 0.7f, 0.5f, 0.625f, 1, 0);
        for (i = 2; i < 10; i++) in += pow(part(y, 600 * i), 2);
        from = 700; to = 1023; run(v, 0.7f, 0.5f, 0.625f, 1, 0);       /* from 1 kHz up: a low E passes */
        sine(82.4, 0.2); run(v, 0.7f, 0.5f, 0.625f, 1, 0);
        for (i = 2; i < 10; i++) out += pow(part(y, 82.4 * i), 2);
        r = 20 * log10(part(y, 82.4) / 0.2);
        from = 0; run(v, 0.7f, 0.5f, 0.625f, 1, 0);
        for (was = 0, i = 2; i < 10; i++) was += pow(part(y, 82.4 * i), 2);
        in = 10 * log10(in) - 20 * log10(0.2); out = 10 * log10(out) - 20 * log10(0.2); was = 10 * log10(was) - 20 * log10(0.2);
        snprintf(t, sizeof t, "     harmonics: inside %.0f dB; 82 Hz under a range from 1 kHz %.0f (whole range %.0f), itself %+.1f dB", in, out, was, r);
        check(out < was - 30 && fabs(r) < 0.5, t);
        from = 0; to = 200;                     /* up to 480 Hz: a high note passes */
        sine(5000, 0.1); run(v, 0.7f, 0.5f, 0.625f, 1, 0);
        for (out = 0, i = 2; i < 4; i++) out += pow(part(y, 5000 * i), 2);
        r = 20 * log10(part(y, 5000) / 0.1); out = 10 * log10(out) + 20;
        snprintf(t, sizeof t, "     5 kHz over a range up to 480 Hz: %.0f dB of harmonics, itself %+.1f dB", out, r); check(out < -50 && fabs(r) < 0.7, t);
        from = 700; to = 300;
        for (i = 0; i < N; i++) x[i] = (i < N / 2 ? 1.0f : 0) * (i / 268 & 1 ? 1.0f : -1.0f);
        run(v, 1, 1, 1, 0.8f, 1);
        check(peak(y, 0) < 14 && !memcmp(y, z, sizeof y) && peak(y, N * 9 / 10) == 0, "     the ends crossed, hard: finite, both sides alike, then silence");
        from = 0; to = 1023;
    }
    puts(bad ? "FAIL" : "ok");
    return bad;
}
