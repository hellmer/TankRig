/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The Tank-G effects chain: three blocks (overdrive, delay, reverb) in any order, then the master volume.
 *
 * Float, in the audio interrupt only: the main loop writes integer parameters (0..1023) in fx_p, and fx_process
 * derives the coefficients itself, once per block, and glides to them.
 *
 * Blocks and parameters are numbered as in the editor's MIDI protocol (docs/EDITOR.md):
 *   block 0 global: 0 volume, 1..3 the block in chain slot 1..3 (1 overdrive, 2 delay, 3 reverb), 4 mute
 *   block 1 overdrive: 0 on, 1 drive, 2 tone, 3 level
 *   block 2 delay: 0 on, 1 time, 2 repeats, 3 mix, 4 tone of the repeats
 *   block 3 reverb: 0 on, 1 decay, 2 tone, 3 mix, 4 predelay, 5 size */
#pragma once
#include <stdint.h>

enum { FX_GLOBAL, FX_OD, FX_DLY, FX_RV, FX_BLOCKS };
#define FX_PARAMS 8u
enum { G_VOLUME, G_SLOT1, G_SLOT2, G_SLOT3, G_MUTE, G_N };
enum { P_ON, OD_DRIVE = 1, OD_TONE, OD_LEVEL, OD_N };
enum { DLY_TIME = 1, DLY_REPEATS, DLY_MIX, DLY_TONE, DLY_N };
enum { RV_DECAY = 1, RV_TONE, RV_MIX, RV_PREDELAY, RV_SIZE, RV_N };

extern volatile uint16_t fx_p[FX_BLOCKS][FX_PARAMS];
extern const uint8_t fx_nparams[FX_BLOCKS];
extern const uint16_t fx_pmax[FX_BLOCKS][FX_PARAMS];   /* each parameter's largest value (1 for a switch) */

void fx_init(void);
int fx_set(uint32_t block, uint32_t param, uint32_t v);   /* from the main loop; 0: no such parameter */
/* in: interleaved signed 24-bit, the left input feeds the chain (mono); out: both outputs */
void fx_process(const int32_t *in, int32_t *out, uint32_t frames);
