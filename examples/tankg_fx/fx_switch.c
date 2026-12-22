/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The footswitches (see fx_switch.h). */
#include "fx_switch.h"
#include "fx_chain.h"
#include "fx_store.h"
#include "fx_scene.h"

#define ACT(t, a) ((uint16_t)((t) << 7 | (a)))
#define TYPE(v) ((v) >> 7)
#define ARG(v) ((v) & 0x7Fu)

uint16_t fs_cfg[FS_PARAMS];
uint16_t fs_dirty;
uint8_t fs_changed;

static struct {
    uint8_t down, taps, used, mom_on, quit;     /* quit: this press left the tuner; its release does nothing */
    uint8_t mom_block, mom_param, mom_set, mom_gen;  /* a momentary action held: what it set, and to what */
    uint32_t t_down, t_up;
} sw[FS_SWITCHES];
static uint8_t gen;                             /* counts presets loaded */
static uint32_t tap_last;                       /* tap tempo: the last press */

void fs_defaults(void)
{
    uint32_t i;
    for (i = 0; i < FS_PARAMS; i++) fs_cfg[i] = 0;
    fs_cfg[0 * FG_N + FG_TAP] = ACT(FA_TOGGLE, FX_OD);     /* as before: A overdrive, B delay, C reverb, D mute */
    fs_cfg[1 * FG_N + FG_TAP] = ACT(FA_TOGGLE, FX_DLY);
    fs_cfg[2 * FG_N + FG_TAP] = ACT(FA_TOGGLE, FX_RV);
    fs_cfg[3 * FG_N + FG_TAP] = ACT(FA_MUTE, 0);
    fs_cfg[FS_LONG_P] = 600;
    fs_cfg[FS_DOUBLE_P] = 300;
    fs_dirty = (uint16_t)((1u << FS_PARAMS) - 1u);
}

static int valid(uint32_t gesture, uint32_t v)
{
    uint32_t t = TYPE(v), a = ARG(v);
    if (t >= FA_TYPES) return 0;
    if ((t == FA_TOGGLE || t == FA_MOMENTARY) && !FX_IS_BLOCK(a)) return 0;
    if (t == FA_PRESET && a >= ST_PRESETS) return 0;
    if (t == FA_SCENE && a >= SCENES) return 0;
    if ((t == FA_MOMENTARY || t == FA_MUTE_MOM) && gesture != FG_TAP) return 0;   /* (it needs the release) */
    return 1;
}

int fs_set(uint32_t p, uint32_t v)
{
    if (p >= FS_PARAMS) return 0;
    if (p == FS_LONG_P) { if (v < 300u || v > 2000u) return 0; }
    else if (p == FS_DOUBLE_P) { if (v < 150u || v > 600u) return 0; }
    else if (!valid(p % FG_N, v)) return 0;
    if (fs_cfg[p] != v) {
        fs_cfg[p] = (uint16_t)v;
        fs_changed = 1;
    }
    if (p < FS_LONG_P && p % FG_N == FG_TAP && (TYPE(v) == FA_MOMENTARY || TYPE(v) == FA_MUTE_MOM)) {
        uint32_t base = p - FG_TAP;             /* momentary: this switch has nothing else */
        uint32_t g;
        for (g = FG_DOUBLE; g < FG_N; g++)
            if (fs_cfg[base + g]) { fs_cfg[base + g] = 0; fs_dirty |= (uint16_t)(1u << (base + g)); }
    }
    return 1;
}

void fs_preset_loaded(void) { gen++; }

static int nav(uint32_t v) { uint32_t t = TYPE(v); return t == FA_PRESET_NEXT || t == FA_PRESET_PREV || t == FA_PRESET; }

void fs_preset_apply(const uint16_t *a)
{
    uint32_t s, g;
    for (s = 0; s < FS_SWITCHES; s++) {
        uint16_t *c = &fs_cfg[s * FG_N];
        for (g = 0; g < FG_N; g++) {
            uint32_t v = a[s * FG_N + g];
            if (!nav(c[g]) && !nav(v) && valid(g, v))
                c[g] = (uint16_t)v;
        }
        if ((TYPE(c[FG_TAP]) == FA_MOMENTARY || TYPE(c[FG_TAP]) == FA_MUTE_MOM) && (c[FG_DOUBLE] || c[FG_LONG]))
            c[FG_TAP] = (uint16_t)(TYPE(c[FG_TAP]) == FA_MUTE_MOM ? FA_MUTE << 7 : FA_TOGGLE << 7 | ARG(c[FG_TAP]));
    }                                           /* (a momentary tap next to a kept preset change: a toggle) */
    fs_dirty = (uint16_t)((1u << FS_PARAMS) - 1u);
}

