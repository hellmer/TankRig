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
#define NAM_FRAMES 160u                         /* nam_process's most at a time (128 at 44.1 kHz are 139 or 140 at 48) */

void nam_rx_begin(void);
void nam_rx_word(uint32_t index, uint32_t bits);   /* index: the word's place in the .nam's weights */
int nam_rx_end(uint32_t count);
/* the same, with the words already in the engine's own layout (as nam_word gives them): a model saved in flash */
void nam_rx_raw(uint32_t i, uint32_t bits);
uint32_t nam_word(uint32_t i);              /* the loaded model's word i, in that layout */
int nam_loaded(void);
int nam_loading(void);                      /* a model is coming in (silent meanwhile) */
void nam_quiet(int on);                     /* 1: fade the output out (the audio; nam_rx_begin waits for it) */
int nam_is_quiet(void);
void nam_restart(void);                     /* the next block starts from an empty history (and fades in) */
extern const uint32_t nam_bytes;            /* the memory nam_attach wants (its history) */
void nam_attach(float *mem);                /* the history, lent by the chain while NAM is in it; starts it clean */

/* in place, mono, at most NAM_FRAMES frames; in_gain / out_gain linear */
void nam_process(float *x, uint32_t frames, float in_gain, float out_gain);

/* second core: with nam_cpu1(1) the first half of each sub-block's layers runs on CPU1 while CPU0 runs the second half
 * of the sub-block before (a two-stage pipeline: 32 samples later).
 * The output is the same bit for bit either way. main.c provides the two hooks (only its translation unit can call the
 * CPU1 API): nam_hw_run hands fn(arg) over (1) or refuses (0); nam_hw_wait gives 0 when it ran, -1 when CPU1 retired. */
void nam_cpu1(int on);
uint32_t nam_late(void);                    /* the pipeline's delay now, in samples at its rate (0 with one core) */
int nam_cpu1_state(void);                   /* 0 off, 1 on and working, 2 on but CPU1 refused or retired (CPU0 does it) */
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg);
int nam_hw_wait(void);
