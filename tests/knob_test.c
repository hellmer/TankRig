/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* What the pedal's knobs do, on a computer, with the firmware's chain, scenes and store over a simulated flash: a knob takes
 * its parameter over when it is turned and lets go when something else moves it, reaches both ends of each, and a preset
 * brings its own functions back; one from before them has none.
 *   gcc -m32 -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/knob_test.c $(ls examples/tankg_fx/fx_*.c |
 *      grep -v view) -lm -o /tmp/kn && /tmp/kn */
#include <stdio.h>
#include <string.h>
#include "fx_knob.h"
#include "fx_scene.h"
#include "fx_store.h"
#include "fx_switch.h"
#include "fx_view.h"

volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
uint32_t fx_ticks(void) { static uint32_t t; return ++t; }
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
static uint32_t marks[FX_BLOCKS];
void fs_mark(uint32_t block, uint32_t param) { marks[block] |= 1u << param; }
static uint8_t flash[0x100000];
int st_hw_step(uint32_t op, uint32_t off, const uint8_t *src, uint32_t n, uint32_t start)
{
    uint32_t i;
    if (start) return 1;
    if (op) for (i = 0; i < n; i++) flash[off + i] &= src[i];
    else memset(flash + off, 0xFF, 4096);
    return 0;
}
int st_hw_read(uint32_t off, uint8_t *dst, uint32_t n) { memcpy(dst, flash + off, n); return 0; }
void st_hw_sync(void) { static int32_t a[256], b[256]; fx_process(a, b, 128); }
static void jobs(void) { while (st_busy()) st_poll(); }
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }

int main(void)
{
    uint32_t b, p, i, ok;
    uint8_t *f = flash + 0xA7000 + 2 * 0x1000;
    memset(flash, 0xFF, sizeof flash);
    if (!fx_init() || !scene_init()) return 2;
    fs_defaults(); st_boot();

    fx_set(FX_OD, OD_DRIVE, 300);
    kn_turn(0, 500); kn_turn(0, 900);
    check(kn_mask() == 1u && fx_p[FX_OD][OD_DRIVE] == 300 && fx_p[FX_KNOBS][KN_MOVED] == 2 && marks[FX_KNOBS], "with no function it moves nothing, and says it was turned");
    check(kn_set(0, KN(FX_OD, OD_DRIVE)) && kn_set(13, KN(FX_PITCH, PS_SEMI)) && kn_mask() == (1u | 1u << 1 | 1u << 14), "two have one");
    check(!kn_set(1, KN(FX_NAM, NAM_LOADED)) && !kn_set(1, KN(FX_NAM, NAM_RATE48)) && !kn_set(1, G_MUTE) && !kn_set(1, KN(FX_PAR, PAR_A)) && !kn_set(1, KN(FX_SCENE, 0)) &&
          !kn_set(1, KN(FX_KNOBS, 0)) && !kn_set(1, KN(6, 0)) && !kn_set(1, KN(FX_OD, OD_N)) && !kn_set(1, KN(FX_BLOCKS, 0)) && !kn_set(1, 16383) && !kn_set(KNOBS, 0), "what is not a knob's is refused");
    kn_turn(0, 900); kn_turn(0, 910);
    check(fx_p[FX_OD][OD_DRIVE] == 300, "it waits until it is turned");
    kn_turn(0, 930); ok = fx_p[FX_OD][OD_DRIVE] == 930; kn_turn(0, 935);
    check(ok && fx_p[FX_OD][OD_DRIVE] == 935, "then follows it, finely");
    fx_set(FX_OD, OD_DRIVE, 100); kn_turn(0, 935); kn_turn(0, 945); ok = fx_p[FX_OD][OD_DRIVE] == 100;
    kn_turn(0, 955);
    check(ok && fx_p[FX_OD][OD_DRIVE] == 955, "it lets go when the editor moves it, until it is turned again");
    scene_add(); fx_set(FX_OD, OD_DRIVE, 200); scene_go(0); kn_turn(0, 955);
    ok = fx_p[FX_OD][OD_DRIVE] == 955; scene_go(1); kn_turn(0, 955); kn_turn(0, 960);
    check(ok && fx_p[FX_OD][OD_DRIVE] == 200, "a scene keeps its value");
    scene_delete(1);

    for (b = 0, ok = 1; b < FX_BLOCKS; b++)     /* everything a knob can do, from end to end */
        for (p = 0; p < FX_PARAMS; p++) {
            uint32_t seen = 0, last = 99999u;
            if (!KN(b, p) || !kn_set(3, KN(b, p))) continue;
            for (i = 0; i <= 1023u; i++) kn_turn(3, i);
            ok = ok && fx_p[b][p] == fx_pmax[b][p];
            for (i = 1024; i-- > 0u;) { kn_turn(3, i); if (fx_p[b][p] != last) { last = fx_p[b][p]; seen++; } }
            ok = ok && fx_p[b][p] == 0 && seen == fx_pmax[b][p] + 1u;
        }
    check(ok, "each parameter from its first value to its last, and all between");
    kn_set(3, 0);

    fx_set(FX_OD, OD_DRIVE, 5);
    st_name_clear(); st_name_char('A'); st_preset_save(2); jobs();
    kn_set(0, KN(FX_RV, RV_MIX)); kn_set(1, KN(FX_PAR, PAR_LEVEL_B)); kn_set(13, 0); st_preset_save(3); jobs();
    st_preset_load(2); jobs();
    check(fx_p[FX_KNOBS][0] == KN(FX_OD, OD_DRIVE) && !fx_p[FX_KNOBS][1] && fx_p[FX_KNOBS][13] == KN(FX_PITCH, PS_SEMI), "a preset brings its own back");
    st_preset_load(3); jobs(); i = fx_p[FX_RV][RV_MIX]; kn_turn(0, 0); kn_turn(0, 10);
    check(fx_p[FX_KNOBS][0] == KN(FX_RV, RV_MIX) && fx_p[FX_KNOBS][1] == KN(FX_PAR, PAR_LEVEL_B) && !fx_p[FX_KNOBS][13] && fx_p[FX_RV][RV_MIX] == i, "and another, its own; its values stay until a turn");
    st_preset_load(2); jobs(); st_boot(); jobs();
    check(fx_p[FX_KNOBS][0] == KN(FX_OD, OD_DRIVE), "and at power-up");
    {                                           /* as TGPB: its scenes shorter and nothing after the cuts, and its own CRC */
        uint32_t c = 0xFFFFFFFFu, j;
        check(f[3] == 'D' && f[919] != 0xFF && f[920] == 0xFF, "a preset is 920 bytes");
        for (i = 1; i < 4; i++) memmove(f + 308 + (i - 1) * 174, f + 308 + (i - 1) * 186, 174);     /* (its scenes had no saturation) */
        memmove(f + 830, f + 866, 26);
        f[3] = 'B'; memset(f + 856, 0xFF, 1024 - 856);
        for (i = 8; i < 856; i++) for (c ^= f[i], j = 0; j < 8; j++) c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
        for (c = ~c, i = 0; i < 4; i++) f[4 + i] = (uint8_t)(c >> (8 * i));
        fx_set(FX_OD, OD_DRIVE, 1); st_preset_load(2); jobs();
        check(fx_p[FX_OD][OD_DRIVE] == 5 && kn_mask() == 1u, "a preset from before the knobs loads, and they do nothing");
    }
    return bad;
}
