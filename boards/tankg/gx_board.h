/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors
 * The audio link is boards/galaxia/gx_board.h's (MPL-2.0, David Hilowitz). */
/* M-VAVE Tank-G v2 for felucca-bsp, with the interface of boards/galaxia/gx_board.h (runtime/gx_runtime.c builds
 * on it). Controls checked on a unit with examples/tankg_probe (2026-12-20); audio and PC0/PC10 from the stock
 * firmware 099 (docs/TANKG.md), not yet heard on a unit:
 *
 *   audio      ALNK0 on the port A group: PA4 MCLK, PA5 SCLK, PA6 LRCK, PA7 out, PA8 in; 44,118 Hz, 24-bit
 *   PC0, PC10  driven low by the stock firmware just before it starts the audio (purpose unknown: a mute or an
 *              amplifier enable?); done the same here
 *   knobs      15, through two 8-way multiplexers selected by PC6/PC7/PC8: positions 0..7 into SARADC channel 3
 *              (PB1), 8..15 into channel 8 (PC9). gx_in.knob[k] is knob k+1, left to right, top to bottom
 *   switches   footswitches A PA10, B PH9, C PH7, D PH6: low while pressed, pulled up
 *   panel      the 7-segment display and the 15 knob LEDs: one 29-bit shift register, bit-banged (stock firmware
 *              099, read from its code, 2026-12-21): PA0 select (low while sending), PA2 clock (rises with the data
 *              set), PA3 data, active low (a 1 in the word is sent as a low), bit 28 first; PA1 low. Bits 0..14 the
 *              knob LEDs (each of a fixed colour: white, red, 2 purple, 2 blue, 2 green, 6 red, white), 16..22
 *              segments a..g, 23 the dot, 27 and 28 the indicator over the display (green, red: seen on a unit,
 *              2026-12-22), 24..26 unknown. The stock code never lights a knob LED without 27 or 28 (read from its
 *              code, 2026-12-23: outside the tuner it always sets 27), so send one of the two with them. gx_panel(word) sends one word, 1 = lit (about 0.1 ms, main loop)
 *   LEDs       the footswitch RGB LEDs: 12, three a switch (switch * 3 + 0..2), WS2812-type on PC10 through SPI1 with
 *              DMA, as the stock firmware 099 drives them (read from its code): IOMAP_CON1
 *              |= 0x10, SPI1 CON 0x4021, BAUD 9, one SPI byte a bit (0x60 a 0, 0x7E a 1), 36 zero bytes (the reset)
 *              and 24 bytes a LED, sent as green, red, blue (the stock code lights A purple, B
 *              blue, C green and D red, the colours of their knobs). tg_leds(rgb)
 *              starts a frame if the last one is out; gx_led() does nothing
 *
 *   gx_board_init(), gx_scan_tick() (10 kHz), gx_audio_init(...): as on the Galaxia */
#pragma once
#include <stdint.h>
#include "fm1_cc.h"
#include "fm1_time.h"
#include "fm1_irq.h"
#include "fm1_gpio.h"
#include "fm1_adc.h"

#define GX_PA_AUDIO_OUT ((1u << 4) | (1u << 5) | (1u << 6) | (1u << 7))
#define GX_PA_AUDIO_IN (1u << 8)
#define TG_PA_SW_A (1u << 10)
#define TG_PH_SWITCHES ((1u << 9) | (1u << 7) | (1u << 6))
#define TG_PC_MUX_SEL ((1u << 6) | (1u << 7) | (1u << 8))
#define TG_PC_LOW ((1u << 0) | (1u << 10))
#define TG_PB_ANALOG (1u << 1)
#define TG_PC_ANALOG (1u << 9)

#define GX_KNOBS 15
/* knob k (0..14, left to right, top to bottom) -> multiplexer position (tankg_probe, 2026-12-20) */
static const uint8_t tg_knob_pos[GX_KNOBS] = {0, 4, 2, 1, 6, 5, 3, 7, 8, 12, 10, 14, 9, 13, 11};
#define TG_MUX_SETTLE 3u                           /* scan ticks after a select change */

