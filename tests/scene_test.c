/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The scenes of a preset, on a computer, with the firmware's chain, store and footswitches over a simulated flash: each
 * scene keeps its own settings whatever changes them, a change of scene does not touch the chain or anyone's memory and
 * does not click, a preset brings them all back, one from before them has one, and thousands of random orders agree with a
 * plain model.
 *   gcc -m32 -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/scene_test.c $(ls examples/tankg_fx/fx_*.c |
 *      grep -v view) -lm -o /tmp/sc && /tmp/sc */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fx_nam.h"
#include "fx_scene.h"
#include "fx_store.h"
#include "fx_switch.h"
#include "fx_view.h"

#define B 128
volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
uint32_t fx_ticks(void) { static uint32_t t; return ++t; }
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
static uint16_t marks[FX_BLOCKS];
void fs_mark(uint32_t block, uint32_t param) { marks[block] |= (uint16_t)(1u << param); }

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

static double phase, last, last_d, jump, freq = 220, amp = 0.2;
static void block(void)
{
    int32_t a[2 * B], b[2 * B];
    int i;
    for (i = 0; i < B; i++) {
        a[2 * i] = a[2 * i + 1] = (int32_t)(8388607.0 * amp * sin(phase));
        phase += 2 * M_PI * freq / 44118.0;
    }
    fx_process(a, b, B);
    for (i = 0; i < B; i++) {
        double v = b[2 * i] / 8388608.0, d = v - last;
        if (fabs(d - last_d) > jump) jump = fabs(d - last_d);       /* a click is a corner */
        last = v; last_d = d;
    }
}
void st_hw_sync(void) { block(); }
static void settle(int n) { static uint32_t ms; while (n--) { block(); fx_poll(ms += 3); } }

static uint32_t seed = 7;
static uint32_t rnd(uint32_t n) { return ((seed = seed * 1103515245u + 12345u) >> 16 & 0x7FFF) % n; }
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void jobs(void) { int i; for (i = 0; i < 20000 && (st_busy() || i < 2); i++) st_poll(); }
#define NOW fx_p[FX_SCENE][SN_CUR]
#define COUNT fx_p[FX_SCENE][SN_COUNT]
static void tap(uint32_t sw, uint32_t t) { fs_poll(1u << sw, t); fs_poll(0, t + 50u); }
static int chain(int a, int b, int c) { uint8_t s[FX_SLOTS] = {(uint8_t)a, (uint8_t)b, (uint8_t)c}; return fx_set_chain(s, 0, 0); }

/* the model: every scene's values, written down */
static uint16_t m[SCENES][FX_BLOCKS][FX_PARAMS];
static uint32_t mcur, mn;
static int shared(uint32_t b, uint32_t p) { return (b == FX_NAM && p >= NAM_LOADED) || (b == FX_PAR && p <= PAR_B); }
static int scene_block(uint32_t b) { return FX_IS_BLOCK(b) || b == FX_PAR; }
static void m_take(uint32_t s) { memcpy(m[s], (const void *)fx_p, sizeof m[s]); }
static int m_same(void)
{
    uint32_t b, p;
    if (mcur != NOW || mn != COUNT) return 0;
    for (b = 0; b < FX_BLOCKS; b++)
        for (p = 0; p < fx_nparams[b]; p++)
            if (scene_block(b) && !shared(b, p) && fx_p[b][p] != m[mcur][b][p]) return 0;
    return 1;
}
static void change(void)                        /* one parameter in the scene in use, as the editor does */
{
    uint32_t b, p, v;
    do { b = rnd(FX_BLOCKS); } while (!scene_block(b));
    p = rnd(fx_nparams[b]);
    if (shared(b, p)) return;
    v = rnd(fx_pmax[b][p] + 1u);
    if (fx_set(b, p, v)) m[mcur][b][p] = (uint16_t)v;
}

/* the sharpest corner while a block goes from one scene to another and back, over what each of the two has on its own */
static double clicks(uint32_t b, const uint16_t *one, const uint16_t *two)
{
    double alone = 0;
    uint32_t p, i;
    chain((int)b, 0, 0); settle(60);
    while (COUNT > 1u) scene_delete(1);
    for (p = 0; p < fx_nparams[b]; p++) fx_set(b, p, one[p]);
    scene_add();
    for (p = 0; p < fx_nparams[b]; p++) fx_set(b, p, two[p]);
    settle(1500);
    jump = 0; settle(300); alone = jump;
    scene_go(0); settle(1500);
    jump = 0; settle(300); alone = fmax(alone, jump);
    jump = 0;
    for (i = 0; i < 12u; i++) { scene_step(1); settle(40 + (int)rnd(30)); }
    scene_go(0); scene_delete(1);
    fx_set(b, P_ON, 0); settle(300);
    return jump - alone;
}

