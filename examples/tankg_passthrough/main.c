/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors
 * After examples/passthrough (MPL-2.0, David Hilowitz). */
/* The first Tank-G v2 firmware with sound: the input goes straight to the output.
 *   knob 1 (top left)  output level (fully clockwise: unity)
 *   footswitch A       mute on / off
 * Console (/dev/ttyACM0): the status line, every 0.5 s ('q' + Enter turns it off and on), ends with the input and
 * output peaks since the last line (0..8388607, full scale) and the footswitches (bits: 1 A, 2 B, 4 C, 8 D).
 * Output enables copied from the stock firmware (2026-12-20): PA0..PA3 outputs (with the same 29 clocks on PA2 that it
 * sends at start), PC1 and PC5 high, and PC0 high 0.5 s after the audio starts (its main loop sets PC0 once running;
 * likely the amplifier mute). Console pin commands, to try others without reflashing:
 *   o c0 1   drive PC0 high (o <a|b|c|h><0..15> <0|1>: makes the pin an output)
 *   i c0     make PC0 an input again (no pulls)
 *   s        print OUT / DIR of ports A, B, C, H
 * Start with the amplifier or headphones turned down. */
#define GX_USB_PRODUCT "Tank-G Passthrough"
#define GX_MIDI_UPDATE 0                    /* installs go through tools/gx_flash.py only */
#define GX_SETTINGS 0                       /* nothing written to flash */
#define GX_UPDATE_ID "SDK-TankG_901"
#include "gx_runtime.c"

static volatile uint32_t level;             /* Q10: 1024 = unity */
static volatile uint32_t muted;
static volatile int32_t peak_in, peak_out;

static uint32_t pc0_done;

static void tg_out(uint32_t port, uint32_t bit, uint32_t v)
{
    uint32_t m = 1u << bit;
    FM1_PR(port, FM1_PU) &= ~m;
    FM1_PR(port, FM1_PD) &= ~m;
    if (v) FM1_PR(port, FM1_OUT) |= m; else FM1_PR(port, FM1_OUT) &= ~m;
    FM1_PR(port, FM1_DIE) |= m;
    FM1_PR(port, FM1_DIR) &= ~m;
}

static void app_init(void)
{
    uint32_t b, i;
    for (b = 0; b < 4u; b++)                /* stock 0x200f9a2: PA0..PA3 outputs, high */
        tg_out(FM1_PA, b, 1);
    FM1_PR(FM1_PA, FM1_OUT) &= ~1u;         /* then PA0 low, 29 clocks on PA2, PA0 high, PA1 low */
    for (i = 0; i < 29u; i++) {
        FM1_PR(FM1_PA, FM1_OUT) &= ~4u;
        fm1_delay_us(2);
        FM1_PR(FM1_PA, FM1_OUT) |= 4u;
        fm1_delay_us(2);
    }
    FM1_PR(FM1_PA, FM1_OUT) |= 1u;
    FM1_PR(FM1_PA, FM1_OUT) &= ~2u;
    tg_out(FM1_PC, 1, 1);                   /* stock 0x2010cfa / 0x2010d28 */
    tg_out(FM1_PC, 5, 1);
}

static int32_t mag(int32_t v) { return v < 0 ? -v : v; }

static void app_audio(const int32_t *in, int32_t *out, uint32_t frames)
{
    uint32_t i, g = muted ? 0u : level;
    int32_t pi = peak_in, po = peak_out;
    for (i = 0; i < frames; i++) {
        int32_t x = in[2 * i];              /* the left (or only) input feeds both outputs */
        int32_t y = (int32_t)(((int64_t)x * g) >> 10);
        out[2 * i] = y;
        out[2 * i + 1] = y;
        if (mag(x) > pi) pi = mag(x);
        if (mag(y) > po) po = mag(y);
    }
    peak_in = pi;
    peak_out = po;
}

static void app_poll(uint32_t now_ms)
{
    static uint32_t prev, held;
    uint32_t sw = gx_in.switches, k;
    if (!pc0_done && now_ms >= 500u) {     /* stock main loop: PC0 high once running */
        tg_out(FM1_PC, 0, 1);
        pc0_done = 1;
    }
    if ((sw & ~prev) & GX_SW_A)
        muted ^= 1u;
    prev = sw;
    k = gx_knob_steady(&held, gx_in.knob[0]);
    level = k >= 1015u ? 1024u : k;
}

static int tg_pin(const char *s, uint32_t *port, uint32_t *bit)
{
    uint32_t b = 0;
    switch (s[0]) {
    case 'a': *port = FM1_PA; break;
    case 'b': *port = FM1_PB; break;
    case 'c': *port = FM1_PC; break;
    case 'h': *port = FM1_PH; break;
    default: return 0;
    }
    if (s[1] < '0' || s[1] > '9') return 0;
    b = (uint32_t)(s[1] - '0');
    if (s[2] >= '0' && s[2] <= '9') b = b * 10u + (uint32_t)(s[2] - '0');
    if (b > 15u) return 0;
    *bit = b;
    return 1;
}

static int app_command(const char *line, uint32_t n)
{
    uint32_t port, bit;
    if (line[0] == 'h' && n == 1u) {
        gx_puts("passthrough: q status line off / on; o c0 1 pin out; i c0 pin in; s ports\r\n");
        return 0;
    }
    if (n == 1u && line[0] == 'q') { gx_quiet ^= 1; return 1; }
    if (n >= 6u && line[0] == 'o' && line[1] == ' ' && tg_pin(line + 2, &port, &bit)) {
        char v = line[n - 1u];
        if (v != '0' && v != '1') return 0;
        if (port == FM1_PC && bit >= 6u && bit <= 8u) return 0;    /* the multiplexer select lines */
        tg_out(port, bit, (uint32_t)(v - '0'));
        if (port == FM1_PC && bit == 0u) pc0_done = 1;
        return 1;
    }
    if (n >= 4u && line[0] == 'i' && line[1] == ' ' && tg_pin(line + 2, &port, &bit)) {
        uint32_t m = 1u << bit;
        FM1_PR(port, FM1_PU) &= ~m;
        FM1_PR(port, FM1_PD) &= ~m;
        FM1_PR(port, FM1_DIR) |= m;
        if (port == FM1_PC && bit == 0u) pc0_done = 1;
        return 1;
    }
    if (n == 1u && line[0] == 's') {
        static const uint8_t ports[4] = {FM1_PA, FM1_PB, FM1_PC, FM1_PH};
        static const char *const names[4] = {"A", "B", "C", "H"};
        uint32_t k;
        for (k = 0; k < 4u; k++) {
            gx_puts(names[k]);
            gx_puthex(" out=", FM1_PR(ports[k], FM1_OUT));
            gx_puthex("dir=", FM1_PR(ports[k], FM1_DIR));
            gx_puthex("in=", FM1_PR(ports[k], FM1_IN));
            gx_puts("\r\n");
        }
        return 1;
    }
    return 0;
}

static void app_status(void)
{
    gx_putd("muted=", muted);
    gx_putd("level_q10=", level);
    gx_putd("peak_in=", (uint32_t)peak_in);
    gx_putd("peak_out=", (uint32_t)peak_out);
    gx_putd("fs=", gx_in.switches);
    peak_in = 0;
    peak_out = 0;
}
