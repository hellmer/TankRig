/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The reverb (examples/tankg_fx/fx_reverb.c), worked 32 samples a stage at a time, against the plain loop below (each
 * sample through every stage, as it was until 2026-12-22): the same bits, with every control moving, blocks of any
 * length and overloads; and a predelay of 0 is none.
 *   gcc -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/reverb_test.c -lm -o /tmp/rv && /tmp/rv */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx_reverb.c"

static struct {
    float lp[LINES], ap[2][557], mix, level, byp;
    int16_t line[LINES][4373], pre[PREDELAY_MAX];
    uint32_t pos[LINES], apos[2], ppos, len[LINES], pre_len, on;
} o;
static int16_t sat(float v) { v = nearbyintf(v); return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
static void plain(float *l, float *r, uint32_t frames)
{
    const float k = 1.0f / 1023.0f, g = 0.6f;
    const float size = SIZE_MIN + (1.0f - SIZE_MIN) * (float)rv_ctl.size * 0.125f, decay = (float)rv_ctl.decay * k;
    const float t60 = 0.3f + 11.7f * decay * decay, cut = 1500.0f * rv_expf(2.07944154f * (float)rv_ctl.tone * k);
    const float damp = rv_ctl.freeze ? 1.0f : 1.0f - rv_expf(-6.2831853f * cut / SR);
    const uint32_t pre = (uint32_t)((float)rv_ctl.predelay * k * (float)(PREDELAY_MAX - 1u));
    const float mix = (float)rv_ctl.mix * k, lev = (float)rv_ctl.level * k * 2.0f, byp = rv_ctl.bypass ? 1.0f : 0.0f;
    const float dm = (mix - o.mix) / (float)frames, dl = (lev - o.level) / (float)frames, db = (byp - o.byp) / (float)frames;
    float gain[LINES];
    uint32_t len[LINES], i, j, s, n;
    for (i = 0; i < LINES; i++) {
        len[i] = (uint32_t)((float)line_max[i] * size);
        gain[i] = rv_ctl.freeze ? 1.0f : rv_expf(-6.90775528f * (float)len[i] / (t60 * SR));
    }
    const int start = !o.on;
    if (!o.on) { memcpy(o.len, len, sizeof len); o.pre_len = pre; o.on = 1; }
    for (n = 0; n < frames; n++) {
        const float t = (float)(n + 1) * (1.0f / (float)frames);     /* a new length: from the old one, over the block */
        float x, y[LINES], h[LINES], wl, wr, ol, or_, was;
        o.pre[o.ppos] = start ? sat(0.5f * (t * l[n] + t * r[n]) * Q) : sat(0.5f * (l[n] + r[n]) * Q);
        was = (float)o.pre[(o.ppos + PREDELAY_MAX - o.pre_len) % PREDELAY_MAX] / Q;
        x = (float)o.pre[(o.ppos + PREDELAY_MAX - pre) % PREDELAY_MAX] / Q;
        if (pre != o.pre_len) x = was + t * (x - was);
        o.ppos = (o.ppos + 1) % PREDELAY_MAX;
        for (i = 0; i < 2; i++) {
            float *b = &o.ap[i][o.apos[i]], d = *b, v = x + g * d;
            *b = v;
            o.apos[i] = (o.apos[i] + 1) % ap_len[i];
            x = d - g * v;
        }
        if (rv_ctl.freeze) x = 0.0f;
        for (i = 0; i < LINES; i++) {
            float v = (float)o.line[i][(o.pos[i] + line_max[i] - len[i]) % line_max[i]] / Q;
            was = (float)o.line[i][(o.pos[i] + line_max[i] - o.len[i]) % line_max[i]] / Q;
            if (len[i] != o.len[i]) v = was + t * (v - was);
            o.lp[i] += damp * (v - o.lp[i]);
            h[i] = y[i] = o.lp[i];
        }
        for (s = 1; s < LINES; s <<= 1)
            for (i = 0; i < LINES; i += s << 1)
                for (j = i; j < i + s; j++) { float a = h[j], b = h[j + s]; h[j] = a + b; h[j + s] = a - b; }
        for (i = 0; i < LINES; i++) {
            o.line[i][o.pos[i]] = sat((h[i] * 0.35355339f * gain[i] + (i & 1 ? -x : x)) * Q);
            o.pos[i] = (o.pos[i] + 1) % line_max[i];
        }
        wl = 0.5f * (y[0] - y[2] + y[4] - y[6] + y[1] + y[5]);
        wr = 0.5f * (y[1] - y[3] + y[5] - y[7] + y[2] + y[6]);
        o.mix += dm; o.level += dl; o.byp += db;
        ol = ((1.0f - o.mix) * l[n] + o.mix * wl) * o.level;
        or_ = ((1.0f - o.mix) * r[n] + o.mix * wr) * o.level;
        l[n] = o.byp * l[n] + (1.0f - o.byp) * ol;
        r[n] = o.byp * r[n] + (1.0f - o.byp) * or_;
    }
    o.mix = mix; o.level = lev; o.byp = byp;
    memcpy(o.len, len, sizeof len); o.pre_len = pre;
}

int main(void)
{
    float *mem = malloc(rv_bytes);
    uint32_t t, n, first = 0;
    long differ = 0, total = 0;
    double peak = 0;
    float worst = 0;
    srand(1);
    rv_attach(mem);
    for (t = 0; t < 40000; t++) {               /* two minutes */
        static float a[2][128], b[2][128];
        const uint32_t m = t % 50 ? 128 : 1 + (uint32_t)rand() % 128;
        const float amp = t % 4000 < 200 ? 8.0f : t % 4000 < 2000 ? 0.3f : 0.0f;
        if (t % 200 == 0) {
            rv_ctl.decay = (uint16_t)(rand() % 1024); rv_ctl.tone = (uint16_t)(rand() % 1024);
            rv_ctl.mix = (uint16_t)(rand() % 1024); rv_ctl.size = (uint8_t)(rand() % 9);
            rv_ctl.predelay = (uint16_t)(rand() % 3 ? rand() % 1024 : rand() % 2 * 1023);
            rv_ctl.bypass = rand() % 6 == 0; rv_ctl.freeze = rand() % 12 == 0;
        }
        for (n = 0; n < m; n++) {
            a[0][n] = b[0][n] = amp * ((float)rand() / (float)RAND_MAX - 0.5f);
            a[1][n] = b[1][n] = amp * ((float)rand() / (float)RAND_MAX - 0.5f);
        }
        rv_process_f(a[0], a[1], m);
        plain(b[0], b[1], m);
        for (n = 0; n < m; n++, total += 2) {
            differ += (fabsf(a[0][n] - b[0][n]) > 1e-37f) + (fabsf(a[1][n] - b[1][n]) > 1e-37f);   /* (denormals) */
            if (fabsf(a[0][n] - b[0][n]) > worst) worst = fabsf(a[0][n] - b[0][n]);
            if (fabs(a[0][n]) > peak) peak = fabs(a[0][n]);
        }
    }
    printf("%s against the plain loop: %ld of %ld samples differ (peak %.2f; by up to %g)\n", differ ? "FAIL" : "ok  ", differ, total, peak, (double)worst);
    rv_clear();
    rv_ctl = (struct rv_controls){512, 512, 0, 1023, 512, 8, 0, 0};
    for (t = 0; t < 100 && !first; t++) {
        float l[128] = {0}, r[128] = {0};
        if (t == 1) l[0] = r[0] = 0.9f;
        rv_process_f(l, r, 128);
        for (n = 0; n < 128 && t; n++) if (!first && fabsf(l[n]) > 1e-3f && (t > 1 || n > 0)) first = (t - 1) * 128 + n;
    }
    printf("%s predelay 0: the first echo after %.1f ms (the shortest line: 34.0)\n", first && first < 1600 ? "ok  " : "FAIL", first / 44.118);
    return differ || !first || first >= 1600;
}
