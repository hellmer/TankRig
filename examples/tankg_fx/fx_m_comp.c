/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 21. Compressor: evens out the notes and makes them last, ahead of a fuzz, an octave or an amp capture.
 *   main  threshold, -50 to 0 dBFS (of the peaks)            c  release, 40 ms to 1 s
 *   a     ratio, 1.5:1 to 20:1                               p[5]  level, -10 to +30 dB
 *   b     attack, 0.5 to 50 ms
 * No mix (fx_mfx.c keeps it all wet; the parallel paths do that, fx_chain.h).
 *
 * The level is the highest peak of the last 33 to 44 ms, a whole period of a bass's low B at least: a note that holds
 * reads as a constant, so its gain holds still too, however fast the attack and the release are. A detector that falls
 * between one peak and the next moves the gain inside each period of a low note, and that is distortion.
 * The curve is worked out on logarithms, with a knee of 6 dB, and the attack and the release smooth the reduction in dB. All of
 * that once every 8 samples (0.18 ms), the gain going in a straight line from one to the next: a sample costs a comparison
 * and a product or two; a level that has not changed keeps its logarithm, and knobs at rest what they gave. Both sides get the same gain, from the louder one. No added latency. */
#include "fx_multi.h"
#include "fx_dsp.h"

#define TICK 8u                                 /* samples */
#define HOLDS 4u
#define HOLD_TICKS 60u                          /* the peak is the largest of four stretches of 10.9 ms, the last one still going */
#define LOG2_DB 0.16609640f                     /* a dB in log2 of the amplitude */
/* log2(1 + m), m in 0..1: a fit that is exact at both ends */
#define LG1 1.44191701f
#define LG2 -0.70909620f
#define LG3 0.41560542f
#define LG4 -0.19357504f
#define LG5 0.04514881f
#define KNEE (3.0f * LOG2_DB)                   /* half of it */

struct state {
    uint32_t peak[HOLDS];                       /* (as the bits of the float) */
    uint32_t at, ticks, awake;                  /* awake: ticks since it started, until the peaks are all there */
    float cut, level, gain;                     /* the reduction and the level knob (log2), and the gain they gave last */
    float knob[4], thr, slope, att, rel;        /* the knobs, and what they gave */
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "compressor: more than the arena");

static inline float log2_near(uint32_t bits)    /* of a positive float's bits, within 0.001 dB (0: far under any threshold) */
{
    union { uint32_t u; float f; } v;
    const float e = (float)((int)(bits >> 23) - 127);
    float m;
    v.u = (bits & 0x007FFFFFu) | 0x3F800000u;
    m = v.f - 1.0f;
    return e + m * (LG1 + m * (LG2 + m * (LG3 + m * (LG4 + m * LG5))));
}

/* the highest of x's magnitudes and pk (floats without their sign compare as integers: half the time) */
static inline uint32_t peak_of(const float *x, uint32_t n, uint32_t pk)
{
    const union { float f; uint32_t u; } *v = (const void *)x;
    uint32_t i;
    for (i = 0; i < n; i++) {
        const uint32_t a = v[i].u & 0x7FFFFFFFu;
        if (a > pk) pk = a;
    }
    return pk;
}

/* the share of the way to go in a tick, for a time constant in seconds: 1 - e^-w, within 1 % (through mfx_exp2 the long
 * ones would come out a fifth short: they are the size of its error) */
static inline float per_tick(float t)
{
    const float w = (float)TICK / (MFX_SR * t);
    return w / (1.0f + 0.5f * w);
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    const float level = (-10.0f + 40.0f * (float)k->p[5] * (1.0f / 1023.0f)) * LOG2_DB;
    /* (it goes at the other knobs' pace, fx_mfx.c: a scene that lowers the threshold and raises the level is not loud meanwhile) */
    float lv = s->awake ? s->level : level, d_lv = 0.3f * (level - lv) * (float)TICK / (float)frames;
    float cut = s->cut, gain = s->gain;
    float thr, slope, att, rel, lg = 0.0f;
    uint32_t n, i, m, seen = 0xFFFFFFFFu;       /* lg: the logarithm of this peak */
    if (!s->awake || k->main != s->knob[0] || k->a != s->knob[1] || k->b != s->knob[2] || k->c != s->knob[3]) {
        s->knob[0] = k->main; s->knob[1] = k->a; s->knob[2] = k->b; s->knob[3] = k->c;
        s->thr = (-50.0f + 50.0f * k->main) * LOG2_DB;
        s->slope = 1.0f - 1.0f / mfx_expo(k->a, 1.5f, 20.0f);
        s->att = per_tick(mfx_expo(k->b, 0.0005f, 0.05f));
        s->rel = per_tick(mfx_expo(k->c, 0.04f, 1.0f));
    }
    thr = s->thr; slope = s->slope; att = s->att; rel = s->rel;
    if (s->awake < HOLDS * HOLD_TICKS) {        /* just switched on: as below */
        const float fast = per_tick(0.0005f);
        if (fast > att) att = fast;
    }
    for (n = 0; n < frames; n += m) {
        float *x = l + n, *y = r + n, over, d;
        uint32_t pk;
        m = frames - n < TICK ? frames - n : TICK;
        pk = peak_of(x, m, 0u);
        if (r != l) pk = peak_of(y, m, pk);
        if (++s->ticks > HOLD_TICKS) {          /* the next stretch, over the oldest */
            s->ticks = 1;
            s->at = (s->at + 1u) % HOLDS;
            s->peak[s->at] = 0u;
        }
        if (pk > s->peak[s->at]) s->peak[s->at] = pk;
        for (i = 0; i < HOLDS; i++)
            if (s->peak[i] > pk) pk = s->peak[i];

        if (pk != seen) {
            seen = pk;
            lg = log2_near(pk);
        }
        over = lg - thr;                        /* the reduction the curve asks for */
        over = over <= -KNEE ? 0.0f : over >= KNEE ? over : (over + KNEE) * (over + KNEE) * (1.0f / (4.0f * KNEE));
        over *= slope;
        /* switched on over a note, it goes to its place at once, and not with the level knob's boost ahead of the attack */
        cut += (over > cut ? s->awake == 0u ? 1.0f : att : rel) * (over - cut);
        lv += d_lv;
        d = mfx_exp2(lv - cut);
        if (s->awake == 0u) gain = d;
        if (s->awake < HOLDS * HOLD_TICKS) s->awake++;
        d = (d - gain) * (1.0f / (float)TICK);
        if (r == l)
            for (i = 0; i < m; i++) {
                gain += d;
                x[i] *= gain;
            }
        else
            for (i = 0; i < m; i++) {
                gain += d;
                x[i] *= gain;
                y[i] *= gain;
            }
    }
    s->cut = cut;
    s->gain = gain;
    s->level = lv;
}

const struct mfx_effect mfx_comp = {"Compressor", sizeof(struct state), process};
