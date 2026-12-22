/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The footswitches: each one has an action for a tap, a double tap and a long press (main loop, integers only).
 *
 * Gestures, per switch: with only a tap action it acts on the press, at once. With a long-press action the tap acts
 * on the release (a hold past fs_long_ms is the long press, acting while still held). With a double-tap action the
 * tap waits fs_double_ms after the release for a second press; the second press is the double tap, on the press.
 * A momentary action on the tap (block or mute) is on while held and goes back on release: that switch then has no
 * double tap or long press. A preset loaded while it is held leaves the preset's value alone on release.
 *
 * Each preset keeps its own actions, except the preset changes, which are the same in every preset (fs_preset_apply).
 * An action is type << 7 | argument (the editor's 14-bit NRPN value): */
#pragma once
#include <stdint.h>

enum {
    FA_NONE,
    FA_TOGGLE,          /* argument: a block (1..5, 16..20), its on / off */
    FA_MOMENTARY,       /* the block on (or off, if it was on) while held; tap only */
    FA_MUTE,            /* mute on / off */
    FA_MUTE_MOM,        /* mute while held; tap only */
    FA_PRESET_NEXT,     /* the next / previous saved preset (wraps) */
    FA_PRESET_PREV,
    FA_PRESET,          /* argument: preset 0..14 */
    FA_TAP_TEMPO,       /* the delay time from the last two presses (40 ms .. 1.18 s) */
    FA_TUNER,           /* the tuner on (the output silent while it is on); in the tuner any footswitch leaves it */
    FA_SCENE,           /* argument: scene 0..3 of the preset (one it does not have: nothing) */
    FA_SCENE_NEXT,      /* its next / previous scene (wraps) */
    FA_SCENE_PREV,
    FA_TYPES
};
#define FS_SWITCHES 4u
enum { FG_TAP, FG_DOUBLE, FG_LONG, FG_N };
/* the editor's block 8: params 0..11 switch * 3 + gesture (A tap, A double, A long, B tap, ...), 12 the long press
 * in ms (300..2000), 13 the double-tap window in ms (150..600) */
#define FS_PARAMS (FS_SWITCHES * FG_N + 2u)
#define FS_LONG_P (FS_SWITCHES * FG_N)
#define FS_DOUBLE_P (FS_LONG_P + 1u)

extern uint16_t fs_cfg[FS_PARAMS];
extern uint16_t fs_dirty;                       /* bit p: send parameter p to the editor */
extern uint8_t fs_changed;                      /* the configuration changed: save it */
void fs_defaults(void);
int fs_set(uint32_t p, uint32_t v);             /* 0: refused */
/* main loop: the debounced switches (bit n: switch n down) and the time */
void fs_poll(uint32_t down_bits, uint32_t now_ms);
void fs_preset_loaded(void);
void fs_let_go(void);                           /* the blocks that momentary actions hold go back now, not on release */
/* a preset's footswitch actions (12, as params 0..11): each slot takes the preset's, except where either is a
 * preset change (next, previous, fixed), which stays as it is in every preset, so a preset can always be left */
void fs_preset_apply(const uint16_t *a);                    /* (momentary actions held across it: leave the new values) */
/* what an action does to the chain and to the editor (main.c) */
void fs_mark(uint32_t block, uint32_t param);   /* a parameter the switch changed: tell the editor */
