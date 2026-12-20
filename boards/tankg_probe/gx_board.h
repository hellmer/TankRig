/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors
 * After boards/galaxia/gx_board.h (MPL-2.0, David Hilowitz). */
/* A "probe" board for the M-VAVE Tank-G v2, whose pin map is not known yet. It has the same interface
 * as boards/galaxia/gx_board.h, so runtime/gx_runtime.c builds on it unchanged, but it drives nothing:
 *
 *   - it never changes a pin's direction or output level: a pin the boot loader left as an output stays
 *     one, so nothing on the board is driven against something else;
 *   - pins the boot loader left as inputs on ports A, B and C get their digital input and a weak pull-up,
 *     so a footswitch to ground reads 1 at rest and 0 pressed;
 *   - the pins that can be SARADC inputs (TG_ADC_PINS) are left analog instead, without pulls, and every
 *     SARADC channel 0..15 is converted in turn (gx_in.knob[ch]);
 *   - port D (the SPI flash) is never touched; port H is only read;
 *   - the audio link is never started: no clocks, no converter reset.
 *
 * What it reports (examples/tankg_probe prints it on the USB serial console):
 *   tg_probe.stable[port]   the debounced input level of each probed pin, and tg_probe events when one changes
 *   gx_in.knob[ch]          SARADC channel ch, 0..1023 (a channel with no pin reads noise or a rail)
 *   tg_probe.boot[port][r]  the port registers as the boot loader left them (OUT, IN, DIR, DIE, PU, PD)
 *
 * SARADC channel to pin, as far as felucca-bsp's FM-1 and Galaxia boards have checked them:
 *   ch0 PA7, ch1 PA8, ch3 PB1, ch4 PB6, ch5 PB7, ch6 PC0, ch7 PC1, ch8/ch9 PC9/PC10. */
#pragma once
#include <stdint.h>
#include "fm1_cc.h"
#include "fm1_time.h"
#include "fm1_irq.h"
#include "fm1_gpio.h"
#include "fm1_adc.h"

#define TG_PORTS 3u                                  /* PA, PB, PC: the probed ports */
#define TG_PORT_H 3u                                 /* index of port H in tg_probe.boot (read only) */
static const uint32_t tg_port_id[TG_PORTS + 1u] = {FM1_PA, FM1_PB, FM1_PC, FM1_PH};
static const char tg_port_name[TG_PORTS + 1u] = {'A', 'B', 'C', 'H'};
static const uint32_t tg_reg[6] = {FM1_OUT, FM1_IN, FM1_DIR, FM1_DIE, FM1_PU, FM1_PD};

/* pins that may be SARADC inputs: left analog in the default mode */
static const uint32_t tg_adc_pins[TG_PORTS] = {
    (1u << 7) | (1u << 8),                           /* PA7, PA8 */
    (1u << 1) | (1u << 6) | (1u << 7),               /* PB1, PB6, PB7 */
    (1u << 0) | (1u << 1) | (1u << 9) | (1u << 10),  /* PC0, PC1, PC9, PC10 */
};

#define GX_KNOBS 16                                  /* every SARADC channel */
#define GX_KNOB_ADC(i) (i)
enum { GX_SW_LEFT = 1, GX_SW_RIGHT = 2 };
enum { GX_JACK_LEFT = 1, GX_JACK_RIGHT = 2 };

#define TG_DEBOUNCE 200u                             /* scans: 20 ms at 10 kHz */
#define TG_EVENTS 32u

static struct {
    volatile uint16_t knob[GX_KNOBS];
    volatile uint8_t switches, jacks;                /* unused on the probe (no known switches yet) */
    uint8_t adc_ch, adc_busy;
    volatile uint32_t adc_rounds, adc_timeouts;
    uint16_t adc_wait;
} gx_in;

static struct {
    uint32_t boot[TG_PORTS + 1u][6];                 /* registers as found at start */
    uint32_t mask[TG_PORTS];                         /* the pins whose digital level is watched */
    uint32_t stable[TG_PORTS], cand[TG_PORTS];
    uint16_t count[TG_PORTS];
    int digital_adc;                                 /* 1: the TG_ADC_PINS are digital with pull-ups too */
    volatile int busy;                               /* the tick leaves the pins alone while they change */
    /* events: written in the 10 kHz tick, read by the main loop */
    struct { uint8_t port; uint32_t was, now; } ev[TG_EVENTS];
    volatile uint32_t ev_w, ev_r, ev_lost;
} tg_probe;

static void gx_led(int red, int green) { (void)red; (void)green; }   /* the LEDs are not mapped yet */

