/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The parallel paths of the chain (examples/tankg_fx/fx_chain.c), on a computer: how late NAM and the fuzz answer
 * against what the chain takes for it, two paths that must add up to the signal or cancel, one stereo path, the
 * memory, and switching without clicks.
 *   gcc -m32 -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/parallel_test.c $(ls examples/tankg_fx/fx_*.c |
 *      grep -v 'store\|switch\|view\|scene\|knob') -lm -o /tmp/par && /tmp/par */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fx_chain.h"
#include "fx_nam.h"
#include "fx_view.h"

#define B 128
#define N (B * 400)
volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
uint32_t fx_ticks(void) { return 0; }
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
static uint32_t seed = 1;
static float rnd(void) { seed = seed * 1103515245u + 12345u; return (float)((int)(seed >> 16 & 0x7FFF) - 16384) / 16384.0f; }
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }

static float in[N], out[2][N], other[2][N];
static void run(float (*y)[N], unsigned n)
{
    int32_t a[2 * B], b[2 * B];
    unsigned k, i;
    for (k = 0; k < n; k += B) {
        for (i = 0; i < B; i++) a[2 * i] = a[2 * i + 1] = (int32_t)(8388607.0f * in[k + i]);
        fx_process(a, b, B);
        for (i = 0; i < B; i++) { y[0][k + i] = (float)b[2 * i] / 8388608.0f; y[1][k + i] = (float)b[2 * i + 1] / 8388608.0f; }
    }
}
static double rms(const float *x) { double s = 0; unsigned i; for (i = N / 4; i < N; i++) s += x[i] * x[i]; return sqrt(s / (N * 3 / 4)); }
static double diff(const float *x, const float *y) { double s = 0; unsigned i; for (i = N / 4; i < N; i++) s += pow(x[i] - y[i], 2); return sqrt(s / (N * 3 / 4)); }
static double dB(double v) { return 20 * log10(v + 1e-12); }

/* how many samples y is behind x: the correlation's top, to a fraction */
static double behind(const float *x, const float *y)
{
    double c[260], top = 0;
    int l, at = 1;
    unsigned i;
    for (l = -129; l < 129; l++) {
        double s = 0;
        for (i = N / 4; i < N - 200; i++) s += x[i] * y[(int)i + l];
        c[l + 129] = fabs(s);
    }
    for (l = 1; l < 257; l++) if (c[l] > top) { top = c[l]; at = l; }
    return at - 129 + 0.5 * (c[at - 1] - c[at + 1]) / (c[at - 1] - 2 * c[at] + c[at + 1]);
}
static int chain(int s1, int s2, int s3, int s4, unsigned a, unsigned b)
{
    uint8_t s[FX_SLOTS] = {(uint8_t)s1, (uint8_t)s2, (uint8_t)s3, (uint8_t)s4};
    int ok = fx_set_chain(s, a, b);
    static float x[2][N];
    unsigned p;
    for (p = FX_OD; p < FX_BLOCKS; p++) if (FX_IS_BLOCK(p)) fx_p[p][P_ON] = 0;
    fx_p[FX_PAR][PAR_LEVEL_A] = fx_p[FX_PAR][PAR_LEVEL_B] = PAR_LEVEL;
    fx_p[FX_PAR][PAR_INVERT] = 0;
    run(x, B * 40);
    return ok;
}
static void only(int path)                      /* that path alone, at 0 dB */
{
    fx_p[FX_PAR][PAR_LEVEL_A] = path ? 0 : 96;
    fx_p[FX_PAR][PAR_LEVEL_B] = path ? 96 : 0;
}

