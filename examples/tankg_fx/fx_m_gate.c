/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 17. Noise gate: silences the noise between notes (a bass or a guitar into a fuzz or an octave hiss and hum when
 * nobody plays). Best first in the chain.
 *   main  threshold, -80 to -30 dBFS            b  how far it closes: 10 to 90 dB down
 *   a     release, 20 ms to 0.8 s
 * The level is the louder side's peak, falling in 10 ms. Above the threshold the gate opens in half a millisecond;
 * it closes only 6 dB below it (no chatter on a note that hovers there) and after 40 ms there (longer than a low B's
 * period, whose peaks are that far apart), then fades out over the release. */
#include "fx_multi.h"
#include "fx_dsp.h"

struct state {
    float env, gain;
    uint32_t hold;
};
_Static_assert(sizeof(struct state) <= MFX_ARENA_BYTES, "gate: more than the arena");

#define HOLD ((uint32_t)(0.04f * MFX_SR))

static void process(void *p, float *l, float *r, uint32_t frames, const struct mfx_knobs *k)
{
    struct state *s = p;
    const float open = mfx_exp2((-80.0f + 50.0f * k->main) * 0.16609640f);     /* 10^(dB / 20) */
    const float shut = 0.5f * open, floor = mfx_exp2(-(10.0f + 80.0f * k->b) * 0.16609640f);
    const float rel = 1.0f / (mfx_expo(k->a, 0.02f, 0.8f) * MFX_SR), att = 1.0f / (0.0005f * MFX_SR);
    const float fall = 1.0f / (0.01f * MFX_SR);
    uint32_t n;
    for (n = 0; n < frames; n++) {
        float a = l[n] < 0.0f ? -l[n] : l[n], b = r[n] < 0.0f ? -r[n] : r[n], target;
        if (b > a) a = b;
        s->env = a > s->env ? a : s->env + fall * (a - s->env);
        if (s->env > open)
            s->hold = HOLD;
        else if (s->env < shut && s->hold)
            s->hold--;
        target = s->hold ? 1.0f : floor;
        s->gain += (target > s->gain ? att : rel) * (target - s->gain);
        l[n] *= s->gain;
        if (r != l) r[n] *= s->gain;
    }
}

const struct mfx_effect mfx_gate = {"Noise gate", sizeof(struct state), process};
