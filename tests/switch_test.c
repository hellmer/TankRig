/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Changing the chain, on a computer: the new blocks' memory is cleared over several audio blocks (fx_chain.c, lay_go).
 * With a clock on which every look costs a third of an audio block, so that each block of the chain waits for the next
 * audio block, against one that stands still (all at once): the same sound once settled, no clicks, the pool never
 * over its size, and changes that arrive half way through a swap end in the last chain asked for.
 *   gcc -m32 -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/switch_test.c $(ls examples/tankg_fx/fx_*.c |
 *      grep -v 'store\|switch\|view\|scene\|knob') -lm -o /tmp/sw && /tmp/sw */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fx_chain.h"
#include "fx_nam.h"
#include "fx_view.h"

#define B 128
volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
static uint32_t now, step;
uint32_t fx_ticks(void) { return now += step; }
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
static uint32_t seed = 1;
static uint32_t rnd(void) { return (seed = seed * 1103515245u + 12345u) >> 16 & 0x7FFF; }
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }

static double phase, jump, last, last_d;
static uint32_t silent;                         /* blocks of nothing but zeros since it was cleared */
static float y[B];
static void block(void)
{
    int32_t a[2 * B], b[2 * B];
    int i, any = 0;
    for (i = 0; i < B; i++) {
        a[2 * i] = a[2 * i + 1] = (int32_t)(8388607.0 * 0.2 * sin(phase));
        phase += 2 * M_PI * 220.0 / 44118.0;
    }
    fx_process(a, b, B);
    for (i = 0; i < B; i++) {
        double v = b[2 * i] / 8388608.0, d = v - last;
        any |= b[2 * i] | b[2 * i + 1];
        if (fabs(d - last_d) > jump) jump = fabs(d - last_d);       /* a click is a corner */
        last = v; last_d = d;
        y[i] = (float)v;
    }
    silent += !any;
}
static int chain(int a, int b, int c, int d)
{
    uint8_t s[FX_SLOTS] = {(uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d};
    return fx_set_chain(s, 0, 0);
}
static void settle(int n) { while (n--) block(); }

static double steady(uint32_t cost, float *keep)
{
    int i;
    step = cost;
    chain(0, 0, 0, 0); settle(40);
    phase = 0;
    chain(FX_NAM, FX_PITCH, FX_DLY, FX_RV);
    silent = 0;
    settle(20);
    printf("     %u silent blocks at the swap\n", (unsigned)silent);
    check(cost ? silent >= 4u && silent <= 8u : silent == 1u, "silence no longer than the swap needs");
    settle(1500 - (int)silent);                 /* (as many blocks of sound in both) */
    phase = 0;
    chain(FX_OD, FX_EQ, 0, 0); settle(20);
    phase = 0;
    settle(400);
    for (i = 0; i < B; i++) keep[i] = y[i];
    return last;
}

int main(void)
{
    static const uint8_t kinds[] = {FX_OD, FX_DLY, FX_RV, FX_NAM, FX_PITCH, FX_IR, FX_EQ, FX_GATE, FX_FUZZ};
    static float p[B], q[B];
    double normal, e = 0;
    uint32_t i, over = 0, refused = 0;
    if (!fx_init()) return puts("FAIL fx_init"), 1;
    fx_p[FX_GLOBAL][G_HUM] = 0;
    steady(0, p);
    steady(23000, q);
    for (i = 0; i < B; i++) e = fmax(e, fabs(p[i] - q[i]));
    check(e < 1e-6, "in parts or at once: the same sound after it");

    step = 23000;
    chain(FX_EQ, 0, 0, 0); settle(100);
    jump = 0; settle(200); normal = jump;
    for (i = 0; i < 40; i++) {                  /* blocks that let the sine through: it only fades */
        chain(FX_EQ, i & 1 ? FX_NAM : 0, i & 2 ? FX_IR : 0, 0);
        settle(3 + (int)(rnd() % 12u));
    }
    printf("     sharpest corner: %.5f steady, %.5f while it changes\n", normal, jump);
    check(jump < normal + 2 * 0.2 / (4 * B) * 1.1, "no clicks: no corner over the fade's own, going down and up again");

    for (i = 0; i < 3000; i++) {                /* anything, at any moment */
        int k[4], n;
        for (n = 0; n < 4; n++) k[n] = kinds[rnd() % sizeof kinds];
        for (n = 1; n < 4; n++) if (k[n] == k[0] || (n > 1 && k[n] == k[1]) || (n > 2 && k[n] == k[2])) k[n] = 0;
        if (!chain(k[0], k[1], k[2], k[3])) refused++;
        for (n = (int)(rnd() % 6u); n--;) { block(); over += fx_pool_used() > fx_pool_bytes(); }
    }
    chain(FX_EQ, 0, 0, 0); settle(60);
    check(!over, "the pool never over its size");
    check(fx_bytes(FX_DLY) == 0 && fx_bytes(FX_NAM) == 0 && fx_bytes(FX_EQ) != 0, "it ends in the last chain asked for");
    jump = 0; settle(200);
    check(jump < normal * 1.01 && jump > normal * 0.99, "and sounds as before");
    printf("     (%u chains refused: they do not fit)\n", (unsigned)refused);
    puts(bad ? "FAIL" : "ok");
    return bad;
}
