/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* NAM on a computer: the integer engine against the model in plain float, and two cores against one (the same output
 * 32 samples later, also when the second core refuses jobs).
 *   gcc -m32 -O2 -fno-strict-aliasing -I. tests/nam_test.c -o /tmp/nam_test -lm && /tmp/nam_test */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "examples/tankg_fx/fx_nam.c"

#define N 24000
static uint32_t seed = 1;
static float rnd(void) { seed = seed * 1103515245u + 12345u; return (float)((int)(seed >> 16 & 0x7FFF) - 16384) / 16384.0f; }
static int refuse;
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { if (refuse && seed++ % 3u == 0) return 0; fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
uint32_t fx_ticks(void) { return 0; }

static float in[N], ref[N], one[N], out[N];
static void play(float *o, int cores)
{
    int i, n;
    memcpy(o, in, sizeof in);
    nam_cpu1(cores == 2);
    w_state = W_NEW;
    for (i = 0; i < N; i += n) {
        n = i % 7 ? 100 : 139;                  /* (not multiples of 32) */
        if (n > N - i) n = N - i;
        nam_process(o + i, (uint32_t)n, 1.0f, 1.0f);
    }
}
static void model(void)                         /* fx_nam.c's header, literally */
{
    static float l[N + 4096][3], head[N + 15][3];
    float next[3];
    uint32_t L, k, i, o;
    int t;
    for (t = 0; t < N; t++) for (i = 0; i < 3u; i++) l[t + 4096][i] = wbuf.f[i] * in[t];
    for (L = 0; L < LAYERS; L++) {
        const float *c = wbuf.f + w_at[L], *b = c + kern[L] * 9u, *m = b + 3, *w = m + 3;
        for (t = N - 1; t >= 0; t--) {          /* (backwards: the layer's inputs are still there) */
            for (o = 0; o < 3u; o++) {
                float z = b[o] + m[o] * in[t];
                for (k = 0; k < kern[L]; k++) for (i = 0; i < 3u; i++)
                    z += c[k * 9u + i * 3u + o] * l[t + 4096 - (int)((kern[L] - 1u - k) * dil[L])][i];
                next[o] = z >= 0.0f ? z : 0.01f * z;
                head[t + 15][o] += next[o];
            }
            if (L < LAYERS - 1u) for (o = 0; o < 3u; o++) l[t + 4096][o] += w[9u + o] + w[o] * next[0] + w[3u + o] * next[1] + w[6u + o] * next[2];
        }
    }
    for (t = 0; t < N; t++) {
        const float *w = wbuf.f + w_at[LAYERS];
        float y = w[48];
        for (k = 0; k < 16u; k++) for (i = 0; i < 3u; i++) y += w[k * 3u + i] * head[t + (int)k][i];
        ref[t] = y * w[49];
    }
}
int main(void)
{
    double e = 0, p = 0, dc = 0;
    int i;
    nam_attach(malloc(nam_bytes));
    nam_rx_begin();
    for (i = 0; i < (int)NAM_WEIGHTS; i++) { union { float f; uint32_t u; } v = {rnd() * 0.3f}; nam_rx_word((uint32_t)i, v.u); }
    assert(nam_rx_end(NAM_WEIGHTS));
    for (i = 0; i < N; i++) in[i] = 0.4f * sinf((float)i * 0.03f) + 0.1f * rnd();
    play(one, 1);
    model();
    for (i = 12000; i < N; i++) dc += ref[i] / (N - 12000);     /* (after the fade-in and the empty history) */
    for (i = 12000; i < N; i++) { e += pow(one[i] - ref[i], 2); p += pow(ref[i] - dc, 2); }
    printf("integer engine: error %.1f dB\n", 10.0 * log10(e / p));
    assert(e < p * 1e-4);                       /* (random weights; real captures: 60 dB and more under the sound) */
    for (refuse = 0; refuse < 2; refuse++) {
        play(out, 2);
        for (i = 0; i < 32; i++) assert(out[i] == 0.0f);
        assert(!memcmp(out + 32, one, sizeof one - 32 * sizeof(float)));
    }
    puts("two cores: ok");
    return 0;
}
