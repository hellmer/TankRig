/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* What the editor sees of a block while its panel is open: the levels in and out and, for the equaliser and the
 * resonance remover, the spectrum before and after it (fx_view.c). The audio only copies samples (fx_chain.c); the
 * main loop does the rest. */
#pragma once
#include <stdint.h>

#define VIEW_N 1024u                            /* samples a look (23 ms) */
#define VIEW_BANDS 48u
#define VIEW_FINE 64u                           /* watched as block + 64: a frame of 96 bands before it, 200 Hz to 12 kHz, for
                                                 * the editor to find resonances, and the same three levels */
#define VIEW_LEN (2u * VIEW_BANDS + 3u)         /* a frame: the bands before, after, then peak in, out, RMS in */

/* the audio side (fx_chain.c): the block watched (0 none), the two captures and the flag that they are full */
extern volatile uint8_t view_block, view_full;
extern int16_t view_pre[VIEW_N], view_post[VIEW_N];

void view_watch(uint32_t block, uint32_t now_ms);   /* the editor asks (again: it keeps asking while it looks) */
void view_poll(uint32_t now_ms);
/* a frame to send, 0..127 a value; 0: none yet. The caller sends it and calls view_sent(). */
uint32_t view_frame(const uint8_t **frame);
void view_sent(void);
uint32_t view_which(void);                          /* what the frame is of, as the editor asked for it */
