/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The lights, out of the tuner (which has its own, main.c): what the 15 knob LEDs and the 12 LEDs of the footswitches'
 * rings show (main loop, integers only). The knob LEDs are each of a fixed colour and only go on or off; the rings, three
 * LEDs a switch, are RGB. The same in every preset; set in the editor's block 24 and saved with the footswitches'
 * settings (fx_store.h). This file only works out the lights: main.c gives it what it needs and sends them. */
#pragma once
#include <stdint.h>

#define LT_KNOBS 15u
#define LT_SWITCHES 4u
#define LT_LEDS 12u                             /* three a switch */
/* the settings, the editor's block 24 */
enum {
    LT_K_ANIM,          /* the knobs: LK_... */
    LT_K_SPEED,         /* 0..100: a turn of the animation in 4 s .. 0.3 s */
    LT_K_LOW,           /* which knobs take part: bit n, knob n + 1 (1..8) */
    LT_K_HIGH,          /* bit n, knob n + 9 (9..15) */
    LT_R_ANIM,          /* the rings: LR_... */
    LT_R_SPEED,
    LT_R_ON,            /* 0..100: how bright a switch is while on, and while off (LT_FULL at 100) */
    LT_R_OFF,
    LT_R_COLOR,         /* one a switch: 0 the colour of what it does, or LT_OWN | red << 8 | green << 4 | blue (4 bits each) */
    LT_N = LT_R_COLOR + LT_SWITCHES
};
#define LT_OWN 0x1000u
#define LT_FULL 64u                             /* of 256: all twelve in white stay under 0.2 A, and are not blinding */
enum {
    LK_OFF,
    LK_FIXED,           /* those chosen, still */
    LK_CHASE,           /* one that travels, and starts again */
    LK_BOUNCE,          /* one that travels, and comes back */
    LK_FILL,            /* they light one by one, and go out one by one */
    LK_BLINK,
    LK_ALTERNATE,       /* one yes, one no, in turns */
    LK_TWINKLE,         /* at random */
    LK_LEVEL,           /* a level meter of the output */
    LK_TEMPO,           /* a flash on each beat of the delay's time */
    LK_USED,            /* those that do something */
    LK_N
};
enum {
    LR_STEADY,
    LR_BREATHE,         /* (those of the switches that are on; one that is off stays still, all but for the rainbow) */
    LR_WAVE,            /* as breathing, from A to D */
    LR_SPIN,            /* round each ring */
    LR_BLINK,
    LR_LEVEL,           /* as bright as the output is loud */
    LR_TEMPO,           /* a flash on each beat of the delay's time, that fades */
    LR_RAINBOW,         /* every ring, on (bright) or off (faint) */
    LR_N
};
#define LT_BYTES 16u                            /* as saved */

extern uint16_t lt_cfg[LT_N];
extern uint16_t lt_dirty;                       /* bit p: send setting p to the editor */
extern uint8_t lt_changed;                      /* a setting changed: save them */
void lt_defaults(void);                         /* as before there were settings: the knobs dark, the rings still */
int lt_set(uint32_t p, uint32_t v);             /* 0: refused */
void lt_pack(uint8_t *b);                       /* LT_BYTES, for the flash, and back (what is not valid: the default) */
void lt_unpack(const uint8_t *b);

/* the time goes on: the output's peak since the last call (0..8388607) and the length of a beat */
void lt_tick(uint32_t now_ms, uint32_t peak, uint32_t beat_ms);
uint32_t lt_knobs(uint32_t used);               /* the knob LEDs, bit n: knob n + 1; used: those that do something */
/* the rings: each switch's own colour (all 0: it does nothing) and whether it is on -> 12 x (red, green, blue) */
void lt_rings(const uint8_t color[LT_SWITCHES][3], uint32_t on, uint8_t *rgb);
