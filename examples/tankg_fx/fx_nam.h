/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* NAM A2-Lite (Neural Amp Modeler, "Architecture 2", the 3-channel slim point of a TONE3000 A2 capture): a WaveNet
 * of 23 dilated convolutions, 3 channels, LeakyReLU, 1871 weights. The shape and the weight order follow
 * NeuralAmpModelerCore's a2_fast (MIT, Steven Atkinson and contributors); the code is new, in C.
 *
 * The weights arrive over MIDI (main loop, integers only: they are moved as 32-bit words) into a staging area;
 * nam_publish() permutes them into the layout the audio interrupt reads and hands them over. */
#pragma once
#include <stdint.h>

#define NAM_WEIGHTS 1871u

extern uint32_t nam_stage[NAM_WEIGHTS];     /* the main loop fills it, as IEEE-754 bit patterns */
/* checks the staged weights (finite, sane) and swaps them in at the next audio block: 1 done, 0 refused */
int nam_publish(void);
int nam_loaded(void);
extern const uint32_t nam_bytes;

/* in place, mono, frames <= 128; in_gain / out_gain linear */
void nam_process(float *x, uint32_t frames, float in_gain, float out_gain);
