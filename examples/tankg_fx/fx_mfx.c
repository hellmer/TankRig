/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors
 * The mix law and the knob smoothing follow GalaxiaSDK's examples/multifx/fx_multi.c (David Hilowitz, MPL-2.0). */
/* The effects with four knobs as blocks of the chain: GalaxiaSDK's lo-fi and ours (see fx_mfx.h). */
#include "fx_mfx.h"
#include "fx_multi.h"
#include "fx_chain.h"
#include "fx_dsp.h"
#include "fx_view.h"

#define FRAMES_MAX 128u
#define N_MFX (FX_BLOCKS - FX_MFX_FIRST)

static const struct mfx_effect *const effect[N_MFX] = {&mfx_lofi, &mfx_gate, &mfx_fuzz, &mfx_eq, &mfx_dereso, &mfx_comp, &mfx_ts};

static struct mb {
    void *st;
    float knob[4], mix, on;                     /* smoothed: knobs, mix; on: the dry/wet switch */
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
    m->on = 0.0f;
}

static void clear(struct mb *m, uint32_t i)
{
    mfx_attach(FX_MFX_FIRST + i, m->st);
}


/* the effect on l and r; on a mono signal r == l, one side: half the work (each effect does the same arithmetic on
 * both sides, so the signal stays mono after it) */
static void run(uint32_t i, void *st, float *l, float *r, uint32_t frames, const struct mfx_knobs *k, uint8_t stereo)
{
    uint32_t n;
    if (!stereo) {
        effect[i]->process(st, l, l, frames, k);
        for (n = 0; n < frames; n++) r[n] = l[n];
    } else
        effect[i]->process(st, l, r, frames, k);
}

static void block_run(uint32_t block, float *l, float *r, uint32_t frames, uint8_t *stereo)
{
    const float k = 1.0f / 1023.0f;
    const uint32_t i = block - FX_MFX_FIRST;
    struct mb *m = &mb[i];
    const volatile uint16_t *p = fx_p[block];
    struct mfx_knobs kn;
    float on_t = p[P_ON] ? 1.0f : 0.0f, d_on, d_mix;
    float mix_t = block == FX_EQ || block >= FX_COMP ? 1.0f : (float)p[M_MIX] * k;   /* (no mix, or its own) */
    uint32_t n, j;

    if (!m->st || frames > FRAMES_MAX)
        return;
    if (on_t == 0.0f && m->on == 0.0f) {        /* off and faded: nothing */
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
    kn.p = p;

    if (!*stereo)
        for (n = 0; n < frames; n++) r[n] = l[n];
    if (on_t == 1.0f && m->on == 1.0f && mix_t == 1.0f && m->mix == 1.0f) {
        run(i, m->st, l, r, frames, &kn, *stereo);   /* on and all wet, as it was: the effect alone */
        return;
    }
    for (n = 0; n < frames; n++) {
        dl[n] = l[n];
        dr[n] = r[n];
    }
    run(i, m->st, l, r, frames, &kn, *stereo);

    /* the mix: the dry full up to noon, the wet full from noon; switched off, the dry alone */
    d_on = (on_t - m->on) / (float)frames;
    d_mix = (mix_t - m->mix) / (float)frames;
    {
        float on = m->on, mx = m->mix;
        for (n = 0; n < frames; n++) {
            float dry, wet;
            on += d_on;
            mx += d_mix;
            dry = mfx_clamp(2.0f - 2.0f * mx, 0.0f, 1.0f);
            wet = mfx_clamp(2.0f * mx, 0.0f, 1.0f);
            l[n] = (1.0f - on + on * dry) * dl[n] + on * wet * l[n];
            r[n] = (1.0f - on + on * dry) * dr[n] + on * wet * r[n];
        }
        m->on = on_t;
        m->mix = mix_t;
    }
}

/* the editor's view (fx_view.h): the left side before and after the block, until the capture is full */
static uint32_t view_at;
static void grab(int16_t *to, const float *x, uint32_t frames)
{
    uint32_t n;
    for (n = 0; n < frames && view_at + n < VIEW_N; n++) {
        float v = x[n] * 32767.0f;
        to[view_at + n] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
    }
}

void mfx_block(uint32_t block, float *l, float *r, uint32_t frames, uint8_t *stereo)
{
    const int look = block == view_block && !view_full;
    if (look) grab(view_pre, l, frames);
    block_run(block, l, r, frames, stereo);
    if (look) {
        grab(view_post, l, frames);
        view_at += frames;
        if (view_at >= VIEW_N) { view_at = 0; view_full = 1; }
    }
}
