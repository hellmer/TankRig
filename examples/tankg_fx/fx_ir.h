/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The cabinet (block 10): convolution with an impulse response, up to 4096 samples (93 ms at the pedal's 44,118 Hz),
 * with no added latency. Mono: on the sum of both sides, as NAM.
 *
 * Uniformly partitioned overlap-save in the frequency domain, one partition per audio block of 128 samples. The CPU
 * goes with the response's length: one transform in, one out and a multiply-add per bin and partition.
 *
 * The response lives in the pedal's flash (fx_store.c). The main loop hands it over 128 samples at a time, integers
 * only, and the audio transforms each piece while the block is silent, so what it heard meanwhile is in its history
 * and the response comes in whole. */
#pragma once
#include <stdint.h>

#define IR_PART 128u                            /* a partition: the audio block (nothing else runs) */
#define IR_PARTS 32u
#define IR_MAX (IR_PART * IR_PARTS)
#define IR_NONE 127u

/* the main loop */
extern volatile uint8_t ir_want;                /* the response the block should play (IR_NONE: none, the signal passes) */
extern volatile uint8_t ir_have;                /* the one it holds: until they agree, the block is silent. The main
                                                 * loop may only set it to IR_NONE */
void ir_rx_begin(uint32_t samples, uint32_t sum, uint32_t gain_bits);   /* sum: of |sample|, >> 12 and rounded up */
int ir_rx_on(void);                             /* 0: it is in; or the block came back into the chain: start over */
uint8_t *ir_rx_buf(void);                       /* room for the next 128 samples, 24-bit little-endian; 0: not yet */
void ir_rx_part(uint32_t p);                    /* they are there: partition p */
void ir_rx_end(uint32_t id);                    /* after the last one was taken: play it (what never ends never plays) */

/* the audio */
extern const uint32_t ir_bytes;
void ir_attach(float *mem);
void ir_rest(void);                             /* instead of ir_process while the block is off */
void ir_process(float *x, float gain);          /* in place, IR_PART samples */
