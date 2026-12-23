/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The effects with four knobs as blocks of the chain, 16..23 (fx_chain.h): GalaxiaSDK's lo-fi (examples/multifx,
 * copied unchanged as fx_m_lofi.c) and ours (fx_m_gate.c, fx_m_fuzz.c, fx_m_eq.c, fx_m_dereso.c, fx_m_comp.c, fx_m_ts.c, fx_m_sat.c). Each has its four
 * knobs and a mix, its state in the chain's pool while it is in the chain.
 *
 * Around each effect, as GalaxiaSDK's frame does it: the knobs smoothed once a block, and the mix (the dry at full
 * level up to noon while the wet comes in, then the dry fades out). Here also, for the CPU and the memory:
 *   - switched off, an effect stops running once it has faded out (a block), and starts again from a clean state
 *   - on and all wet, only the effect runs; on a mono signal it works on one side (the signal stays mono) */
#pragma once
#include <stdint.h>

uint32_t mfx_bytes(uint32_t block);
void mfx_attach(uint32_t block, void *mem);     /* its state, lent by the chain: cleared (a fresh start) */
/* the audio: one block of frames in buf_l / buf_r (in place); *stereo: whether the two sides differ */
void mfx_block(uint32_t block, float *l, float *r, uint32_t frames, uint8_t *stereo);