enum { GX_SW_A = 1, GX_SW_B = 2, GX_SW_C = 4, GX_SW_D = 8 };   /* gx_in.switches bits */
enum { GX_JACK_LEFT = 1, GX_JACK_RIGHT = 2 };      /* no jack detects known: gx_in.jacks stays 0 (mono input) */
#define GX_DEBOUNCE 200u                           /* scans: 20 ms at 10 kHz */

static struct {
    volatile uint16_t knob[GX_KNOBS];              /* 0..1023 */
    volatile uint8_t switches, jacks;              /* debounced, 1 = pressed */
    uint8_t count[4];
    uint8_t adc_k, adc_busy, settle;
    volatile uint32_t adc_rounds, adc_timeouts;
    uint16_t adc_wait;
} gx_in;

/* PC0: the output mute / amplifier enable (verified 2026-12-20: silent while low). Like the stock firmware, it goes
 * high a while after the audio starts (stock: 1 s; here 0.5 s, counted in gx_scan_tick). gx_mute_out() drops it. */
#define TG_UNMUTE_TICKS 5000u
static volatile uint32_t tg_unmute_ticks;
static void gx_mute_out(int mute)
{
    if (mute) { tg_unmute_ticks = 0; FM1_PR(FM1_PC, FM1_OUT) &= ~1u; }
    else FM1_PR(FM1_PC, FM1_OUT) |= 1u;
}

static void tg__out(uint32_t port, uint32_t mask, uint32_t high)
{
    FM1_PR(port, FM1_PU) &= ~mask;
    FM1_PR(port, FM1_PD) &= ~mask;
    if (high) FM1_PR(port, FM1_OUT) |= mask; else FM1_PR(port, FM1_OUT) &= ~mask;
    FM1_PR(port, FM1_DIE) |= mask;
    FM1_PR(port, FM1_DIR) &= ~mask;
}

static void gx_led(int red, int green) { (void)red; (void)green; }

#define TG_SPI1_CON (*(volatile uint32_t *)0x11D00u)
#define TG_SPI1_BAUD (*(volatile uint32_t *)0x11D04u)
#define TG_SPI1_ADR (*(volatile uint32_t *)0x11D0Cu)
#define TG_SPI1_CNT (*(volatile uint32_t *)0x11D10u)
#define TG_IOMAP_CON1 (*(volatile uint32_t *)0x51020u)
#define TG_LEDS 12u
#define TG_LED_RESET 36u
static uint8_t tg_led_buf[TG_LED_RESET + TG_LEDS * 24u] __attribute__((aligned(4)));   /* (DMA from RAM) */
static uint8_t tg_led_on;
static uint32_t tg_led_t;                       /* when the last frame started */

static void tg_leds_init(void)
{
    uint32_t i;
    for (i = 0; i < TG_LED_RESET; i++) tg_led_buf[i] = 0;
    TG_IOMAP_CON1 |= 0x10u;
    FM1_PR(FM1_PC, FM1_OUT) &= ~(1u << 10);
    FM1_PR(FM1_PC, FM1_DIR) &= ~(1u << 10);
    TG_SPI1_CON = 0x4021u;
    TG_SPI1_BAUD = 9u;
    tg_led_on = 1;
}

/* rgb: 12 x (red, green, blue); 0: started, -1: the last frame is still going out */
static int tg_leds(const uint8_t *rgb)
{
    uint32_t i, b;
    uint8_t *o = tg_led_buf + TG_LED_RESET;
    if (!tg_led_on) tg_leds_init();
    else if (!(TG_SPI1_CON & 0x8000u) && fm1_ticks() - tg_led_t < 720000u) return -1;   /* (out in 0.4 ms: 2 at most) */
    for (i = 0; i < TG_LEDS; i++) {
        const uint8_t c[3] = {rgb[3 * i + 1], rgb[3 * i], rgb[3 * i + 2]};
        for (b = 0; b < 24u; b++)
            *o++ = (c[b >> 3] >> (7u - (b & 7u)) & 1u) ? 0x7Eu : 0x60u;
    }
    TG_SPI1_CON |= 0x4000u;                    /* (clears the done flag) */
    TG_SPI1_ADR = (uint32_t)(uintptr_t)tg_led_buf;
    TG_SPI1_CNT = sizeof tg_led_buf;
    tg_led_t = fm1_ticks();
    return 0;
}

