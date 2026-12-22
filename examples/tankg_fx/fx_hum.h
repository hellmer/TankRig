/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The idle-noise remover, ahead of the chain and on by default (global parameter G_HUM; fx_hum.c). */
#pragma once
#include <stdint.h>

void hum_process(float *x, uint32_t frames, uint32_t on);   /* the input, mono, in place; up to 128 frames */
extern volatile uint32_t hum_level;     /* the noise learned, its peak in millionths of full scale (0: none yet) */
extern volatile uint8_t hum_open;       /* 1: letting the signal through */
