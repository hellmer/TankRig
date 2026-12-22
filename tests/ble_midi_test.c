/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The pedal's side of tests/ble_editor_test.mjs: BLE-MIDI packets through the firmware's own codec (bt/ble/ble_midi.c).
 *   dec        packets in (a line of hex each), the messages out ("st d1 d2" in hex)
 *   enc MAX    messages in, packets of at most MAX bytes out */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define BLE_API static __attribute__((unused))
#include "../bt/ble/ble_midi.c"
static void sink(void *c, uint32_t p, uint16_t ts)
{
    (void)c, (void)ts;
    printf("%02x %02x %02x\n", p >> 8 & 0xFFu, p >> 16 & 0xFFu, p >> 24);
}
static void put(const uint8_t *b, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) printf("%02x", b[i]);
    printf("\n");
}
int main(int c, char **v)
{
    static char line[4096];
    static uint8_t b[2048];
    if (c == 2 && !strcmp(v[1], "dec")) {
        static struct ble_midi_dec d;
        ble_midi_dec_reset(&d);
        while (fgets(line, sizeof line, stdin)) {
            unsigned x;
            uint16_t n = 0;
            while (sscanf(line + 2 * n, "%2x", &x) == 1) b[n++] = (uint8_t)x;
            if (!ble_midi_dec(&d, b, n, sink, 0)) return 1;
        }
        return 0;
    }
    if (c == 3 && !strcmp(v[1], "enc")) {
        static struct ble_midi_enc e;
        uint16_t max = (uint16_t)atoi(v[2]);
        uint32_t t = 8000;
        unsigned s, x, y, k = 0;
        ble_midi_enc_begin(&e, b, max);
        while (fgets(line, sizeof line, stdin) && sscanf(line, "%x %x %x", &s, &x, &y) == 3) {
            uint32_t p = s >> 4 | s << 8 | x << 16 | y << 24;
            if (k++ % 40u == 39u) t += 7u;
            if (!ble_midi_enc_add(&e, p, t)) {
                put(b, ble_midi_enc_len(&e));
                ble_midi_enc_begin(&e, b, max);
                if (ble_midi_enc_add(&e, p, t) != 1) return 1;
            }
        }
        put(b, ble_midi_enc_len(&e));
        return 0;
    }
    return 2;
}