#define TG_PANEL_BITS 29u
#define TG_PANEL_BOOT 0u                           /* what gx_board_init leaves in it (29 highs: all dark) */
#define TG_PANEL_GREEN (1u << 27)                  /* the indicator over the display */
#define TG_PANEL_RED (1u << 28)
static void gx_panel(uint32_t word)
{
    uint32_t i;
    FM1_PR(FM1_PA, FM1_OUT) &= ~1u;                /* select */
    fm1_delay_us(1);
    for (i = TG_PANEL_BITS; i-- > 0u;) {
        FM1_PR(FM1_PA, FM1_OUT) &= ~4u;            /* clock low, then the data, then the clock up */
        if (word >> i & 1u) FM1_PR(FM1_PA, FM1_OUT) &= ~8u; else FM1_PR(FM1_PA, FM1_OUT) |= 8u;   /* (active low) */
        fm1_delay_us(1);
        FM1_PR(FM1_PA, FM1_OUT) |= 4u;
        fm1_delay_us(2);
    }
    FM1_PR(FM1_PA, FM1_OUT) |= 1u;
}

#define GX_KNOB_HOLD 4u
static uint32_t gx_knob_steady(uint32_t *held, uint32_t raw)
{
    if (raw > *held + GX_KNOB_HOLD || raw + GX_KNOB_HOLD < *held)
        *held = raw;
    else if (raw <= GX_KNOB_HOLD)
        *held = 0;
    else if (raw >= 1023u - GX_KNOB_HOLD)
        *held = 1023u;
    return *held;
}

static void tg__mux_select(uint32_t pos)
{
    FM1_PR(FM1_PC, FM1_OUT) = (FM1_PR(FM1_PC, FM1_OUT) & ~TG_PC_MUX_SEL) | ((pos & 7u) << 6);
}

static void gx_board_init(void)
{
    /* analog inputs: the two multiplexer outputs */
    FM1_PR(FM1_PB, FM1_DIE) &= ~TG_PB_ANALOG;
    FM1_PR(FM1_PB, FM1_PU) &= ~TG_PB_ANALOG;
    FM1_PR(FM1_PB, FM1_PD) &= ~TG_PB_ANALOG;
    FM1_PR(FM1_PB, FM1_DIR) |= TG_PB_ANALOG;
    FM1_PR(FM1_PC, FM1_DIE) &= ~TG_PC_ANALOG;
    FM1_PR(FM1_PC, FM1_PU) &= ~TG_PC_ANALOG;
    FM1_PR(FM1_PC, FM1_PD) &= ~TG_PC_ANALOG;
    FM1_PR(FM1_PC, FM1_DIR) |= TG_PC_ANALOG;
    /* outputs, low: the multiplexer select lines, PC0 (output mute until the audio runs) and PC10 as stock */
    FM1_PR(FM1_PC, FM1_PU) &= ~(TG_PC_MUX_SEL | TG_PC_LOW);
    FM1_PR(FM1_PC, FM1_PD) &= ~(TG_PC_MUX_SEL | TG_PC_LOW);
    FM1_PR(FM1_PC, FM1_OUT) &= ~(TG_PC_MUX_SEL | TG_PC_LOW);
    FM1_PR(FM1_PC, FM1_DIE) |= TG_PC_MUX_SEL | TG_PC_LOW;
    FM1_PR(FM1_PC, FM1_DIR) &= ~(TG_PC_MUX_SEL | TG_PC_LOW);
    /* footswitches: digital inputs with pull-ups */
    FM1_PR(FM1_PA, FM1_PD) &= ~TG_PA_SW_A;
    FM1_PR(FM1_PA, FM1_PU) |= TG_PA_SW_A;
    FM1_PR(FM1_PA, FM1_DIE) |= TG_PA_SW_A;
    FM1_PR(FM1_PA, FM1_DIR) |= TG_PA_SW_A;
    FM1_PR(FM1_PH, FM1_PD) &= ~TG_PH_SWITCHES;
    FM1_PR(FM1_PH, FM1_PU) |= TG_PH_SWITCHES;
    FM1_PR(FM1_PH, FM1_DIE) |= TG_PH_SWITCHES;
    FM1_PR(FM1_PH, FM1_DIR) |= TG_PH_SWITCHES;
    /* as the stock firmware before its audio (0x200f9a2, 0x2010cfa, 0x2010d28); their function is still unknown:
     * PA0..PA3 outputs high, PA0 low, 29 clocks on PA2, PA0 high, PA1 low; PC1 and PC5 high */
    tg__out(FM1_PA, 0xFu, 1);
    FM1_PR(FM1_PA, FM1_OUT) &= ~1u;
    {
        uint32_t i;
        for (i = 0; i < 29u; i++) {
            FM1_PR(FM1_PA, FM1_OUT) &= ~4u;
            fm1_delay_us(2);
            FM1_PR(FM1_PA, FM1_OUT) |= 4u;
            fm1_delay_us(2);
        }
    }
    FM1_PR(FM1_PA, FM1_OUT) |= 1u;
    FM1_PR(FM1_PA, FM1_OUT) &= ~2u;
    tg__out(FM1_PC, (1u << 1) | (1u << 5), 1);
    fm1_delay_ms(1);
    gx_in.switches = 0;
    gx_in.jacks = 0;
    tg__mux_select(tg_knob_pos[0]);
}

