/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* NAM A2-Lite (Neural Amp Modeler, "Architecture 2", the 3-channel slim point of a TONE3000 A2 capture): a WaveNet
 * of 23 dilated convolutions, 3 channels, LeakyReLU, 1871 weights. The shape and the weight order follow
 * NeuralAmpModelerCore's a2_fast (MIT, Steven Atkinson and contributors); the code is new, in C.
 *
 * The weights arrive over MIDI, in the .nam's order, one 32-bit word at a time (main loop, integers only: they are
 * IEEE-754 bit patterns), straight into the layout the audio reads (one set: the block is silent while a model arrives);
 * nam_rx_end() checks them and hands them over. The model stays while the block is out of the chain. */
#pragma once
#include <stdint.h>

#define NAM_WEIGHTS 1871u

void nam_rx_begin(void);
void nam_rx_word(uint32_t index, uint32_t bits);   /* index: the word's place in the .nam's weights */
int nam_rx_end(uint32_t count);
/* the same, with the words already in the engine's own layout (as nam_word gives them): a model saved in flash */
void nam_rx_raw(uint32_t i, uint32_t bits);
uint32_t nam_word(uint32_t i);              /* the loaded model's word i, in that layout */             /* 1: checked and handed over, 0: refused */
int nam_loaded(void);
extern const uint32_t nam_bytes;            /* the memory nam_attach wants (its history) */
void nam_attach(float *mem);                /* the history, lent by the chain while NAM is in it; starts it clean */

/* in place, mono, any number of frames; in_gain / out_gain linear */
void nam_process(float *x, uint32_t frames, float in_gain, float out_gain);
