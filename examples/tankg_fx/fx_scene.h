/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Scenes: up to four sets of settings inside a preset, to change several blocks at once with one press (main loop,
 * integers only).
 *
 * A scene holds every block's switch and knobs, and the parallel paths' levels and polarity. The rest belongs to the
 * preset and is the same in all its scenes: the chain and its paths, the capture and its rate, the cabinet's response
 * and the footswitches; the volume and the mute are the pedal's. So a change of scene loads nothing and moves no
 * memory: it writes fx_p right after an audio block, and the blocks glide to it as they do to a knob, with their tails.
 *
 * What is playing is always fx_p: whatever changes it (the editor, a footswitch, a knob) changes the scene in use, and
 * it is still there on coming back to it. The preset keeps them all when it is saved, and loads in its first one.
 * fx_p[FX_SCENE] is for the editor: which one is in use and how many there are (docs/EDITOR.md, block 11). */
#pragma once
#include <stdint.h>
#include "fx_chain.h"

#define SCENES 4u
/* the values in a scene: by block number, then those added to a block later (the resonance remover's fixed cuts) and the blocks since, so what is
 * new goes at the end and older presets' scenes are its beginning */
#define SCENE_N (OD_N + DLY_N + RV_N + (NAM_N - 2u) + PS_N + (PAR_N - 2u) + IR_N + 5u * M_N + EQ_N + TS_N + DR_N - M_N + SAT_N)
#define SCENE_N13 (SCENE_N - 2u)                /* (those of TGPD: before the saturation's range) */
#define SCENE_N12 (SCENE_N - SAT_N)             /* (those of TGPB and TGPC: before the saturation) */
#define SCENE_N10 (SCENE_N12 - 4u)                /* (those of TGPA: one width for the four cuts, the last value; no highs) */
#define SCENE_N9 (SCENE_N12 - (DR_N - M_N))       /* (those of TGP9: before the resonance remover's fixed cuts) */
#define SCENE_N8 (SCENE_N9 - TS_N)              /* (those of TGP8: before the Tube Screamer) */
#define SCENE_N7 (SCENE_N8 - M_N)               /* (those of TGP7: before the compressor) */
enum { SN_CUR, SN_COUNT,                        /* the editor's block 11: these two are sent, */
       SN_ADD, SN_DELETE, SN_COPY, SN_SAME };   /* and these are orders */
#define SAME_ALL 15u                            /* scene_same: every parameter of the block */

int scene_init(void);                           /* 0: SCENE_N disagrees with the blocks' parameters */
int scene_go(uint32_t s);                       /* these return 0 if there is no such scene (or no room for one more) */
int scene_step(int dir);                        /* the next (1) or the previous (-1), wrapping */
int scene_add(void);                            /* one more, last, as the one in use; and to it */
int scene_delete(uint32_t s);                   /* (not the only one) */
int scene_copy(uint32_t s);                     /* the one in use over scene s */
int scene_same(uint32_t block, uint32_t param); /* what is playing now, in every scene */
extern uint8_t scene_moves;                     /* counts the changes of scene: the display shows them */

/* for the preset: scene s's value of a parameter (what is not in the scenes: the one in use) */
void scene_keep(void);                          /* before the next two: what is playing, into its scene */
uint32_t scene_value(uint32_t s, uint32_t block, uint32_t param);
void scene_write(uint32_t s, uint8_t *b);       /* SCENE_N u16, little-endian */
/* a preset came in: fx_p is its first scene, and b holds the others, one after another (count - 1 of them, of `held`
 * values each: the blocks after those stay as fx_p has them) */
void scene_load(const uint8_t *b, uint32_t count, uint32_t held);