/* one active-low input, debounced into bit `bit` of *state */
static void gx__debounce(volatile uint8_t *state, uint32_t bit, uint32_t level, uint32_t slot)
{
    uint32_t active = !level, was = (*state & bit) != 0;
    if (active == was) {
        gx_in.count[slot] = 0;
        return;
    }
    if (++gx_in.count[slot] >= GX_DEBOUNCE) {
        gx_in.count[slot] = 0;
        *state ^= (uint8_t)bit;
    }
}

/* 10 kHz: the footswitches, and one step of the knob scan (select, settle, convert; all 15 every ~6 ms) */
static void gx_scan_tick(void)
{
    uint32_t a = FM1_PR(FM1_PA, FM1_IN), h = FM1_PR(FM1_PH, FM1_IN);
    if (tg_unmute_ticks && !--tg_unmute_ticks)
        gx_mute_out(0);
    gx__debounce(&gx_in.switches, GX_SW_A, (a >> 10) & 1u, 0);
    gx__debounce(&gx_in.switches, GX_SW_B, (h >> 9) & 1u, 1);
    gx__debounce(&gx_in.switches, GX_SW_C, (h >> 7) & 1u, 2);
    gx__debounce(&gx_in.switches, GX_SW_D, (h >> 6) & 1u, 3);
    if (gx_in.adc_busy) {
        uint32_t done = fm1_adc_done();
        if (!done && ++gx_in.adc_wait <= 50u)     /* 5 ms: then give up on this one */
            return;
        if (done)
            gx_in.knob[gx_in.adc_k] = (uint16_t)fm1_adc_take();
        else {
            fm1_adc_abort();
            gx_in.adc_timeouts++;
        }
        gx_in.adc_busy = 0;
        if (++gx_in.adc_k >= GX_KNOBS) {
            gx_in.adc_k = 0;
            gx_in.adc_rounds++;
        }
        tg__mux_select(tg_knob_pos[gx_in.adc_k]);
        gx_in.settle = TG_MUX_SETTLE;
        return;
    }
    if (gx_in.settle) {
        gx_in.settle--;
        return;
    }
    gx_in.adc_wait = 0;
    fm1_adc_start(tg_knob_pos[gx_in.adc_k] < 8u ? 3u : 8u, FM1_ADC_CON_SDK);
    gx_in.adc_busy = 1;
}

