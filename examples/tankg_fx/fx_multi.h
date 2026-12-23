/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 David Hilowitz
 * tankg-fw (2026-12-21): only the effect interface of examples/multifx/fx_multi.h, for its effects copied here
 * (fx_m_*.c); each runs as its own block of the chain (fx_mfx.c), its state in the chain's memory pool. */
/* Every effect has the same shape: its state is a struct, and an all-zero state is a valid fresh start.
 * process() gets the dry signal in l[] and r[] and leaves its wet signal there. Knobs arrive as 0..1, already
 * smoothed. */
#pragma once
#include <stdint.h>

#define MFX_ARENA_BYTES (272u * 1024u)         /* (their own limit, for their checks; the pool decides here) */

struct mfx_knobs {
    float main;                                 /* time, depth, rate, decay or crush */
    float a, b, c;
    float tempo;                                /* tap tempo in seconds, 0 = none (the time knobs rule) */
    const volatile uint16_t *p;                 /* the block's parameters raw (the equaliser's eleven, the compressor's level) */
};

struct mfx_effect {
    const char *name;
    uint32_t bytes;                             /* its state */
    void (*process)(void *state, float *l, float *r, uint32_t frames, const struct mfx_knobs *k);
};

/* the resonance remover lets one zone be heard alone, while the editor asks: 0 no, 1..127 where, 100 Hz to 12 kHz
 * (main.c sets it and lets it go; it is in no preset) */
extern volatile uint8_t mfx_listen;

extern const struct mfx_effect mfx_lofi, mfx_gate, mfx_fuzz, mfx_eq, mfx_dereso, mfx_comp, mfx_ts, mfx_sat;