/* (Re)select the watched pins: the inputs the boot loader left, minus the ADC pins unless digital_adc. */
static void tg_probe_configure(int digital_adc)
{
    uint32_t p;
    tg_probe.busy = 1;
    __asm__ volatile("" ::: "memory");
    tg_probe.digital_adc = digital_adc;
    for (p = 0; p < TG_PORTS; p++) {
        uint32_t port = tg_port_id[p];
        uint32_t inputs = tg_probe.boot[p][2];      /* DIR: 1 = input */
        uint32_t adc = inputs & tg_adc_pins[p];
        uint32_t dig = digital_adc ? inputs : inputs & ~adc;
        if (!digital_adc && adc) {                   /* analog: no digital input, no pulls */
            FM1_PR(port, FM1_DIE) &= ~adc;
            FM1_PR(port, FM1_PU) &= ~adc;
            FM1_PR(port, FM1_PD) &= ~adc;
        }
        FM1_PR(port, FM1_PD) &= ~dig;                /* a weak pull-up, never a pull-down */
        FM1_PR(port, FM1_PU) |= dig;
        FM1_PR(port, FM1_DIE) |= dig;
        tg_probe.mask[p] = dig;
    }
    fm1_delay_ms(1);
    for (p = 0; p < TG_PORTS; p++) {
        uint32_t v = FM1_PR(tg_port_id[p], FM1_IN) & tg_probe.mask[p];
        tg_probe.stable[p] = tg_probe.cand[p] = v;
        tg_probe.count[p] = 0;
    }
    __asm__ volatile("" ::: "memory");
    tg_probe.busy = 0;
}

static void gx_board_init(void)
{
    uint32_t p, r;
    for (p = 0; p <= TG_PORTS; p++)
        for (r = 0; r < 6u; r++)
            tg_probe.boot[p][r] = FM1_PR(tg_port_id[p], tg_reg[r]);
    tg_probe_configure(0);
}

/* 10 kHz: the watched pins (an event once a new level has held for 20 ms) and one step of the SARADC scan */
static void gx_scan_tick(void)
{
    uint32_t p;
    for (p = 0; p < TG_PORTS && !tg_probe.busy; p++) {
        uint32_t v = FM1_PR(tg_port_id[p], FM1_IN) & tg_probe.mask[p];
        if (v != tg_probe.cand[p]) {
            tg_probe.cand[p] = v;
            tg_probe.count[p] = 0;
        } else if (v != tg_probe.stable[p] && ++tg_probe.count[p] >= TG_DEBOUNCE) {
            uint32_t w = tg_probe.ev_w;
            if (w - tg_probe.ev_r < TG_EVENTS) {
                tg_probe.ev[w % TG_EVENTS].port = (uint8_t)p;
                tg_probe.ev[w % TG_EVENTS].was = tg_probe.stable[p];
                tg_probe.ev[w % TG_EVENTS].now = v;
                tg_probe.ev_w = w + 1u;
            } else {
                tg_probe.ev_lost++;
            }
            tg_probe.stable[p] = v;
            tg_probe.count[p] = 0;
        }
    }
    if (gx_in.adc_busy) {
        if (fm1_adc_done()) {
            gx_in.knob[gx_in.adc_ch] = (uint16_t)fm1_adc_take();
            gx_in.adc_busy = 0;
            if (++gx_in.adc_ch >= GX_KNOBS) {
                gx_in.adc_ch = 0;
                gx_in.adc_rounds++;
            }
        } else if (++gx_in.adc_wait > 50u) {         /* 5 ms: give up on this channel */
            fm1_adc_abort();
            gx_in.adc_busy = 0;
            gx_in.adc_timeouts++;
            if (++gx_in.adc_ch >= GX_KNOBS)
                gx_in.adc_ch = 0;
        }
        return;
    }
    gx_in.adc_wait = 0;
    fm1_adc_start(GX_KNOB_ADC(gx_in.adc_ch), FM1_ADC_CON_SDK);
    gx_in.adc_busy = 1;
}

/* ---- audio: not started on the probe. These keep the runtime's audio interrupt code compiling. ---- */
#define GX_AUDIO_TX 1u
#define GX_AUDIO_RX 2u
#define GX_AUDIO_RATE 44118u
FM1_INLINE uint8_t gx_audio_pending(void) { return 0; }
FM1_INLINE void gx_audio_ack(uint8_t p) { (void)p; }
FM1_INLINE uint32_t gx_audio_free_half(void) { return 0; }
FM1_INLINE void gx_audio_stop(void) { }
static void gx_audio_init(int32_t *tx, int32_t *rx, uint32_t half_words, void (*isr)(void), uint32_t prio)
{
    (void)tx; (void)rx; (void)half_words; (void)isr; (void)prio;
}