/* ---- audio: ALNK0, port A group, lane 0 out, lane 1 in ---- */
#define GX_ALNK 0x12E00u
#define GX_ALNK_CON0 (*(volatile uint16_t *)(GX_ALNK + 0x00u))
#define GX_ALNK_CON1 (*(volatile uint16_t *)(GX_ALNK + 0x04u))
#define GX_ALNK_CON2 (*(volatile uint8_t *)(GX_ALNK + 0x08u))
#define GX_ALNK_CON3 (*(volatile uint8_t *)(GX_ALNK + 0x0Cu))
#define GX_ALNK_ADR0 (*(volatile uint32_t *)(GX_ALNK + 0x10u))
#define GX_ALNK_ADR1 (*(volatile uint32_t *)(GX_ALNK + 0x14u))
#define GX_ALNK_LEN (*(volatile uint16_t *)(GX_ALNK + 0x20u))
#define GX_CLK_CON2 (*(volatile uint32_t *)0x10014u)
#define GX_IOMAP_CON5 (*(volatile uint32_t *)0x51030u)
#define GX_AUDIO_TX 1u          /* pending bits (CON2 >> 4): lane 0 */
#define GX_AUDIO_RX 2u          /* lane 1: a received half is ready, the matching transmit half is free */
#define GX_AUDIO_RATE 44118u    /* 11.2896 MHz / 256, as the stock firmware's clock trim measures it */

FM1_INLINE uint8_t gx_audio_pending(void) { return (uint8_t)((GX_ALNK_CON2 >> 4) & 15u); }
FM1_INLINE void gx_audio_ack(uint8_t p) { GX_ALNK_CON2 = (uint8_t)(p & 15u); }
/* CON0 bits 12..15: each lane's current DMA half (the FM-1's lane 3 is bit 15); lane 0 is ours */
FM1_INLINE uint32_t gx_audio_free_half(void) { return ((GX_ALNK_CON0 >> 12) & 1u) ^ 1u; }
FM1_INLINE void gx_audio_stop(void) { GX_ALNK_CON0 &= ~0x800u; }

/* The Galaxia's sequence (boards/galaxia), which the Tank-G's stock firmware 099 matches step for step (its
 * 0x02010F40..0x0201104A): IOMAP_CON5 port A group, PA4/PA5/PA6/PA7 outputs, PA8 input with pull-up, CLK_CON2
 * 11.2896 MHz, CON3 3 | 4 << 5, CON0 bits 8 and 7, lane 0 transmit and lane 1 receive at 24 bits, 44,118 Hz.
 * The stock firmware uses 128-word halves; any length works. It has no converter reset (the Galaxia's PA9). */
static void gx_audio_init(int32_t *tx, int32_t *rx, uint32_t half_words, void (*isr)(void), uint32_t prio)
{
    GX_ALNK_CON0 = 0;
    GX_ALNK_CON1 = 0;
    GX_ALNK_CON2 = 0;
    GX_ALNK_CON3 = 0;
    GX_IOMAP_CON5 = (GX_IOMAP_CON5 & ~0xC0u) | 0x40u;   /* the port A group */
    FM1_PR(FM1_PA, FM1_OUT) |= GX_PA_AUDIO_OUT;
    FM1_PR(FM1_PA, FM1_DIE) |= GX_PA_AUDIO_OUT | GX_PA_AUDIO_IN;
    FM1_PR(FM1_PA, FM1_DIR) = (FM1_PR(FM1_PA, FM1_DIR) & ~GX_PA_AUDIO_OUT) | GX_PA_AUDIO_IN;
    FM1_PR(FM1_PA, FM1_PD) &= ~GX_PA_AUDIO_IN;
    FM1_PR(FM1_PA, FM1_PU) |= GX_PA_AUDIO_IN;
    GX_CLK_CON2 &= ~0xF00u;                        /* audio clock 11.2896 MHz (256 fs) */
    GX_ALNK_CON3 = (uint8_t)(3u | (4u << 5));
    GX_ALNK_CON0 = (uint16_t)((1u << 8) | (1u << 7));
    GX_ALNK_LEN = (uint16_t)half_words;
    GX_ALNK_ADR0 = (uint32_t)(uintptr_t)tx;
    GX_ALNK_ADR1 = (uint32_t)(uintptr_t)rx;
    GX_ALNK_CON1 = (uint16_t)(0x5u | (0xDu << 4)); /* lane 0: on, 24-bit; lane 1: on, 24-bit, receive */
    GX_ALNK_CON2 = 0x0Fu;
    fm1_irq_attach(FM1_IRQ_ALNK0, isr, prio);
    GX_ALNK_CON0 |= 0x800u;
    tg_unmute_ticks = TG_UNMUTE_TICKS;
}
