/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 19. Equaliser: parametric, four points that move in frequency and gain (the editor draws them on the curve).
 *   1, 2   lows: a shelf, 30-500 Hz, -15 to +15 dB          6, 7, 8  bell 2: as bell 1
 *   3, 4, 5 bell 1: 40 Hz-10 kHz, -15 to +15 dB, Q 0.3-8    9, 10    highs: a shelf, 1-12 kHz, -15 to +15 dB
 *   11     output level, -15 to +15 dB                       (gains 0 dB at 512)
 * No mix (fx_mfx.c keeps it all wet): its parameters are read raw, 0..1023, glided once a block, and the filters
 * worked out again only while one moves (fx_biquad.h), and then run from the last block's coefficients to the new ones,
 * a step a sample: a scene that changes the whole curve does not click. A band at 0 dB (within 0.1) is skipped, and so is the level:
 * flat, the block costs almost nothing. */
#include "fx_multi.h"
#include "fx_biquad.h"

#define EQ_P 11u

struct state {
    float cur[EQ_P];                            /* the glided parameters, 0..1 */
    float level;
    uint8_t primed, live[4];                    /* live: the band is not flat, it runs */
    struct bq f[4];
    struct bq_st z[2][4];
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "equaliser: more than the arena");

static float gain_db(float x) { return 30.0f * x - 15.0f; }

static int flat(float x) { float d = gain_db(x); return d < 0.1f && d > -0.1f; }

static void design(struct state *s)
{
    static const uint8_t g[4] = {1, 3, 6, 9};
    const float *c = s->cur;
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        uint8_t on = !flat(c[g[i]]);
        if (on && !s->live[i])                  /* waking: from silence, not from where it stopped */
            s->z[0][i] = s->z[1][i] = (struct bq_st){0};
        s->live[i] = on;
        s->f[i] = (struct bq){1.0f, 0, 0, 0, 0};    /* (flat: it lets the signal through) */
    }
    if (s->live[0]) s->f[0] = bq_design(1, mfx_expo(c[0], 30.0f, 500.0f), gain_db(c[1]), 0.0f);
    if (s->live[1]) s->f[1] = bq_design(0, mfx_expo(c[2], 40.0f, 10000.0f), gain_db(c[3]), mfx_expo(c[4], 0.3f, 8.0f));
    if (s->live[2]) s->f[2] = bq_design(0, mfx_expo(c[5], 40.0f, 10000.0f), gain_db(c[6]), mfx_expo(c[7], 0.3f, 8.0f));
    if (s->live[3]) s->f[3] = bq_design(2, mfx_expo(c[8], 1000.0f, 12000.0f), gain_db(c[9]), 0.0f);
    s->level = flat(c[10]) ? 1.0f : bq_db_amp(2.0f * gain_db(c[10]));          /* (bq_db_amp is 10^(dB/40): twice the dB, the amplitude) */
}

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    uint32_t n, side, i, moved = !s->primed, glide;
    struct bq was[4];
    uint8_t ran[4];
    float level;
    for (i = 0; i < EQ_P; i++) {
        float t = (float)k->p[1u + i] * (1.0f / 1023.0f), d = t - s->cur[i];
        if (!s->primed || (d < 2e-4f && d > -2e-4f)) {
            moved |= s->cur[i] != t;
            s->cur[i] = t;
        } else {
            s->cur[i] += 0.3f * d;              /* (as the other blocks' knobs: no zipper while dragging) */
            moved = 1;
        }
    }
    glide = moved && s->primed;
    s->primed = 1;
    for (i = 0; i < 4u && glide; i++) {
        was[i] = s->f[i];
        ran[i] = s->live[i];
    }
    level = s->level;
    if (moved)
        design(s);
    for (side = 0; side < (r == l ? 1u : 2u); side++) {
        float *x = side ? r : l;
        for (i = 0; i < 4u; i++) {              /* a band at a time over the block */
            struct bq f;
            struct bq_st z;
            if (!s->live[i] && !(glide && ran[i]))
                continue;
            if (glide) {
                bq_glide(was[i], &s->f[i], &s->z[side][i], x, frames);
                continue;
            }
            f = s->f[i];
            z = s->z[side][i];
            for (n = 0; n < frames; n++)
                x[n] = bq_run(&f, &z, x[n]);
            s->z[side][i] = z;
        }
        if (glide && s->level != level) {
            const float d = (s->level - level) / (float)frames;
            float g = level;
            for (n = 0; n < frames; n++) {
                g += d;
                x[n] *= g;
            }
        } else if (s->level != 1.0f)
            for (n = 0; n < frames; n++)
                x[n] *= s->level;
    }
}

const struct mfx_effect mfx_eq = {"Equaliser", sizeof(struct state), process};
