/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Pitch shifter: a read head on a delay line, spliced where the signal matches itself (fifths too), read through a
 * 16-tap filter. Time domain, low latency; made for low notes, down to a bass's low B. */
#pragma once
#include <stdint.h>

/* in place, mono, frames <= 128; ratio 0.25..4 */
void pitch_process(float *x, uint32_t frames, float ratio, float mix);
void pitch_feed(const float *x, uint32_t frames);   /* off: keep the line current, nothing else */
void pitch_detect(void);                /* the main loop, every few ms: how far to jump at the next splice */
extern const uint32_t pitch_bytes;      /* the memory pitch_attach wants */
void pitch_attach(float *mem);          /* its delay line, lent by the chain; silenced */
