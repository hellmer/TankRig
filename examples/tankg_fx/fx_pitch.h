/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Pitch shifter: two read heads sweeping a delay line, crossfaded (a time-domain, granular shifter: low latency,
 * fine for a guitar). The low-note tracking option measures the pitch (pitch_detect, main loop, integer YIN on the
 * signal at a quarter of the rate) and makes each head's jump a whole number of periods, and longer: the splice
 * lands in phase, so low notes stop warbling and thinning. */
#pragma once
#include <stdint.h>

/* in place, mono, frames <= 128. semis -24..24, cents -100..100; tracking 0/1 */
void pitch_process(float *x, uint32_t frames, float ratio, float mix, int tracking);
/* high quality: one head, spliced where the signal matches (chords too), read through a 16-tap filter */
void pitch_hq(float *x, uint32_t frames, float ratio, float mix);
void pitch_hq_detect(void);                 /* the main loop, every few ms, instead of pitch_detect */
void pitch_feed(const float *x, uint32_t frames);   /* off: keep the line current, nothing else */
/* the main loop, every few ms: finds the period from what the audio left in the decimated ring */
void pitch_detect(void);
extern volatile uint16_t pitch_period;   /* full-rate samples, 0: none found */
extern const uint32_t pitch_bytes;      /* the memory pitch_attach wants */
void pitch_attach(float *mem);          /* its delay line, lent by the chain; silenced */
