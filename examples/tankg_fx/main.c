/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Tank-G effects: overdrive -> delay -> reverb (fx_chain.c, fx_reverb.c from examples/reverb).
 * Knobs, numbered left to right, top to bottom, as in docs/TANKG.md:
 *   1 master volume (fully clockwise: unity)
 *   2 drive   3 tone   4 level                  overdrive
 *   5 time (40 ms .. 1.2 s)   6 repeats   7 mix  delay
 *   8 decay   9 tone   10 mix                   reverb
 * Footswitches: A overdrive on / off, B delay on / off (the repeats fade out), C reverb on / off, D mute.
 * Console (/dev/ttyACM0): the status line every 0.5 s ('q' + Enter: off / on) shows which effects are on and the
 * input and output peaks (0..8388607, full scale) since the last line.
 * Start with the amplifier or headphones turned down. */
#define GX_USB_PRODUCT "Tank-G FX"
#define GX_MIDI_UPDATE 0                    /* installs go through tools/gx_flash.py only */
#define GX_SETTINGS 0                       /* nothing written to flash */
#define GX_UPDATE_ID "SDK-TankG_902"
#include "gx_runtime.c"
#include "fx_chain.h"
#include "fx_reverb.h"

enum { K_VOL, K_DRIVE, K_TONE, K_OD_LEVEL, K_TIME, K_FB, K_DLY_MIX, K_RV_DECAY, K_RV_TONE, K_RV_MIX, K_N };
static uint32_t held[K_N];
static volatile int32_t peak_in, peak_out;

static void app_init(void)
{
    fx_init();
    rv_ctl.size = 6;
    rv_ctl.predelay = 0;
    rv_ctl.level = 512;                     /* unity */
}

static int32_t mag(int32_t v) { return v < 0 ? -v : v; }

static void app_audio(const int32_t *in, int32_t *out, uint32_t frames)
{
    uint32_t i;
    int32_t pi = peak_in, po = peak_out;
    fx_process(in, out, frames);
    for (i = 0; i < frames; i++) {
        if (mag(in[2 * i]) > pi) pi = mag(in[2 * i]);
        if (mag(out[2 * i]) > po) po = mag(out[2 * i]);
    }
    peak_in = pi;
    peak_out = po;
}

static uint16_t knob(uint32_t k) { return (uint16_t)gx_knob_steady(&held[k], gx_in.knob[k]); }

static void app_poll(uint32_t now_ms)
{
    static uint32_t prev;
    uint32_t sw = gx_in.switches, down = sw & ~prev;
    (void)now_ms;
    prev = sw;
    if (down & GX_SW_A) fx_ctl.od_on ^= 1u;
    if (down & GX_SW_B) fx_ctl.dly_on ^= 1u;
    if (down & GX_SW_C) fx_ctl.rv_on ^= 1u;
    if (down & GX_SW_D) fx_ctl.mute ^= 1u;
    fx_ctl.volume = knob(K_VOL);
    fx_ctl.drive = knob(K_DRIVE);
    fx_ctl.tone = knob(K_TONE);
    fx_ctl.od_level = knob(K_OD_LEVEL);
    fx_ctl.time = knob(K_TIME);
    fx_ctl.feedback = knob(K_FB);
    fx_ctl.dly_mix = knob(K_DLY_MIX);
    rv_ctl.decay = knob(K_RV_DECAY);
    rv_ctl.tone = knob(K_RV_TONE);
    rv_ctl.mix = knob(K_RV_MIX);
}

static int app_command(const char *line, uint32_t n)
{
    if (line[0] == 'h' && n == 1u) {
        gx_puts("tankg_fx: q status line off / on\r\n");
        return 0;
    }
    if (n == 1u && line[0] == 'q') { gx_quiet ^= 1; return 1; }
    return 0;
}

static void app_status(void)
{
    gx_putd("od=", fx_ctl.od_on);
    gx_putd("dly=", fx_ctl.dly_on);
    gx_putd("rv=", fx_ctl.rv_on);
    gx_putd("mute=", fx_ctl.mute);
    gx_putd("vol=", fx_ctl.volume);
    gx_putd("peak_in=", (uint32_t)peak_in);
    gx_putd("peak_out=", (uint32_t)peak_out);
    peak_in = 0;
    peak_out = 0;
}
