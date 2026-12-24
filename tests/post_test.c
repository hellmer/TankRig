/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* What the pedal runs of the reverb, the fuzz, the Tube Screamer and the saturation, instruction by instruction: the code as clang
 * writes it (old) and as tools/pi32v2_post.py leaves it (new), against the C (the same bits), and what each costs by the
 * model of tools/pi32v2_pack.py. tests/post_test.sh builds and runs it: -DWHICH=1 reverb, 2 fuzz, 3 Tube Screamer, 4 saturation. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "asm.h"
#if WHICH == 1
#include "fx_reverb.c"
#elif WHICH == 2
#include "fx_m_fuzz.c"
#elif WHICH == 3
#include "fx_m_ts.c"
#else
#include "fx_m_sat.c"
#endif

static uint8_t *low;                                        /* 4 MiB under 4 GiB: the addresses are 32 bits */
static uint32_t at(void *p) { return (uint32_t)(uintptr_t)p; }
static void rnd_block(float *l, float *r, uint32_t m, float amp, int kind)
{
    static float ph;
    for (uint32_t n = 0; n < m; n++) {
        const float w = (float)rand() / (float)RAND_MAX - 0.5f;
        ph += 0.013f + 0.0001f * (float)kind; if (ph > 1.0f) ph -= 2.0f;
        l[n] = amp * (kind & 1 ? w : ph + 0.05f * w);
        r[n] = kind & 2 ? l[n] : amp * w;
    }
}
static void costs(const char *name, const double *count, const float *cost, const char *const *line, int n, double samples)
{
    double sum = 0;
    for (int i = 0; i < n; i++) sum += count[i] * cost[i];
    printf("     %s: %.1f cycles a sample (%.1f per mil), without the taps\n", name, sum / samples, sum / samples / 8.160);
    if (getenv("LINES"))
        for (int i = 0; i < n; i++) if (count[i] * cost[i] > 0.0004 * sum) printf("%6.2f %5.2f  %s\n", count[i] / samples, count[i] * cost[i] / samples, line[i]);
}
#define COSTS(p, samples) costs(#p, p##_count, p##_cost, p##_line, p##_LINES, samples)
#define CLEAR(p) memset(p##_count, 0, sizeof p##_count)