int main(void)
{
    uint32_t i, k, s;
    memset(flash, 0xFF, sizeof flash);
    if (!fx_init() || !scene_init()) return puts("FAIL fx_init / scene_init"), 1;
    fx_p[FX_GLOBAL][G_HUM] = 0;
    fs_defaults();
    st_boot();
    check(NOW == 0 && COUNT == 1 && !scene_go(1) && scene_step(1) && NOW == 0 && !scene_delete(0), "one scene to start with, and it stays");

    /* ---- verse and chorus ---- */
    chain(FX_OD, FX_DLY, FX_RV); settle(40);
    fx_set(FX_OD, OD_DRIVE, 200);
    check(scene_add() && NOW == 1 && COUNT == 2 && fx_p[FX_OD][OD_DRIVE] == 200, "a new scene starts as the one in use");
    fx_set(FX_OD, P_ON, 1); fx_set(FX_OD, OD_DRIVE, 900); fx_set(FX_DLY, P_ON, 1); fx_set(FX_RV, RV_MIX, 777);
    {
        const uint32_t used = fx_pool_used();
        memset(marks, 0, sizeof marks);
        scene_go(0);
        check(!fx_p[FX_OD][P_ON] && fx_p[FX_OD][OD_DRIVE] == 200 && !fx_p[FX_DLY][P_ON] && fx_p[FX_RV][RV_MIX] == 400, "back in the first: as it was");
        check(marks[FX_OD] == (1u << P_ON | 1u << OD_DRIVE) && marks[FX_DLY] == 1u << P_ON && marks[FX_RV] == 1u << RV_MIX && marks[FX_SCENE] == 3u && !marks[FX_EQ],
              "the editor hears of what changed, and only that");
        scene_go(1);
        check(fx_p[FX_OD][P_ON] && fx_p[FX_OD][OD_DRIVE] == 900 && fx_p[FX_DLY][P_ON] && fx_p[FX_RV][RV_MIX] == 777 && fx_pool_used() == used, "and the second: as it was, with the same memory");
    }

    /* ---- the footswitches ---- */
    fs_set(0, FA_SCENE << 7 | 0); fs_set(3, FA_SCENE << 7 | 1); fs_set(6, FA_SCENE_NEXT << 7); fs_set(9, FA_MOMENTARY << 7 | FX_RV);
    check(!fs_set(1, FA_SCENE << 7 | SCENES), "no such scene for a footswitch");
    tap(0, 1000); check(NOW == 0 && !fx_p[FX_OD][P_ON], "a footswitch per scene");
    tap(1, 2000); check(NOW == 1 && fx_p[FX_OD][P_ON], "and the other");
    tap(2, 3000); k = NOW; tap(2, 4000); check(k == 0 && NOW == 1, "one footswitch for both");
    fs_poll(8, 5000); k = fx_p[FX_RV][P_ON]; fs_poll(8 | 1, 5100);
    check(k == 1 && NOW == 0 && !fx_p[FX_RV][P_ON], "what a footswitch holds down is let go at the change");
    fs_poll(0, 5200); check(!fx_p[FX_RV][P_ON], "and its release does nothing");
    scene_go(1); check(!fx_p[FX_RV][P_ON], "nor did it stay in the scene");
    fs_set(9, FA_TAP_TEMPO << 7); tap(3, 6000); tap(3, 6500);
    k = fx_p[FX_DLY][DLY_TIME]; scene_go(0);
    check(k != 400 && fx_p[FX_DLY][DLY_TIME] == k, "a tapped tempo is every scene's");
    fx_set(FX_OD, OD_TONE, 11); check(scene_same(FX_OD, SAME_ALL), "a block alike in all");
    scene_go(1); check(fx_p[FX_OD][OD_TONE] == 11 && !fx_p[FX_OD][P_ON] && fx_p[FX_RV][RV_MIX] == 777, "and only that block");

    /* ---- presets ---- */
    fx_set(FX_OD, OD_DRIVE, 555); scene_add(); fx_set(FX_EQ, 11, 700);
    st_name_clear(); st_name_char('A'); st_preset_save(2); jobs();
    check(st_cur_preset == 2 && NOW == 2, "saving leaves the scene in use");
    fs_set(9, 0);
    scene_delete(2); scene_delete(1); fx_set(FX_OD, OD_DRIVE, 1); settle(20);
    st_preset_load(2); jobs();
    check(NOW == 0 && COUNT == 3 && fx_p[FX_OD][OD_DRIVE] == 200 && fx_p[FX_RV][RV_MIX] == 400, "a preset loads in its first scene");
    scene_go(1); k = fx_p[FX_OD][OD_DRIVE] == 555 && fx_p[FX_RV][RV_MIX] == 777 && fx_p[FX_EQ][11] == 512;
    scene_go(2); check(k && fx_p[FX_OD][OD_DRIVE] == 555 && fx_p[FX_EQ][11] == 700, "with the others behind");
    st_boot(); check(NOW == 0 && COUNT == 3 && scene_go(2) && fx_p[FX_EQ][11] == 700, "and at power-up too");
    {                                           /* the same as TGPC, TGPA, TGP9, TGP8 and TGP7: with one width for the cuts, without the fixed cuts, the Tube Screamer, and the compressor, their scenes shorter, with their own CRC */
        uint8_t *f = flash + 0xA7000 + 2 * 0x1000, keep[1024];
        uint32_t c, j, ver;
        memcpy(keep, f, sizeof keep);
        fx_set(FX_COMP, P_ON, 1); fx_set(FX_TS, P_ON, 1); st_name_clear(); st_name_char('A');
        scene_go(1); fx_set(FX_COMP, P_ON, 1); fx_set(FX_COMP, 5, 99); fx_set(FX_TS, P_ON, 1); fx_set(FX_TS, TS_MIX, 77); fx_set(FX_DERESO, DR_CUT1 + 3, 333); fx_set(FX_DERESO, DR_Q, 44); fx_set(FX_DERESO, DR_BRIGHT, 55); st_preset_save(2); jobs();
        fx_set(FX_COMP, 5, 98); fx_set(FX_TS, TS_MIX, 78); fx_set(FX_DERESO, DR_CUT1 + 3, 334); st_preset_load(2); jobs();
        check(NOW == 0 && scene_go(1) && fx_p[FX_COMP][P_ON] && fx_p[FX_COMP][5] == 99, "the compressor is in the preset's scenes");
        check(fx_p[FX_TS][P_ON] && fx_p[FX_TS][TS_MIX] == 77, "and the Tube Screamer");
        check(fx_p[FX_DERESO][DR_CUT1 + 3] == 333 && fx_p[FX_DERESO][DR_Q] == 44 && fx_p[FX_DERESO][DR_BRIGHT] == 55 && scene_go(0) && fx_p[FX_DERESO][DR_CUT1 + 3] == 0, "and the fixed cuts");
        fx_set(FX_DERESO, DR_CUT1 + 1, 555); st_preset_save(2); jobs(); fx_set(FX_DERESO, DR_CUT1 + 1, 0); st_preset_load(2); jobs();
        check(fx_p[FX_DERESO][DR_CUT1 + 1] == 555, "in the first scene too");
        fx_set(FX_SAT, P_ON, 1); fx_set(FX_SAT, SAT_KIND, 2); fx_set(FX_KNOBS, 0, 0); fx_p[FX_KNOBS][3] = FX_SAT << 5 | SAT_KIND;
        scene_go(1); fx_set(FX_SAT, P_ON, 1); fx_set(FX_SAT, SAT_KIND, 4); fx_set(FX_SAT, SAT_DRIVE, 321); fx_set(FX_SAT, SAT_FROM, 222); fx_set(FX_SAT, SAT_TO, 888);
        scene_go(0); fx_set(FX_SAT, SAT_FROM, 111); fx_set(FX_SAT, SAT_TO, 999); st_preset_save(2); jobs();
        fx_set(FX_SAT, SAT_KIND, 1); fx_set(FX_SAT, SAT_FROM, 5); fx_set(FX_SAT, SAT_TO, 6); st_preset_load(2); jobs();
        check(f[3] == 'E' && fx_p[FX_SAT][SAT_FROM] == 111 && fx_p[FX_SAT][SAT_TO] == 999 && fx_p[FX_SAT][P_ON] && fx_p[FX_SAT][SAT_KIND] == 2 && fx_p[FX_KNOBS][3] == (FX_SAT << 5 | SAT_KIND) && scene_go(1) && fx_p[FX_SAT][SAT_KIND] == 4 && fx_p[FX_SAT][SAT_DRIVE] == 321 && fx_p[FX_SAT][SAT_FROM] == 222 && fx_p[FX_SAT][SAT_TO] == 888,
              "the saturation too, its kind and its range for each scene, and on a knob");
        {   /* TGPD: scenes of 186 bytes, the cuts and the knobs after them; no range */
            uint8_t now[1024];
            memcpy(now, f, sizeof now);
            memset(f, 0xFF, 1024); memcpy(f, now, 308); f[3] = 'D';
            for (i = 1; i < 4; i++) memcpy(f + 308 + (i - 1) * 186, now + 308 + (i - 1) * 190, 186);
            memcpy(f + 866, now + 878, 54);
            for (c = 0xFFFFFFFFu, i = 8; i < 920; i++) for (c ^= f[i], j = 0; j < 8; j++) c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
            for (c = ~c, i = 0; i < 4; i++) f[4 + i] = (uint8_t)(c >> (8 * i));
            fx_set(FX_DERESO, DR_CUT1 + 1, 0); fx_set(FX_SAT, SAT_FROM, 5); fx_p[FX_KNOBS][3] = 0; st_preset_load(2); jobs();
            k = fx_p[FX_DERESO][DR_CUT1 + 1] == 555 && fx_p[FX_SAT][P_ON] && fx_p[FX_SAT][SAT_KIND] == 2 && fx_p[FX_SAT][SAT_FROM] == 0 && fx_p[FX_SAT][SAT_TO] == 1023 && fx_p[FX_KNOBS][3] == (FX_SAT << 5 | SAT_KIND);
            scene_go(1);
            check(k && fx_p[FX_DERESO][DR_CUT1 + 3] == 333 && fx_p[FX_DERESO][DR_BRIGHT] == 55 && fx_p[FX_SAT][SAT_KIND] == 4 && fx_p[FX_SAT][SAT_DRIVE] == 321 && fx_p[FX_SAT][SAT_FROM] == 0 && fx_p[FX_SAT][SAT_TO] == 1023,
                  "a preset from before the saturation's range: all of it saturates, in every scene");
            memcpy(f, now, sizeof now); fx_p[FX_KNOBS][3] = 0;
        }
        {   /* TGPC: scenes of 174 bytes, the cuts and the knobs after them; no block 23 */
            uint8_t now[1024];
            memcpy(now, f, sizeof now);
            memset(f, 0xFF, 1024); memcpy(f, now, 308); f[3] = 'C'; memset(f + 148, 0xFF, 12);
            for (i = 1; i < 4; i++) memcpy(f + 308 + (i - 1) * 174, now + 308 + (i - 1) * 190, 174);
            memcpy(f + 830, now + 878, 54);
            for (c = 0xFFFFFFFFu, i = 8; i < 884; i++) for (c ^= f[i], j = 0; j < 8; j++) c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
            for (c = ~c, i = 0; i < 4; i++) f[4 + i] = (uint8_t)(c >> (8 * i));
            fx_set(FX_DERESO, DR_CUT1 + 1, 0); fx_set(FX_DERESO, DR_BRIGHT, 9); fx_p[FX_KNOBS][3] = 0; st_preset_load(2); jobs();
            k = fx_p[FX_DERESO][DR_CUT1 + 1] == 555 && fx_p[FX_DERESO][DR_BRIGHT] == 0 && !fx_p[FX_SAT][P_ON] && fx_p[FX_KNOBS][3] == (FX_SAT << 5 | SAT_KIND);
            scene_go(1);
            check(k && fx_p[FX_DERESO][DR_CUT1 + 3] == 333 && fx_p[FX_DERESO][DR_Q] == 44 && fx_p[FX_DERESO][DR_BRIGHT] == 55 && fx_p[FX_TS][TS_MIX] == 77 && !fx_p[FX_SAT][P_ON],
                  "a preset from before the saturation: its cuts, its knobs and its scenes, with it off");
            memcpy(f, now, sizeof now); fx_p[FX_KNOBS][3] = 0;
        }
        {   /* TGPA: scenes of 166 bytes, then 9 values */
            uint8_t now[1024];
            memcpy(now, f, sizeof now);
            memset(f, 0xFF, 1024); memcpy(f, now, 308); f[3] = 'A';
            for (i = 1; i < 4; i++) memcpy(f + 308 + (i - 1) * 166, now + 308 + (i - 1) * 190, 166);
            memset(f + 148, 0xFF, 12); memcpy(f + 806, now + 878, 18); f[806 + 16] = 33; f[806 + 17] = 0;
            for (c = 0xFFFFFFFFu, i = 8; i < 824; i++) for (c ^= f[i], j = 0; j < 8; j++) c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
            for (c = ~c, i = 0; i < 4; i++) f[4 + i] = (uint8_t)(c >> (8 * i));
            fx_set(FX_DERESO, DR_CUT1 + 1, 0); fx_set(FX_DERESO, DR_BRIGHT, 9); st_preset_load(2); jobs();
            k = fx_p[FX_DERESO][DR_CUT1 + 1] == 555 && fx_p[FX_DERESO][DR_Q] == 33 && fx_p[FX_DERESO][DR_Q + 3] == 33 && fx_p[FX_DERESO][DR_BRIGHT] == 0;
            scene_go(1);
            check(k && fx_p[FX_DERESO][DR_CUT1 + 3] == 333 && fx_p[FX_DERESO][DR_Q] == 44 && fx_p[FX_DERESO][DR_Q + 1] == 44 && fx_p[FX_DERESO][DR_Q + 3] == 44 && fx_p[FX_DERESO][DR_BRIGHT] == 0,
                  "a preset with one width for the cuts: each has it, in each scene");
        }
        for (ver = 9; ver >= 7; ver--) {
            const uint32_t size = ver == 9 ? 148 : ver == 8 ? 138 : 126, all = 308 + 3 * size;
            fx_set(FX_TS, P_ON, 1); fx_set(FX_COMP, P_ON, 1);
            memset(f, 0xFF, 1024); fx_set(FX_DERESO, DR_CUT1 + 1, 555); memcpy(f, keep, 308);
            f[3] = (uint8_t)('0' + ver);
            memset(f + 148, 0xFF, 12);
            if (ver < 9) memset(f + 172, 0xFF, 12);
            if (ver == 7) memset(f + 244, 0xFF, 12);
            else { f[244] = 1; f[245] = 0; }    /* (its compressor, on) */
            for (i = 1; i < 3; i++) memcpy(f + 308 + (i - 1) * size, keep + 308 + (i - 1) * 190, size);
            for (c = 0xFFFFFFFFu, i = 8; i < all; i++) for (c ^= f[i], j = 0; j < 8; j++) c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
            for (c = ~c, i = 0; i < 4; i++) f[4 + i] = (uint8_t)(c >> (8 * i));
            st_preset_load(2); jobs();
            k = COUNT == 3 && NOW == 0 && fx_p[FX_OD][OD_DRIVE] == 200 && fx_p[FX_COMP][P_ON] == (ver >= 8) && !fx_p[FX_TS][P_ON] && fx_p[FX_DERESO][DR_CUT1 + 1] == 0;
            scene_go(1); k = k && fx_p[FX_DERESO][DR_CUT1 + 1] == 0 && fx_p[FX_OD][OD_DRIVE] == 555 && fx_p[FX_RV][RV_MIX] == 777 && !fx_p[FX_COMP][P_ON] && !fx_p[FX_TS][P_ON];
            scene_go(2); check(k && fx_p[FX_EQ][11] == 700 && !fx_p[FX_COMP][P_ON] && !fx_p[FX_TS][P_ON],
                               ver == 9 ? "a preset from before the fixed cuts: all its scenes, with none" : ver == 8 ? "a preset from before the Tube Screamer: all its scenes, with it off" : "a preset from before the compressor: all its scenes, with both off");
        }
        memcpy(f, keep, sizeof keep);
    }
    {                                           /* the same as TGP6: its first 304 bytes, with their own CRC */
        uint8_t *f = flash + 0xA7000 + 2 * 0x1000;
        uint32_t c = 0xFFFFFFFFu, j;
        f[3] = '6'; memset(f + 304, 0xFF, 1024);
        for (i = 8; i < 304; i++) for (c ^= f[i], j = 0; j < 8; j++) c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
        for (c = ~c, i = 0; i < 4; i++) f[4 + i] = (uint8_t)(c >> (8 * i));
        st_preset_load(2); jobs();
        check(st_result != 2 && COUNT == 1 && NOW == 0 && fx_p[FX_OD][OD_DRIVE] == 200 && !scene_go(1), "a preset from before the scenes has one");
    }

    /* ---- anything, against the model ---- */
    chain(0, 0, 0); settle(20);
    mcur = 0; mn = 1; m_take(0);
    for (i = 0, k = 0; i < 40000u; i++) {
        const uint32_t what = rnd(100);
        s = rnd(SCENES);
        if (what < 60) change();
        else if (what < 80) { if (scene_go(s) != (s < mn)) k++; if (s < mn) mcur = s; }
        else if (what < 84) { const int dir = rnd(2) ? 1 : -1; scene_step(dir); mcur = (mcur + (dir > 0 ? 1u : mn - 1u)) % mn; }
        else if (what < 88) { if (scene_add() != (mn < SCENES)) k++; if (mn < SCENES) { memcpy(m[mn], m[mcur], sizeof m[0]); mcur = mn++; } }
        else if (what < 91) {
            if (scene_delete(s) != (s < mn && mn > 1u)) k++;
            if (s < mn && mn > 1u) {
                uint32_t to = mcur == s ? (s ? s - 1u : 0u) : mcur > s ? mcur - 1u : mcur, j;
                for (j = s; j + 1u < mn; j++) memcpy(m[j], m[j + 1u], sizeof m[0]);
                mn--; mcur = to;
            }
        } else if (what < 94) { if (scene_copy(s) != (s < mn)) k++; if (s < mn && s != mcur) memcpy(m[s], m[mcur], sizeof m[0]); }
        else if (what < 97) {
            uint32_t b, j, p;
            do { b = rnd(FX_BLOCKS); } while (!scene_block(b));
            scene_same(b, SAME_ALL);
            for (j = 0; j < SCENES; j++) for (p = 0; p < fx_nparams[b]; p++) m[j][b][p] = m[mcur][b][p];
        } else if (what < 98 && i % 7u == 0) {  /* saved, spoiled and loaded */
            st_preset_save(5); jobs();
            change(); if (mn > 1u) scene_delete(1);
            st_preset_load(5); jobs(); mcur = 0;
            {   /* (change() wrote in the model: the pedal's is what was saved) */
                uint32_t j, keep = NOW;
                if (COUNT != mn) k++;
                for (j = 0; j < mn; j++) { scene_go(j); m_take(j); }
                scene_go(keep);
            }
        }
        if (!m_same()) k++;
    }
    check(k == 0, "40,000 orders at random: as the model says");

    /* ---- clicks ---- */
    nam_rx_begin();                             /* a capture, made up */
    for (i = 0; i < NAM_WEIGHTS; i++) {
        union { float f; uint32_t u; } w = {(float)(sin(i * 2.0) / 8)};
        nam_rx_word(i, w.u);
    }
    if (!nam_rx_end(NAM_WEIGHTS)) check(0, "the capture is taken");
    while (COUNT > 1u) scene_delete(1);
    puts("     the sharpest corner of a sine at 0.2, over the steady ones, going to and fro:");
    {
        double worst = 0;
        static const struct { uint8_t b; const char *name; uint16_t one[FX_PARAMS], two[FX_PARAMS]; } t[] = {
            {FX_OD, "overdrive, off to on", {0, 100, 300, 300}, {1, 900, 900, 500}},
            {FX_DLY, "delay, another time", {1, 300, 300, 300, 700}, {1, 500, 600, 600, 300}},
            {FX_RV, "reverb, off to on", {0, 512, 512, 400, 0, 768}, {1, 700, 600, 600, 200, 768}},
            {FX_RV, "reverb, another size", {1, 512, 512, 400, 0, 200}, {1, 700, 600, 600, 200, 1000}},
            {FX_PITCH, "pitch, off to on", {0, 36, 100, 1023}, {1, 36, 100, 1023}},
            {FX_PITCH, "pitch, +12 to +7", {1, 36, 100, 1023}, {1, 31, 100, 700}},
            {FX_GATE, "gate, off to on", {0, 512, 400, 1023, 0, 1023}, {1, 300, 400, 1023, 0, 1023}},
            {FX_FUZZ, "fuzz, off to on", {0, 600, 500, 600, 0, 1023}, {1, 600, 500, 600, 0, 1023}},
            {FX_FUZZ, "fuzz, the other type", {1, 600, 500, 600, 0, 1023}, {1, 600, 500, 600, 1023, 1023}},
            {FX_FUZZ, "fuzz, another volume", {1, 600, 500, 400, 0, 1023}, {1, 700, 500, 900, 0, 600}},
            {FX_OD, "overdrive, other knobs", {1, 100, 300, 300}, {1, 900, 900, 900}},
            {FX_LOFI, "lo-fi, other knobs", {1, 300, 300, 600, 300, 1023}, {1, 100, 100, 900, 600, 500}},
            {FX_NAM, "NAM, off to on", {0, 568, 731, 0, 1}, {1, 568, 731, 0, 1}},
            {FX_NAM, "NAM, other levels", {1, 300, 731, 0, 1}, {1, 800, 500, 0, 1}},
            {FX_IR, "cabinet without a response", {1, 200}, {1, 800}},
            {FX_EQ, "equaliser, another curve", {1, 438, 512, 427, 512, 375, 725, 512, 375, 662, 512, 512}, {1, 438, 900, 427, 200, 375, 725, 800, 375, 662, 300, 600}},
            {FX_DERESO, "resonances, off to on", {0, 512, 600, 600, 400, 1023}, {1, 900, 900, 100, 400, 1023}},
            {FX_COMP, "compressor, off to on", {0, 409, 387, 665, 512, 460}, {1, 409, 387, 665, 512, 460}},
            {FX_COMP, "compressor, other knobs", {1, 700, 100, 300, 300, 256}, {1, 200, 900, 300, 300, 700}},
            {FX_TS, "tube screamer, off to on", {0, 512, 512, 640, 1023}, {1, 512, 512, 640, 1023}},
            {FX_TS, "tube screamer, other knobs", {1, 0, 100, 400, 1023}, {1, 1023, 900, 900, 1023}},
            {FX_TS, "tube screamer, mix", {1, 512, 512, 640, 0}, {1, 512, 512, 640, 700}},
            {FX_SAT, "saturation, off to on", {0, 512, 512, 640, 1023, 1, 0, 1023}, {1, 512, 512, 640, 1023, 1, 0, 1023}},
            {FX_SAT, "saturation, other knobs", {1, 0, 100, 400, 1023, 0, 0, 1023}, {1, 1023, 900, 900, 1023, 0, 0, 1023}},
            {FX_SAT, "saturation, mix", {1, 512, 512, 640, 0, 2, 0, 1023}, {1, 512, 512, 640, 700, 2, 0, 1023}},
            {FX_SAT, "saturation, tape to triode", {1, 512, 512, 640, 1023, 0, 0, 1023}, {1, 700, 512, 640, 1023, 1, 0, 1023}},
            {FX_SAT, "saturation, transformer to transistor", {1, 512, 512, 640, 1023, 3, 0, 1023}, {1, 512, 512, 640, 1023, 4, 0, 1023}},
            {FX_SAT, "saturation, a range, in and out", {1, 900, 512, 640, 1023, 1, 0, 1023}, {1, 900, 512, 640, 1023, 1, 600, 500}},
            {FX_SAT, "saturation, another range", {1, 900, 512, 640, 1023, 4, 100, 900}, {1, 900, 512, 640, 1023, 4, 800, 300}},
            {FX_SAT, "saturation, a range, off to on", {0, 900, 512, 640, 1023, 1, 400, 500}, {1, 900, 512, 640, 1023, 1, 400, 500}},
            {FX_SAT, "saturation, a range, mix", {1, 900, 512, 640, 0, 1, 400, 500}, {1, 900, 512, 640, 800, 1, 400, 500}},
            {FX_LOFI, "lo-fi, off to on", {0, 500, 500, 600, 300, 1023}, {1, 500, 500, 600, 300, 1023}},
        };
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            double r = clicks(t[i].b, t[i].one, t[i].two);
            printf("     %-26s %.4f\n", t[i].name, r);
            worst = fmax(worst, r);
        }
        check(worst < 0.01, "no clicks: nothing sharper than the sound itself by more than 0.01");
    }
    puts(bad ? "FAIL" : "ok");
    return bad;
}
