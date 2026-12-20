/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors
 * After examples/passthrough (MPL-2.0, David Hilowitz). */
/* The first Tank-G v2 firmware with sound: the input goes straight to the output.
 *   knob 1 (top left)  output level (fully clockwise: unity)
 *   footswitch A       mute on / off
 * Console (/dev/ttyACM0): the status line, every 0.5 s ('q' + Enter turns it off and on), ends with the input and
 * output peaks since the last line (0..8388607, full scale) and the footswitches (bits: 1 A, 2 B, 4 C, 8 D).
 * Start with the amplifier or headphones turned down. */
#define GX_USB_PRODUCT "Tank-G Passthrough"
#define GX_MIDI_UPDATE 0                    /* installs go through tools/gx_flash.py only */
#define GX_SETTINGS 0                       /* nothing written to flash */
#define GX_UPDATE_ID "SDK-TankG_901"
#include "gx_runtime.c"

static volatile uint32_t level;             /* Q10: 1024 = unity */
static volatile uint32_t muted;
static volatile int32_t peak_in, peak_out;

static void app_init(void) { }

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
    (void)now_ms;
    if ((sw & ~prev) & GX_SW_A)
        muted ^= 1u;
    prev = sw;
    k = gx_knob_steady(&held, gx_in.knob[0]);
    level = k >= 1015u ? 1024u : k;
}

static int app_command(const char *line, uint32_t n)
{
    if (line[0] == 'h' && n == 1u) {
        gx_puts("passthrough: q (Enter) status line off / on\r\n");
        return 0;
    }
    if (n == 1u && line[0] == 'q') { gx_quiet ^= 1; return 1; }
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
