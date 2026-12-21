/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 19. Equaliser: three bands, for a bass as much as a guitar.
 *   main  lows: a shelf at 100 Hz, -15 to +15 dB (0 at noon)      b  the mids' frequency, 150 Hz to 5 kHz
 *   a     mids: a bell (Q 0.9), -15 to +15 dB                       c  highs: a shelf at 3.5 kHz, -15 to +15 dB
 * The coefficients are worked out again only when a knob moves (fx_biquad.h). */
#include "fx_multi.h"
#include "fx_biquad.h"

struct state {
    float knob[4];                              /* the knobs the filters were worked out for (-1: not yet) */
    struct bq f[3];
    struct bq_st z[2][3];
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "equaliser: more than the arena");

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    uint32_t n, side;
    if (s->knob[0] != k->main || s->knob[1] != k->a || s->knob[2] != k->b || s->knob[3] != k->c ||
        (s->f[0].b0 == 0.0f)) {
        s->knob[0] = k->main; s->knob[1] = k->a; s->knob[2] = k->b; s->knob[3] = k->c;
        s->f[0] = bq_design(1, 100.0f, 30.0f * k->main - 15.0f, 0.0f);
        s->f[1] = bq_design(0, mfx_expo(k->b, 150.0f, 5000.0f), 30.0f * k->a - 15.0f, 0.9f);
        s->f[2] = bq_design(2, 3500.0f, 30.0f * k->c - 15.0f, 0.0f);
    }
    for (side = 0; side < (r == l ? 1u : 2u); side++) {
        float *x = side ? r : l;
        struct bq_st *z = s->z[side];
        for (n = 0; n < frames; n++)
            x[n] = bq_run(&s->f[2], &z[2], bq_run(&s->f[1], &z[1], bq_run(&s->f[0], &z[0], x[n])));
    }
}

const struct mfx_effect mfx_eq = {"Equaliser", sizeof(struct state), process};
