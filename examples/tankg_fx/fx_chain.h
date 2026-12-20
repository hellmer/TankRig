/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The Tank-G effects chain: overdrive -> delay -> reverb (fx_reverb.c) -> master volume.
 *
 * Float, in the audio interrupt only: the main loop hands over integer controls in fx_ctl, and fx_process
 * derives the coefficients itself, once per block, and glides to them. */
#pragma once
#include <stdint.h>

struct fx_controls {
    volatile uint16_t drive, tone, od_level;    /* overdrive, 0..1023 */
    volatile uint16_t time, feedback, dly_mix;  /* delay, 0..1023 */
    volatile uint16_t volume;                   /* master, 0..1023 (1023: unity) */
    volatile uint8_t od_on, dly_on, rv_on, mute;
};
extern struct fx_controls fx_ctl;

void fx_init(void);
/* in: interleaved signed 24-bit, the left input feeds the chain (mono); out: both outputs */
void fx_process(const int32_t *in, int32_t *out, uint32_t frames);