int main(void)
{
    static float buf[3][2][128];
    uint32_t reg[2][17], t, n, k;
    long differ[2] = {0, 0}, apart = 0, total = 0;
    float *lo[2][2], peak = 0, worst = 0;
    low = mmap(NULL, 4 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (low == MAP_FAILED) return 2;
    old_init(low); new_init(low + (1 << 20));
    for (k = 0; k < 2; k++) for (n = 0; n < 2; n++) lo[k][n] = (float *)(low + (2 << 20) + 4096 * (2 * k + n));
#define RUN(k, f) (k ? new_##f(reg[k]) : old_##f(reg[k]))
#define STACK(k) (reg[k][16] = at(low + (3 << 20) + 65536 * (k + 1) - 64))
    srand(1);
#if WHICH == 1
    void *mem = malloc(rv_bytes);
    struct rv_controls *ctl[2] = {(void *)(low + old_AT_RV_CTL), (void *)(low + (1 << 20) + new_AT_RV_CTL)};
    rv_attach(mem);
    for (k = 0; k < 2; k++) { reg[k][0] = at(low + (2 << 20) + 65536 * (k * 2 + 2)); STACK(k); RUN(k, rv_attach); }
#else
    static struct state st;
    static struct mfx_knobs kn;
    struct state *ls[2];
    struct lowknobs { float main, a, b, c, tempo; uint32_t p; } *lk = (void *)(low + (3 << 20));
    for (k = 0; k < 2; k++) ls[k] = (void *)(low + (2 << 20) + 65536 * (k * 2 + 2));
#endif
    for (t = 0; t < 12000; t++) {
        const uint32_t m = t % 50 ? 128 : 1 + (uint32_t)rand() % 128;
        const float amp = t % 1000 < 100 ? 4.0f : t % 1000 < 700 ? 0.3f : 0.0f;
        const int stereo = t / 500 & 1, kind = (int)(t / 60 & 7);
        rnd_block(buf[2][0], buf[2][1], m, amp, kind);
#if WHICH == 1
        if (t % 100 == 0) {
            rv_ctl.decay = (uint16_t)(rand() % 1024); rv_ctl.tone = (uint16_t)(rand() % 1024);
            rv_ctl.mix = (uint16_t)(rand() % 1024); rv_ctl.size = (uint8_t)(rand() % 9);
            rv_ctl.level = (uint16_t)(rand() % 1024);
            rv_ctl.predelay = (uint16_t)(rand() % 3 ? rand() % 1024 : rand() % 2 * 1023);
            rv_ctl.bypass = rand() % 6 == 0; rv_ctl.freeze = rand() % 12 == 0;
            for (k = 0; k < 2; k++) *ctl[k] = rv_ctl;
        }
        if (t % 3000 == 2999) { rv_clear(); for (k = 0; k < 2; k++) { STACK(k); RUN(k, rv_clear); } }
#else
        if (t % 40 == 0) kn = (struct mfx_knobs){(float)(rand() % 101) / 100, (float)(rand() % 101) / 100, (float)(rand() % 101) / 100, (float)(rand() % 101) / 100, 0, 0};
        *lk = (struct lowknobs){kn.main, kn.a, kn.b, kn.c, 0, 0};
#if WHICH == 4
        static uint16_t kinds[8];
        uint16_t *const lkinds = (void *)(low + (3 << 20) + 256);
        kinds[5] = lkinds[5] = (uint16_t)(t / 700 % 5);
        kinds[6] = lkinds[6] = (uint16_t)(t / 300 % 3 ? t / 40 * 37 % 1024 : 0);     /* (its range, and without an end) */
        kinds[7] = lkinds[7] = (uint16_t)(t / 450 % 3 ? t / 40 * 91 % 1024 : 1023);
        kn.p = kinds; lk->p = at(lkinds);
#endif
#endif
        for (k = 0; k < 2; k++) {
            for (n = 0; n < 2; n++) memcpy(lo[k][n], buf[2][n], sizeof buf[2][n]);
            STACK(k);
#if WHICH == 1
            reg[k][0] = at(lo[k][0]); reg[k][1] = at(lo[k][1]); reg[k][2] = m;
            RUN(k, rv_process_f);
#else
            reg[k][0] = at(ls[k]); reg[k][1] = at(lo[k][0]); reg[k][2] = at(lo[k][stereo]); reg[k][3] = m;
            *(uint32_t *)(uintptr_t)reg[k][16] = at(lk);
            RUN(k, process);
#endif
        }
#if WHICH == 1
        rv_process_f(buf[2][0], buf[2][1], m);
#else
        process(&st, buf[2][0], buf[2][stereo], m, &kn);
#endif
        for (n = 0; n < m; n++) apart += memcmp(&lo[0][0][n], &lo[1][0][n], 4) != 0 || memcmp(&lo[0][1][n], &lo[1][1][n], 4) != 0;
        for (n = 0; n < m; n++, total += 2)
            for (k = 0; k < 2; k++) {
                if (fabsf(lo[k][0][n] - buf[2][0][n]) > worst) worst = fabsf(lo[k][0][n] - buf[2][0][n]);
                differ[k] += memcmp(&lo[k][0][n], &buf[2][0][n], 4) != 0;
                differ[k] += memcmp(&lo[k][1][n], &buf[2][1][n], 4) != 0;
                if (fabsf(buf[2][0][n]) > peak) peak = fabsf(buf[2][0][n]);
            }
    }
    printf("%s against the C: old %ld, new %ld of %ld samples differ (peak %.2f, by up to %g); new and old: %ld\n", apart ? "FAIL" : "ok  ", differ[0], differ[1], total, (double)peak, (double)worst, apart);
    /* what a mono block costs, the note sounding and no knob moving */
    for (int mode = 0; mode < (WHICH == 2 ? 2 : WHICH == 4 ? 7 : 1); mode++) {
#if WHICH == 1
        rv_ctl = (struct rv_controls){512, 512, 0, 400, 512, 6, 0, 0};
        for (k = 0; k < 2; k++) *ctl[k] = rv_ctl;
#else
        *lk = (struct lowknobs){0.6f, 0.5f, 0.5f, mode || WHICH > 2 ? 1.0f : 0.0f, 0, 0};
#if WHICH == 4
        lk->p = at(low + (3 << 20) + 256); ((uint16_t *)(low + (3 << 20) + 256))[5] = (uint16_t)(mode % 5);
        ((uint16_t *)(low + (3 << 20) + 256))[6] = mode < 5 ? 0 : 400; ((uint16_t *)(low + (3 << 20) + 256))[7] = mode < 6 ? 1023 : 700;
#endif
#endif
        for (t = 0; t < 60; t++) {
            if (t == 10) { CLEAR(old); CLEAR(new); }
            rnd_block(buf[2][0], buf[2][1], 128, 0.3f, 2);
            for (k = 0; k < 2; k++) {
                for (n = 0; n < 2; n++) memcpy(lo[k][n], buf[2][n], sizeof buf[2][n]);
                STACK(k);
#if WHICH == 1
                reg[k][0] = at(lo[k][0]); reg[k][1] = at(lo[k][1]); reg[k][2] = 128;
                RUN(k, rv_process_f);
#else
                reg[k][0] = at(ls[k]); reg[k][1] = reg[k][2] = at(lo[k][0]); reg[k][3] = 128;
                *(uint32_t *)(uintptr_t)reg[k][16] = at(lk);
                RUN(k, process);
#endif
            }
        }
#if WHICH == 2
        puts(mode ? "     Fuzz Face" : "     Big Muff");
#endif
#if WHICH == 4
        printf("     kind %d\n", mode);
#endif
        COSTS(old, 50 * 128.0); COSTS(new, 50 * 128.0);
    }
    return apart || differ[0];
}
