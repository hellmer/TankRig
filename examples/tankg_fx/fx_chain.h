/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The Tank-G effects chain: up to eight blocks in any order, in series or with a stretch of it split in two
 * parallel paths, then the master volume. A block out of the chain
 * holds no memory (fx_chain.c).
 *
 * Float, in the audio interrupt only: the main loop writes integer parameters (0..1023) in fx_p, and fx_process
 * derives the coefficients itself, once per block, and glides to them.
 *
 * Blocks and parameters are numbered as in the editor's MIDI protocol (docs/EDITOR.md); 6, 7 and 8 are the
 * protocol's meters, store and footswitches, not blocks of the chain:
 *   block 0 global: 0 volume, 1 mute, 2 tuner (mutes the output), 3 second core for NAM, 4..11 the block in chain
 *                   slot 1..8 (0 empty), 12 the idle-noise remover (fx_hum.c; on by default, kept in flash)
 *   block 1 overdrive: 0 on, 1 drive, 2 tone, 3 level
 *   block 2 delay: 0 on, 1 time, 2 repeats, 3 mix, 4 tone of the repeats
 *   block 3 reverb: 0 on, 1 decay, 2 tone, 3 mix, 4 predelay, 5 size
 *   block 4 NAM: 0 on, 1 input (0..1023: -12..+24 dB), 2 output (-30..+12 dB), 3 a model is loaded (read only),
 *                4 run it at 48 kHz (resampled: for a capture trained at 48 kHz)
 *   block 5 pitch: 0 on, 1 semitones (0..48: -24..+24), 2 cents (0..200: -100..+100), 3 mix
 *   block 9 the parallel paths (not a block of the chain: it has no slot): 0 the slots in path A and 1 those in
 *                   path B (bit s: slot s + 1; both 0: all in series), 2 level of A and 3 of B (0 silent, 1..120:
 *                   -47.5..+12 dB in half dB), 4 B's polarity inverted. The signal splits at the first slot in either
 *                   and the paths are added after the last; a path with no blocks carries the signal as it was there
 *   block 10 cabinet (fx_ir.c): 0 on, 1 level (-24..+24 dB); which impulse response: fx_store.h
 *   block 11 the preset's scenes (fx_scene.h; neither a block of the chain): 0 the one in use, 1 how many; fx_set refuses
 *                   them, fx_scene.c sets them
 *   block 12 what the pedal's knobs 2..15 do (fx_knob.h; nor this one); fx_set refuses them, fx_knob.c sets them
 *   blocks 16..23, effects with four knobs (fx_mfx.c): 0 on, 1..4 its knobs (main, a, b, c), 5 mix
 *     16 lo-fi (GalaxiaSDK's), 17 noise gate (fx_m_gate.c), 18 fuzz (fx_m_fuzz.c), 19 equaliser (fx_m_eq.c),
 *     20 resonance remover (fx_m_dereso.c), 21 compressor (fx_m_comp.c; its 5 is the output level, it has no mix);
 *     the resonance remover has thirteen more: 6..13 its four fixed cuts, frequency and depth each, 14..17 the width of
 *     each, 18 the highs given back after them;
 *     the equaliser has its own twelve instead: 0 on, 1..11 (fx_m_eq.c);
 *     22 Tube Screamer (fx_m_ts.c): 0 on, 1 drive, 2 tone, 3 level, 4 mix;
 *     23 saturation (fx_m_sat.c): 0 on, 1 drive, 2 tone, 3 level, 4 mix, 5 its kind (0 tape, 1 triode, 2 pentode,
 *     3 transformer, 4 transistor)
 *   block 24 is the editor's for the lights (main.c): one more effect goes at 25 or in 13..15 */
#pragma once
#include <stdint.h>

/* (9..15 were GalaxiaSDK's chorus, flanger, phaser, tremolo, tape echo, ping-pong and plate, taken out 2026-12-22:
 * 9 is the parallel paths now, 10 the cabinet, 11 the scenes and 12 the knobs, 13..15 stay unused, so presets and the editor keep the others' numbers) */
enum { FX_GLOBAL, FX_OD, FX_DLY, FX_RV, FX_NAM, FX_PITCH, FX_PAR = 9, FX_IR, FX_SCENE, FX_KNOBS, FX_LOFI = 16, FX_GATE, FX_FUZZ, FX_EQ, FX_DERESO, FX_COMP, FX_TS, FX_SAT, FX_BLOCKS };
#define FX_MFX_FIRST FX_LOFI
#define FX_SLOTS 8u
#define FX_PARAMS 19u                            /* (32 at most: ed_dirty in main.c has a bit for each) */
#define FX_IS_BLOCK(b) ((b) >= FX_OD && (b) < FX_BLOCKS && ((b) <= FX_PITCH || (b) == FX_IR || (b) >= FX_MFX_FIRST))
enum { G_VOLUME, G_MUTE, G_TUNER, G_CPU1, G_SLOT1, G_HUM = G_SLOT1 + FX_SLOTS, G_N };
enum { P_ON, OD_DRIVE = 1, OD_TONE, OD_LEVEL, OD_N };
enum { DLY_TIME = 1, DLY_REPEATS, DLY_MIX, DLY_TONE, DLY_N };
enum { RV_DECAY = 1, RV_TONE, RV_MIX, RV_PREDELAY, RV_SIZE, RV_N };
enum { NAM_IN = 1, NAM_OUT, NAM_LOADED, NAM_RATE48, NAM_N };
enum { PS_SEMI = 1, PS_CENTS, PS_MIX, PS_N };     /* (presets of older versions may hold a 4 and a 5: ignored) */
enum { IR_LEVEL = 1, IR_N };
enum { PAR_A, PAR_B, PAR_LEVEL_A, PAR_LEVEL_B, PAR_INVERT, PAR_N };
#define PAR_LEVEL 84u                           /* the levels' default, -6 dB: two equal paths add up to the signal */
#define PAR_LEVEL_MAX 120u
enum { M_MAIN = 1, M_A, M_B, M_C, M_MIX, M_N };
enum { DR_CUT1 = M_N, DR_Q = DR_CUT1 + 8, DR_BRIGHT = DR_Q + 4, DR_N };  /* the resonance remover: after M_MIX, four pairs, four widths */
enum { TS_DRIVE = 1, TS_TONE, TS_LEVEL, TS_MIX, TS_N };
enum { SAT_DRIVE = 1, SAT_TONE, SAT_LEVEL, SAT_MIX, SAT_KIND, SAT_FROM, SAT_TO, SAT_N };    /* (from, to: what saturates; 0 and 1023, all) */
#define EQ_N 12u                                /* the equaliser: on and its eleven (fx_m_eq.c), no mix */

extern volatile uint16_t fx_p[FX_BLOCKS][FX_PARAMS];
extern const uint8_t fx_nparams[FX_BLOCKS];
extern const uint16_t fx_pmax[FX_BLOCKS][FX_PARAMS];   /* each parameter's largest value (1 for a switch) */

int fx_init(void);                          /* 0: a module's memory size disagrees with the chain's pool layout */
uint32_t fx_pool_bytes(void);               /* the blocks' shared memory, and how much the chain holds now */
uint32_t fx_pool_used(void);
/* the meters: each block's time in the audio interrupt (in fx_ticks() units, accumulated: the main loop takes and
 * clears them) and memory */
extern volatile uint32_t fx_block_ticks[FX_BLOCKS];
uint32_t fx_ticks(void);                    /* the firmware provides it (TIMER4, 24 MHz) */
uint32_t fx_bytes(uint32_t block);          /* 0 while the block is out of the chain */
int fx_set(uint32_t block, uint32_t param, uint32_t v);   /* from the main loop; 0: no such parameter */
/* all FX_SLOTS slots and the slots in each path (PAR_A, PAR_B) at once; 0: not a chain, or it does not fit */
int fx_set_chain(const uint8_t *slot, uint32_t a, uint32_t b);
void fx_poll(uint32_t now_ms);                       /* the main loop: the detectors, the NAM model's state */
/* in: interleaved signed 24-bit, the left input feeds the chain (mono); out: both outputs */
void fx_process(const int32_t *in, int32_t *out, uint32_t frames);
