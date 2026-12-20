/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Tank-G v2 pin probe (board: boards/tankg_probe). No audio, nothing driven: it only reads.
 *
 * Open the USB serial console (/dev/ttyACM0, any speed) and:
 *   - press each footswitch, plug and unplug each jack: a line like
 *       PIN PC05 1->0
 *     names the pin that changed (1 = high, 0 = low; with the pull-up a switch to ground reads 0 pressed);
 *   - turn each knob from one end to the other: lines like
 *       KNOB 06 512
 *     name the multiplexer position that moved (0..7 on SARADC channel 3, 8..15 on channel 8), and
 *       ADC 06 512
 *     a raw SARADC channel (each printed when it moves by more than TG_ADC_STEP).
 * Commands (each followed by Enter):
 *   g     the port registers as the boot loader left them, and the pins now watched
 *   k     every SARADC channel's and multiplexer position's current reading
 *   dig   the ADC-capable pins become digital inputs with pull-ups too (a footswitch on one of them shows)
 *   ana   back to the default: those pins analog
 *   q     the runtime's status line every 0.5 s on / off (off at start)
 * The runtime's own: h help, p status, u bootloader, r reboot. */
#define GX_USB_PRODUCT "Tank-G Probe"
#define GX_MIDI_UPDATE 0                    /* installs go through tools/gx_flash.py only */
#define GX_SETTINGS 0                       /* writes nothing to flash: 0xF0000.. holds the stock firmware's data */
#define GX_UPDATE_ID "SDK-TankG_900"
#include "gx_runtime.c"

#define TG_ADC_STEP 24u

static void put2(uint32_t v) { gx_putc((char)('0' + v / 10u % 10u)); gx_putc((char)('0' + v % 10u)); }

static uint16_t adc_shown[GX_KNOBS], mux_shown[TG_MUX_N];
static uint32_t adc_ready, mux_ready;

/* one reading that moved by more than TG_ADC_STEP since it was last shown: "<label> nn value" */
static void show_moved(const char *label, uint32_t i, uint32_t v, uint16_t *shown, uint32_t *ready)
{
    if (!(*ready >> i & 1u)) {
        shown[i] = (uint16_t)v;
        *ready |= 1u << i;
        return;
    }
    if (v > shown[i] + TG_ADC_STEP || v + TG_ADC_STEP < shown[i]) {
        shown[i] = (uint16_t)v;
        gx_puts(label);
        put2(i);
        gx_putd(" ", v);
        gx_puts("\r\n");
    }
}


static void app_init(void) { gx_quiet = 1; }   /* events only; 'q' brings the status line back */

static void app_audio(const int32_t *in, int32_t *out, uint32_t frames)
{
    uint32_t i;
    (void)in;
    for (i = 0; i < 2u * frames; i++)
        out[i] = 0;
}

static void show_pins(uint32_t p, uint32_t was, uint32_t now)
{
    uint32_t b, changed = was ^ now;
    for (b = 0; b < 32u; b++) {
        if (!(changed >> b & 1u))
            continue;
        gx_puts("PIN P");
        gx_putc(tg_port_name[p]);
        put2(b);
        gx_putc(' ');
        gx_putc((char)('0' + (was >> b & 1u)));
        gx_puts("->");
        gx_putc((char)('0' + (now >> b & 1u)));
        gx_puts("\r\n");
    }
}

static void app_poll(uint32_t now_ms)
{
    uint32_t ch;
    (void)now_ms;
    while (tg_probe.ev_r != tg_probe.ev_w) {
        uint32_t r = tg_probe.ev_r;
        show_pins(tg_probe.ev[r % TG_EVENTS].port, tg_probe.ev[r % TG_EVENTS].was, tg_probe.ev[r % TG_EVENTS].now);
        tg_probe.ev_r = r + 1u;
    }
    if (gx_in.adc_rounds < 2u)                   /* let every channel be read once first */
        return;
    for (ch = 0; ch < GX_KNOBS; ch++)
        show_moved("ADC ", ch, gx_in.knob[ch], adc_shown, &adc_ready);
    for (ch = 0; ch < TG_MUX_N; ch++)
        show_moved("KNOB ", ch, tg_probe.mux[ch], mux_shown, &mux_ready);
}

static void show_regs(void)
{
    static const char *names[6] = {"OUT=", "IN=", "DIR=", "DIE=", "PU=", "PD="};
    uint32_t p, r;
    for (p = 0; p < TG_PORTS; p++) {
        gx_puts("boot P");
        gx_putc(tg_port_name[p]);
        gx_putc(' ');
        for (r = 0; r < 6u; r++)
            gx_puthex(names[r], tg_probe.boot[p][r]);
        gx_puthex("watched=", tg_probe.mask[p]);
        gx_puts("\r\n");
    }
    gx_putd("digital_adc=", (uint32_t)tg_probe.digital_adc);
    gx_putd("events_lost=", tg_probe.ev_lost);
    gx_puts("\r\n");
}

static int app_command(const char *line, uint32_t n)
{
    uint32_t ch;
    if (line[0] == 'h' && n == 1u) {
        gx_puts("probe: g registers, k ADC channels, dig / ana ADC pins digital or analog, q quiet (Enter after each)\r\n");
        return 0;
    }
    if (n == 1u && line[0] == 'g') { show_regs(); return 1; }
    if (n == 1u && line[0] == 'k') {
        for (ch = 0; ch < GX_KNOBS; ch++) {
            gx_puts("ADC ");
            put2(ch);
            gx_putd(" ", gx_in.knob[ch]);
            gx_puts(ch % 4u == 3u ? "\r\n" : "  ");
        }
        for (ch = 0; ch < TG_MUX_N; ch++) {
            gx_puts("KNOB ");
            put2(ch);
            gx_putd(" ", tg_probe.mux[ch]);
            gx_puts(ch % 4u == 3u ? "\r\n" : "  ");
        }
        return 1;
    }
    if (n == 1u && line[0] == 'q') { gx_quiet ^= 1; return 1; }
    if (n == 3u && line[0] == 'd' && line[1] == 'i' && line[2] == 'g') { tg_probe_configure(1); return 1; }
    if (n == 3u && line[0] == 'a' && line[1] == 'n' && line[2] == 'a') { tg_probe_configure(0); return 1; }
    return 0;
}

static void app_status(void) { }
