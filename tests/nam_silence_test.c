/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The whole chain with NAM on, on a computer: silence in must give silence out (not the model's constant and the
 * whistle of its rounding), and the first note after it must come through whole.
 *   gcc -m32 -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/nam_silence_test.c $(ls examples/tankg_fx/fx_*.c |
 *      grep -v 'store\|switch\|view\|scene\|knob') -lm -o /tmp/ns && /tmp/ns */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx_chain.h"
#include "fx_nam.h"
#include "fx_view.h"

#define B 128
volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
uint32_t fx_ticks(void) { return 0; }
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
static uint32_t seed = 1;
static float rnd(void) { seed = seed * 1103515245u + 12345u; return (float)((int)(seed >> 16 & 0x7FFF) - 16384) / 16384.0f; }
static int bad;
static unsigned long at;

/* secs of a 110 Hz note (amp 0: silence): the output's peak over the last block and over all */
static void play(double secs, double amp, double *last, double *all, float *keep)
{
    int32_t in[2 * B], out[2 * B];
    unsigned k, i, n = (unsigned)(secs * 44118 / B);
    *all = 0;
    for (k = 0; k < n; k++) {
        for (i = 0; i < B; i++, at++) in[2 * i] = in[2 * i + 1] = (int32_t)(8388607.0 * amp * sin(at * 2 * M_PI * 110 / 44118));
        fx_process(in, out, B);
        *last = 0;
        for (i = 0; i < B; i++) {
            double a = fabs(out[2 * i] / 8388608.0);
            if (a > *last) *last = a;
            if (keep) keep[k * B + i] = (float)(out[2 * i] / 8388608.0);
        }
        if (*last > *all) *all = *last;
    }
}
int main(void)
{
    static float a[44118], b[44118];
    double last, all, err = 0, pw = 0;
    int i, rate;
    fx_init();
    nam_rx_begin();
    for (i = 0; i < (int)NAM_WEIGHTS; i++) { union { float f; uint32_t u; } v = {rnd() * 0.3f}; nam_rx_word((uint32_t)i, v.u); }
    if (!nam_rx_end(NAM_WEIGHTS)) return 2;
    fx_p[FX_GLOBAL][G_HUM] = 0;
    fx_p[FX_NAM][P_ON] = 1;
    for (rate = 0; rate < 2; rate++) {
        fx_p[FX_NAM][NAM_RATE48] = (uint16_t)rate;
        play(1, 0.05, &last, &all, 0);
        play(0.2, 0, &last, &all, 0);
        printf("%s: 0.2 s into silence: %.7f\n", rate ? "48 kHz" : "44.1 kHz", last);
        play(0.4, 0, &last, &all, 0);
        play(1, 0, &last, &all, 0);
        printf("   after 0.6 s: peak %.7f\n", all);
        bad |= all != 0.0;
        at = 0; play(0.5, 0.05, &last, &all, a);        /* a note out of the muted silence, against one with the block */
        play(0.2, 0, &last, &all, 0);                   /* never muted (silence too short) */
        at = 0; play(0.5, 0.05, &last, &all, b);
        for (i = 0; i < 20000; i++) { err += pow(a[i] - b[i], 2); pw += b[i] * b[i]; }
        printf("   the next note: %.1f dB off one that comes sooner\n", 10 * log10(err / pw));
        bad |= err > pw * 1e-2;
    }
    puts(bad ? "FAIL" : "ok");
    return bad;
}
