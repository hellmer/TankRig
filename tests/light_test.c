/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The lights (fx_light.c), on a computer: by default the ones there were before they could be set; no setting makes them
 * too bright; what is saved comes back, and nonsense does not. With an argument, instead, the lights along two seconds
 * in every animation, one line each, for tests/light_editor_test.mjs to compare with the editor's drawing.
 *   gcc -O2 -Wall -Iexamples/tankg_fx tests/light_test.c examples/tankg_fx/fx_light.c -o /tmp/lt && /tmp/lt */
#include <stdio.h>
#include <string.h>
#include "fx_light.h"

static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static const uint8_t col[4][3] = {{0xE0, 0x80, 0x3A}, {0x3A, 0x9B, 0xE0}, {0x9A, 0x6B, 0xE0}, {0xFF, 0, 0}};

static void line(uint32_t ms)
{
    uint8_t rgb[36];
    uint32_t i;
    lt_rings(col, 0xDu, rgb);
    printf("%u %u %u", (unsigned)lt_cfg[LT_K_ANIM], (unsigned)lt_cfg[LT_R_ANIM], (unsigned)ms);
    printf(" %u", (unsigned)lt_knobs(1));
    for (i = 0; i < 36u; i++) printf(" %u", rgb[i]);
    printf("\n");
}

int main(int argc, char **argv)
{
    uint32_t a, t = 0, i, s, n;
    uint8_t rgb[36], b[LT_BYTES], none[LT_BYTES];
    (void)argv;
    lt_defaults();
    if (argc > 1) {
        lt_set(LT_K_LOW, 0xB7); lt_set(LT_K_HIGH, 0x5D); lt_set(LT_K_SPEED, 63); lt_set(LT_R_SPEED, 22);
        lt_set(LT_R_COLOR + 2, LT_OWN | 0x3C9);
        for (a = 0; a < LK_N; a++) {
            lt_set(LT_K_ANIM, a); lt_set(LT_R_ANIM, a % LR_N);
            for (i = 0; i < 100u; i++) { t += 20u; lt_tick(t, 0, 437); line(20); }
        }
        return 0;
    }
    lt_tick(20, 8388607, 500);
    lt_rings(col, 0xDu, rgb);
    for (s = i = 0; s < 4u; s++)
        for (n = 0; n < 9u; n++) i += rgb[s * 9u + n] != col[s][n % 3u] >> (s == 1u ? 6 : 3);
    check(!i && !lt_knobs(1), "by default, the lights of always");

    for (a = n = 0; a < LR_N; a++) {            /* everything at the top, in white */
        static const uint8_t white[4][3] = {{255, 255, 255}, {255, 255, 255}, {255, 255, 255}, {255, 255, 255}};
        lt_set(LT_R_ANIM, a); lt_set(LT_R_ON, 100);
        for (i = 0; i < 300u; i++) {
            lt_tick(t += 20u, 8388607, 500);
            lt_rings(white, 15, rgb);
            for (s = 0; s < 36u; s++) if (rgb[s] > n) n = rgb[s];
        }
    }
    check(n >= 60u && n <= LT_FULL, "at the top, a quarter of what the LEDs can give");

    lt_set(LT_K_ANIM, LK_LEVEL);
    for (i = 0; i < 60u; i++) lt_tick(t += 20u, 0, 500);
    check(lt_knobs(1) == 0, "level: dark in silence");
    lt_tick(t += 20u, 8388607, 500);
    check(lt_knobs(1) == 0x7FFF, "level: all of them at full scale");
    for (i = 0; i < 60u; i++) lt_tick(t += 20u, 0, 500);
    lt_tick(t += 20u, 524288, 500);             /* -24 dBFS: half way */
    for (i = lt_knobs(1), n = 0; i; i >>= 1) n += i & 1u;
    check(n == 8u, "level: half of them half way");

    lt_set(LT_K_HIGH, 0); lt_set(LT_K_LOW, 0);
    for (a = i = 0; a < LK_N; a++) { lt_set(LT_K_ANIM, a); for (s = 0; s < 50u; s++) { lt_tick(t += 20u, 9999999, 0); if (a != LK_USED) i |= lt_knobs(1); } }
    check(!i, "with no knob chosen, none");
    lt_set(LT_K_LOW, 8);
    for (a = LK_FIXED, i = 0; a < LK_USED; a++) { lt_set(LT_K_ANIM, a); for (s = 0; s < 250u; s++) { lt_tick(t += 20u, 9999999, 300); i |= lt_knobs(1); } }
    check(i == 8u, "with one, only that one");

    check(!lt_set(LT_K_ANIM, LK_N) && !lt_set(LT_R_ON, 101) && !lt_set(LT_R_COLOR, 0xFFF) && !lt_set(LT_N, 0), "what is out of range, refused");
    lt_set(LT_R_COLOR + 3, LT_OWN | 0xF0A);
    lt_pack(b);
    lt_defaults();
    lt_unpack(b);
    check(lt_cfg[LT_R_COLOR + 3] == (LT_OWN | 0xF0A) && lt_cfg[LT_K_LOW] == 8u && lt_cfg[LT_R_ON] == 100u, "saved and back");
    memset(none, 0xFF, sizeof none);
    lt_unpack(none);
    check(lt_cfg[LT_K_ANIM] == LK_OFF && lt_cfg[LT_R_ON] == 71u && lt_cfg[LT_R_COLOR] == 0u, "erased flash: the default");
    return bad;
}