int main(void)
{
    unsigned i, k;
    char t[160];
    double d, step;
    check(fx_init(), "the pool's layout");
    nam_rx_begin();
    for (i = 0; i < NAM_WEIGHTS; i++) { union { float f; uint32_t u; } v = {rnd() * 0.3f}; nam_rx_word(i, v.u); }
    if (!nam_rx_end(NAM_WEIGHTS)) return 2;
    fx_p[FX_GLOBAL][G_HUM] = 0;
    { float lp = 0; for (i = 0; i < N; i++) { lp += 0.2f * (rnd() - lp); in[i] = 0.1f * lp; } }     /* noise, darker */

    /* the paths add up */
    chain(FX_EQ, FX_OD, 0, 0, 1, 0);
    run(out, N);
    d = dB(diff(out[0], in) / rms(in));
    sprintf(t, "two paths with nothing on give the signal back (%.0f dB: -6 dB is not quite half)", d); check(d < -50, t);
    fx_p[FX_PAR][PAR_INVERT] = 1;
    run(out, N);
    sprintf(t, "and inverted, silence (%.0f dB)", dB(rms(out[0]) / rms(in))); check(rms(out[0]) == 0, t);

    /* NAM: with one core at 44.1 kHz it answers at once; how late in the other ways, and how far off path A is from B
     * when both hold the same thing late or not */
    for (k = 0; k < 4; k++) {
        chain(FX_NAM, 0, 0, 0, 0, 0);
        fx_p[FX_NAM][P_ON] = 1; fx_p[FX_NAM][NAM_RATE48] = 0; fx_p[FX_GLOBAL][G_CPU1] = 0;
        run(other, N);
        fx_p[FX_NAM][NAM_RATE48] = k >> 1; fx_p[FX_GLOBAL][G_CPU1] = k & 1;
        run(out, N); run(out, N);
        d = behind(other[0], out[0]);
        /* the same block in path A; path B carries the signal alone */
        chain(FX_NAM, 0, 0, 0, 1, 0);
        fx_p[FX_NAM][P_ON] = 1;
        only(1);
        run(other, N); run(other, N);
        step = behind(in, other[0]);
        sprintf(t, "NAM at %s, %s: %.2f samples late, the clean path waits %.2f", k >> 1 ? "48 kHz" : "44.1 kHz", k & 1 ? "two cores" : "one core", d, step);
        check(fabs(d - step) < 0.6, t);
    }
    /* the fuzz: against the soonest, a linear one (its level low, its clipper in its straight part). Its tone filters add
     * about 2 samples of their own, as an analog pedal's do: those are its sound, and stay */
    chain(FX_FUZZ, 0, 0, 0, 1, 0);
    fx_p[FX_FUZZ][P_ON] = 1; fx_p[FX_FUZZ][M_MAIN] = 0; fx_p[FX_FUZZ][M_A] = 1023; fx_p[FX_FUZZ][M_C] = 1023;
    for (i = 0; i < N; i++) in[i] *= 0.05f;
    only(0); run(out, N); run(out, N);
    only(1); run(other, N); run(other, N);
    d = behind(in, out[0]); step = behind(in, other[0]);
    sprintf(t, "fuzz: %.2f samples late, the clean path waits %.2f", d, step);
    check(d - step > -0.5 && d - step < 2.2, t);
    /* the Tube Screamer, likewise: its mix all clean, which waits as the rest of it does */
    chain(FX_TS, 0, 0, 0, 1, 0);
    fx_p[FX_TS][P_ON] = 1; fx_p[FX_TS][TS_MIX] = 0;
    only(0); run(out, N); run(out, N);
    only(1); run(other, N); run(other, N);
    d = behind(in, out[0]); step = behind(in, other[0]);
    sprintf(t, "tube screamer: %.2f samples late, the clean path waits %.2f", d, step);
    check(fabs(d - step) < 0.1, t);
    chain(FX_SAT, 0, 0, 0, 1, 0);               /* and the saturation, likewise */
    fx_p[FX_SAT][P_ON] = 1; fx_p[FX_SAT][SAT_MIX] = 0;
    only(0); run(out, N); run(out, N);
    only(1); run(other, N); run(other, N);
    d = behind(in, out[0]); step = behind(in, other[0]);
    sprintf(t, "saturation: %.2f samples late, the clean path waits %.2f", d, step);
    check(fabs(d - step) < 0.1, t);
    for (i = 0; i < N; i++) in[i] *= 20.0f;

    /* the reverb in B alone: stereo out, A's side in both; then a block after the paths takes both sides */
    chain(FX_EQ, FX_RV, FX_OD, 0, 1, 2);
    fx_p[FX_RV][P_ON] = 1;
    run(out, N);
    check(diff(out[0], out[1]) > 0.05 * rms(out[0]), "a reverb in one path: stereo");
    only(0); run(out, N); run(out, N);
    d = dB(diff(out[0], in) / rms(in));
    sprintf(t, "path A next to it untouched (%.0f dB)", d); check(d < -90 && diff(out[0], out[1]) == 0, t);

    /* a series block before, one after */
    chain(FX_LOFI, FX_FUZZ, FX_NAM, FX_EQ, 2, 4);
    check(fx_bytes(FX_PAR) == 3072, "the paths' buffers are in the pool only while there are paths");
    chain(FX_LOFI, FX_FUZZ, FX_NAM, FX_EQ, 0, 0);
    check(fx_bytes(FX_PAR) == 0, "none in series");
    check(!fx_set(FX_PAR, PAR_A, 256) && !fx_set(FX_PAR, PAR_LEVEL_A, 121), "values out of range refused");
    check(chain(0, 0, 0, FX_OD, 1, 2) && fx_bytes(FX_PAR) == 0, "an empty slot is in no path");

    /* clicks: a slow sine, everything switched while it plays; the largest step from sample to sample */
    for (i = 0; i < N; i++) in[i] = 0.2f * (float)sin(i * 2 * M_PI * 60 / 44118);
    for (k = 0; k < 6; k++) {
        static const char *const what[6] = {"splitting", "joining", "NAM on (its path's delay)", "NAM off", "a level", "inverting"};
        chain(FX_NAM, FX_EQ, 0, 0, k == 0 ? 0 : 1, 0);
        fx_p[FX_NAM][NAM_RATE48] = 1; fx_p[FX_GLOBAL][G_CPU1] = 1;
        fx_p[FX_NAM][P_ON] = k == 3;
        if (k == 2 || k == 3) only(1);
        run(out, N);
        run(out, B * 7);
        memcpy(other[0], out[0], B * 7 * sizeof(float));
        if (k == 0) fx_set(FX_PAR, PAR_A, 1);
        if (k == 1) fx_set(FX_PAR, PAR_A, 0);
        if (k == 2 || k == 3) fx_p[FX_NAM][P_ON] = k == 2;
        if (k == 4) fx_p[FX_PAR][PAR_LEVEL_A] = 0;
        if (k == 5) fx_p[FX_PAR][PAR_INVERT] = 1;
        for (i = 0; i < B * 30; i++) in[i] = 0.2f * (float)sin((i + B * 7) * 2 * M_PI * 60 / 44118);
        run(out, B * 30);
        step = fabs(out[0][0] - other[0][B * 7 - 1]);
        for (i = 1; i < B * 30; i++) if (fabs(out[0][i] - out[0][i - 1]) > step) step = fabs(out[0][i] - out[0][i - 1]);
        for (i = 0; i < N; i++) in[i] = 0.2f * (float)sin(i * 2 * M_PI * 60 / 44118);
        sprintf(t, "%s: largest step %.4f (the sine's own 0.0017)", what[k], step);
        check(step < 0.006, t);
    }
    puts(bad ? "FAIL" : "ok");
    return bad;
}
