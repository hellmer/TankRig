/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors
 * The mix law and the knob smoothing follow GalaxiaSDK's examples/multifx/fx_multi.c (David Hilowitz, MPL-2.0). */
/* GalaxiaSDK's effects as blocks of the chain (see fx_mfx.h). */
#include "fx_mfx.h"
#include "fx_multi.h"
#include "fx_chain.h"
#include "fx_dsp.h"

#define FRAMES_MAX 128u
#define N_MFX (FX_BLOCKS - FX_MFX_FIRST)

static const struct mfx_effect *const effect[N_MFX] = {
    &mfx_chorus, &mfx_flanger, &mfx_phaser, &mfx_tremolo, &mfx_tape, &mfx_pingpong, &mfx_plate, &mfx_lofi, &mfx_gate, &mfx_fuzz,
};
/* how long a tail can ring after the input stops (0: no tail), in samples: the line's length */
static const uint32_t tail[N_MFX] = {0, 0, 0, 0, 46000u, 2u * 66176u, 2u * 44118u, 0, 0, 0};

static struct mb {
    void *st;
    float knob[4], mix, on, in;                 /* smoothed: knobs, mix; on: the dry/wet switch; in: the input */
    uint32_t quiet;
    uint8_t primed, resting;
} mb[N_MFX];
static float dl[FRAMES_MAX] __attribute__((section(".bss.ram3"))), dr[FRAMES_MAX] __attribute__((section(".bss.ram3")));

uint32_t mfx_bytes(uint32_t block) { return block >= FX_MFX_FIRST && block < FX_BLOCKS ? effect[block - FX_MFX_FIRST]->bytes : 0u; }

void mfx_attach(uint32_t block, void *mem)
{
    struct mb *m = &mb[block - FX_MFX_FIRST];
    uint32_t i, n = effect[block - FX_MFX_FIRST]->bytes / 4u;
    for (i = 0; i < n; i++)
        ((uint32_t *)mem)[i] = 0;               /* all-zero: a fresh start */
    m->st = mem;
    m->primed = 0;
    m->resting = 0;
    m->on = m->in = 0.0f;
    m->quiet = 0;
}

static void clear(struct mb *m, uint32_t i)
{
    mfx_attach(FX_MFX_FIRST + i, m->st);
}

/* the two sides alike after the effect, for an alike input: only the tape always; the tremolo with no pan; the
 * lo-fi, the gate and the fuzz (the same arithmetic on both) */
static int stays_mono(uint32_t i, const struct mfx_knobs *k)
{
    const uint32_t b = FX_MFX_FIRST + i;
    return b == FX_TAPE || b == FX_LOFI || b == FX_GATE || b == FX_FUZZ || (b == FX_TREMOLO && k->c == 0.0f);
}

/* the effect on l and r; the gate and the fuzz on a mono signal take r == l as one side: half the work */
static void run(uint32_t i, void *st, float *l, float *r, uint32_t frames, const struct mfx_knobs *k, uint8_t stereo)
{
    const uint32_t b = FX_MFX_FIRST + i;
    uint32_t n;
    if (!stereo && (b == FX_GATE || b == FX_FUZZ)) {
        effect[i]->process(st, l, l, frames, k);
        for (n = 0; n < frames; n++) r[n] = l[n];
    } else
        effect[i]->process(st, l, r, frames, k);
}

void mfx_block(uint32_t block, float *l, float *r, uint32_t frames, uint8_t *stereo)
{
    const float k = 1.0f / 1023.0f;
    const uint32_t i = block - FX_MFX_FIRST;
    struct mb *m = &mb[i];
    const volatile uint16_t *p = fx_p[block];
    struct mfx_knobs kn;
    float on_t = p[P_ON] ? 1.0f : 0.0f, mix_t = (float)p[M_MIX] * k, d_on, d_mix, d_in, in_t;
    uint32_t n, j;

    if (!m->st || frames > FRAMES_MAX)
        return;
    if (on_t == 0.0f && m->on == 0.0f && (m->resting || !tail[i])) {   /* off and faded (and rung out): nothing */
        if (!m->resting) { clear(m, i); m->resting = 1; }
        return;
    }
    if (m->resting) {                           /* back on: from a clean state */
        clear(m, i);
        m->resting = 0;
    }
    for (j = 0; j < 4u; j++) {                  /* one smoothing step a block, as GalaxiaSDK's */
        float t = (float)p[M_MAIN + j] * k;
        m->knob[j] = m->primed ? m->knob[j] + 0.3f * (t - m->knob[j]) : t;
    }
    if (!m->primed) { m->mix = mix_t; m->primed = 1; }
    kn.main = m->knob[0]; kn.a = m->knob[1]; kn.b = m->knob[2]; kn.c = m->knob[3];
    kn.tempo = 0.0f;

    in_t = tail[i] ? on_t : 1.0f;               /* an echo switched off stops taking input: its tail rings out */
    d_in = (in_t - m->in) / (float)frames;
    if (!*stereo)
        for (n = 0; n < frames; n++) r[n] = l[n];
    if (on_t == 1.0f && m->on == 1.0f && mix_t == 1.0f && m->mix == 1.0f && m->in == 1.0f) {
        /* on and all wet, as it was: the effect alone (no dry to keep, nothing to blend) */
        run(i, m->st, l, r, frames, &kn, *stereo);
        if (!stays_mono(i, &kn))
            *stereo = 1;
        return;
    }
    for (n = 0; n < frames; n++) {
        float g = m->in + d_in * (float)(n + 1u);
        dl[n] = l[n];
        dr[n] = r[n];
        l[n] *= g;                              /* (g is 1 for the others: unchanged) */
        r[n] *= g;
    }
    m->in = in_t;
    run(i, m->st, l, r, frames, &kn, *stereo);

    /* the mix: the dry full up to noon, the wet full from noon; switched off, the dry alone (and an echo's tail) */
    d_on = (on_t - m->on) / (float)frames;
    d_mix = (mix_t - m->mix) / (float)frames;
    {
        float on = m->on, mx = m->mix, peak = 0.0f;
        for (n = 0; n < frames; n++) {
            float dry, wet, a;
            on += d_on;
            mx += d_mix;
            dry = mfx_clamp(2.0f - 2.0f * mx, 0.0f, 1.0f);
            wet = mfx_clamp(2.0f * mx, 0.0f, 1.0f);
            a = l[n] < 0.0f ? -l[n] : l[n];
            if (a > peak) peak = a;
            if (tail[i]) {                      /* the dry switches; the wet stays (its input did the switching) */
                l[n] = (1.0f - on + on * dry) * dl[n] + wet * l[n];
                r[n] = (1.0f - on + on * dry) * dr[n] + wet * r[n];
            } else {
                l[n] = (1.0f - on + on * dry) * dl[n] + on * wet * l[n];
                r[n] = (1.0f - on + on * dry) * dr[n] + on * wet * r[n];
            }
        }
        m->on = on_t;
        m->mix = mix_t;
        if (tail[i] && on_t == 0.0f) {          /* off: rest once the tail has been silent for a whole line */
            m->quiet = peak < 1e-5f ? m->quiet + frames : 0u;
            if (m->quiet >= tail[i]) {
                clear(m, i);
                m->resting = 1;
            }
        }
    }
    if (!stays_mono(i, &kn))
        *stereo = 1;
}
