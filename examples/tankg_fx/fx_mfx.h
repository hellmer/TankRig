/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* GalaxiaSDK's effects (examples/multifx, copied unchanged as fx_m_*.c) as blocks of the chain: blocks 9..16
 * (fx_chain.h). Each has its four knobs and a mix, its state in the chain's pool while it is in the chain.
 *
 * Around each effect, as GalaxiaSDK's frame does it: the knobs smoothed once a block, and the mix (the dry at full
 * level up to noon while the wet comes in, then the dry fades out). Here also, for the CPU and the memory:
 *   - switched off, an effect stops running once it has faded out (a block), and starts again from a clean state;
 *     the echoes and the plate (tape, ping-pong, plate) stop taking input instead and let their tail ring out, then
 *     rest once it has been silent for as long as their line is long
 *   - a mono signal stays mono through the tape echo (mono in, mono out), and through the lo-fi and the tremolo
 *     while their two sides come out alike; the others make it stereo */
#pragma once
#include <stdint.h>

uint32_t mfx_bytes(uint32_t block);
void mfx_attach(uint32_t block, void *mem);     /* its state, lent by the chain: cleared (a fresh start) */
/* the audio: one block of frames in buf_l / buf_r (in place); *stereo: whether the two sides differ */
void mfx_block(uint32_t block, float *l, float *r, uint32_t frames, uint8_t *stereo);