static uint32_t isqrt(uint32_t x)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > x) b >>= 2;
    while (b) {
        if (x >= r + b) { x -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return r;
}

static void set_param(uint32_t block, uint32_t param, uint32_t v)
{
    if (fx_set(block, param, v))
        fs_mark(block, param);
}

static void act(uint32_t a, uint32_t now)
{
    uint32_t t = TYPE(a), arg = ARG(a);
    switch (t) {
    case FA_TOGGLE: set_param(arg, P_ON, !fx_p[arg][P_ON]); break;
    case FA_MUTE: set_param(FX_GLOBAL, G_MUTE, !fx_p[FX_GLOBAL][G_MUTE]); break;
    case FA_TUNER: set_param(FX_GLOBAL, G_TUNER, !fx_p[FX_GLOBAL][G_TUNER]); break;
    case FA_PRESET_NEXT: st_preset_step(1); break;
    case FA_PRESET_PREV: st_preset_step(-1); break;
    case FA_PRESET: st_preset_load(arg); break;
    case FA_SCENE: scene_go(arg); break;
    case FA_SCENE_NEXT: scene_step(1); break;
    case FA_SCENE_PREV: scene_step(-1); break;
    case FA_TAP_TEMPO: {
        uint32_t ms = now - tap_last;
        tap_last = now;
        if (ms >= 40u && ms <= 1180u) {         /* time = 40 ms + 1140 ms * (v / 1023)^2 */
            set_param(FX_DLY, DLY_TIME, isqrt((ms - 40u) * (1023u * 1023u / 1140u)));
            scene_same(FX_DLY, DLY_TIME);       /* (the song's tempo: in every scene) */
        }
        break;
    }
    }
}

static void mom_press(uint32_t s, uint32_t a)
{
    uint32_t block = TYPE(a) == FA_MUTE_MOM ? FX_GLOBAL : ARG(a), param = TYPE(a) == FA_MUTE_MOM ? G_MUTE : P_ON;
    uint32_t v = !fx_p[block][param];
    sw[s].mom_block = (uint8_t)block;
    sw[s].mom_param = (uint8_t)param;
    sw[s].mom_set = (uint8_t)v;
    sw[s].mom_gen = gen;
    sw[s].mom_on = 1;
    set_param(block, param, v);
}

static void mom_release(uint32_t s)
{
    if (!sw[s].mom_on) return;
    sw[s].mom_on = 0;
    if (sw[s].mom_gen == gen && fx_p[sw[s].mom_block][sw[s].mom_param] == sw[s].mom_set)
        set_param(sw[s].mom_block, sw[s].mom_param, !sw[s].mom_set);
}

void fs_let_go(void)
{
    uint32_t s;
    for (s = 0; s < FS_SWITCHES; s++)
        if (sw[s].mom_on && sw[s].mom_block != FX_GLOBAL)
            mom_release(s);
}

void fs_poll(uint32_t bits, uint32_t now)
{
    uint32_t s;
    for (s = 0; s < FS_SWITCHES; s++) {
        const uint16_t *c = &fs_cfg[s * FG_N];
        uint32_t down = bits >> s & 1u, tap = c[FG_TAP], dbl = c[FG_DOUBLE], lng = c[FG_LONG];
        uint32_t mom = TYPE(tap) == FA_MOMENTARY || TYPE(tap) == FA_MUTE_MOM;
        if (down && !sw[s].down) {              /* pressed */
            sw[s].down = 1;
            sw[s].t_down = now;
            sw[s].used = 0;
            sw[s].quit = 0;
            if (fx_p[FX_GLOBAL][G_TUNER]) {     /* in the tuner, any footswitch leaves it (and does nothing else) */
                uint32_t o;
                set_param(FX_GLOBAL, G_TUNER, 0);
                for (o = 0; o < FS_SWITCHES; o++)
                    sw[o].taps = 0;             /* (nor a tap still waiting for its double) */
                sw[s].used = 1;
                sw[s].quit = 1;
            } else if (mom) { mom_press(s, tap); sw[s].used = 1; }
            else if (sw[s].taps && dbl && now - sw[s].t_up <= fs_cfg[FS_DOUBLE_P]) {
                sw[s].taps = 0;                 /* the second press: the double tap */
                act(dbl, now);
                sw[s].used = 1;
            } else {
                if (sw[s].taps) { sw[s].taps = 0; act(tap, now); }   /* (a late second press: the first was a tap) */
                if (!dbl && !lng) { act(tap, now); sw[s].used = 1; }
            }
        } else if (!down && sw[s].down) {       /* released */
            sw[s].down = 0;
            if (sw[s].quit) sw[s].quit = 0;
            else if (mom) mom_release(s);
            else if (!sw[s].used) {
                if (dbl) { sw[s].taps = 1; sw[s].t_up = now; }
                else act(tap, now);
            }
        } else if (down) {                      /* held */
            if (!mom && lng && !sw[s].used && now - sw[s].t_down >= fs_cfg[FS_LONG_P]) {
                act(lng, now);
                sw[s].used = 1;
            }
        } else if (sw[s].taps && now - sw[s].t_up > fs_cfg[FS_DOUBLE_P]) {
            sw[s].taps = 0;                     /* no second press: a tap */
            act(tap, now);
        }
    }
}
