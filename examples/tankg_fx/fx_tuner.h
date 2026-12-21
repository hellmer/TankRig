/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The tuner: while it is on (global parameter 2, or a footswitch) the output is silent and the input's pitch goes to
 * the editor. The audio keeps the input at half the rate (22 kHz, int16) in a ring; the main loop runs YIN on it
 * (integers only) every 40 ms: the period to 1/128 of a sample (parabolic interpolation), averaged over the last
 * detections that agree. Range 30 Hz (a bass's low B) to 1.4 kHz. The pedal reports the frequency; the editor
 * names the note and the cents. */
#pragma once
#include <stdint.h>

void tuner_feed(const float *x, uint32_t frames);   /* the audio interrupt */
void tuner_detect(uint32_t now_ms);                 /* the main loop, while the tuner is on */
/* the last frequency found, in hundredths of a hertz (0: no note), and a counter that moves with each update */
extern volatile uint32_t tuner_chz, tuner_seq;
