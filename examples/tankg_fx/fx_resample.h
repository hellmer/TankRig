/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* 44.1 <-> 48 kHz around a block that wants 48 kHz (a NAM capture trained at 48 kHz): windowed-sinc interpolation,
 * 16 taps up, 20 down, cut at 19.8 kHz, 64 phases with linear interpolation between them. About 0.8 ms of delay. */
#pragma once
#include <stdint.h>

/* frames <= 128 at 44.1 kHz in x, in place; fn runs on the 48 kHz samples, in chunks of at most 128 */
void rs_process(float *x, uint32_t frames, void (*fn)(float *y, uint32_t n, void *arg), void *arg);
void rs_reset(void);
extern const uint32_t rs_bytes;             /* the memory rs_attach wants */
void rs_attach(float *mem);                 /* its tables and rings, lent by the chain; rebuilt and silenced */
