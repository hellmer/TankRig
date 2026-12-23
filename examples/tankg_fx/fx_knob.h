/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* What the pedal's knobs 2..15 do (main loop, integers only): each one a parameter of a block, or nothing. Knob 1 is
 * always the master volume (main.c). Every preset keeps its own (fx_store.c); one from before them has none.
 *
 * fx_p[FX_KNOBS], the editor's block 12: 0..13 the function of knobs 2..15, block << 5 | parameter, 0 nothing (which
 * would be the master volume); 14 the knob turned last, 2..15 (read only, sent each time: the editor shows which it is).
 *
 * A knob takes its parameter over when it is turned, not before: a preset, a scene, a footswitch or the editor may have
 * left the parameter somewhere else than the knob is, and it stays there until the knob moves by KN_GRAB. Then it goes to
 * where the knob is and follows it, until something else changes the parameter. */
#pragma once
#include <stdint.h>
#include "fx_chain.h"

#define KNOBS 14u                               /* knobs 2..15 */
#define KN_MOVED KNOBS
#define KN_N (KNOBS + 1u)
#define KN(block, param) ((block) << 5 | (param))
#define KN_GRAB 16u                             /* of 1023 */

int kn_set(uint32_t k, uint32_t v);             /* the function of knob k + 2; 0: refused */
void kn_preset_apply(const uint8_t *b);         /* a preset's KNOBS u16, little-endian (0: it has none) */
void kn_turn(uint32_t k, uint32_t pos);         /* main loop: where knob k + 2 is now, steady, 0..1023 */
uint32_t kn_mask(void);                         /* the knobs that do something: bit n, knob n + 1 (the volume always) */
