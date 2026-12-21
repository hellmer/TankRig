/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 David Hilowitz
 * tankg-fw (2026-12-20): rv_process_f, float buffers; (2026-12-21) rv_attach, the lines in memory the chain lends. */
/* Galaxia stereo reverb: predelay -> two allpass diffusers -> 8-line feedback delay network
 * (Hadamard feedback, one-pole damping per line) -> two decorrelated outputs.
 *
 * Float, compiled for the FPU (-mfprev1). Only the audio interrupt runs float code: the main loop
 * hands over integer controls in rv_ctl, and rv_process derives the coefficients itself. */
#pragma once
#include <stdint.h>

struct rv_controls {
    volatile uint16_t decay, tone, predelay, mix, level;   /* 0..1023 */
    volatile uint8_t size;                                 /* 0..8 */
    volatile uint8_t freeze, bypass;
};
extern struct rv_controls rv_ctl;
extern const uint32_t rv_bytes;                            /* tankg-fw: the memory rv_attach wants */

void rv_attach(float *mem);                 /* tankg-fw: rv_bytes of memory for its lines; silences them */
int rv_bypassed(void);                       /* tankg-fw: fully bypassed, safe to skip */
void rv_clear(void);                        /* tankg-fw: silence its lines */
/* in place, float, full scale +-1 (tankg-fw: the chain's buffers) */
void rv_process_f(float *l, float *r, uint32_t frames);
