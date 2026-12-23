/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The scenes of a preset (see fx_scene.h). */
#include "fx_scene.h"
#include "fx_store.h"
#include "fx_switch.h"

static uint16_t v[SCENES][SCENE_N];            /* (the one in use: as scene_keep left it) */
uint8_t scene_moves;
#define cur fx_p[FX_SCENE][SN_CUR]
#define count fx_p[FX_SCENE][SN_COUNT]

static int in_scene(uint32_t b, uint32_t p)
{
    return b == FX_PAR ? p >= PAR_LEVEL_A : FX_IS_BLOCK(b) && !(b == FX_NAM && p >= NAM_LOADED);
}
/* every parameter in the scenes: block b, parameter p, at place i; the resonance remover's cuts after the blocks there were
 * before them, and then the blocks since (from FX_SAT on) */
#define FROM_ (last_ == 0u ? FX_OD : last_ == 1u ? FX_DERESO : FX_SAT)
#define TO_ (last_ == 0u ? FX_SAT : last_ == 1u ? FX_DERESO + 1u : FX_BLOCKS)
#define EACH(b, p, i) for (uint32_t last_ = i = 0; last_ < 3u; last_++) for (b = FROM_; b < TO_; b++) \
    for (p = last_ == 1u ? M_N : 0; p < (b == FX_DERESO && !last_ ? M_N : fx_nparams[b]); p++) if (in_scene(b, p))

static void tell(void) { fs_mark(FX_SCENE, SN_CUR); fs_mark(FX_SCENE, SN_COUNT); }

int scene_init(void)
{
    uint32_t b, p, i;
    EACH(b, p, i) i++;
    return i == SCENE_N;
}

void scene_keep(void)
{
    uint32_t b, p, i;
    EACH(b, p, i) v[cur][i++] = fx_p[b][p];
}

int scene_go(uint32_t s)
{
    uint32_t b, p, i;
    if (s >= count)
        return 0;
    if (s == cur)
        return 1;
    fs_let_go();                                /* (what a momentary footswitch holds is not the scene's) */
    scene_keep();
    st_hw_sync();                               /* right after an audio block: the next one finds all of it */
    EACH(b, p, i) {
        const uint16_t x = v[s][i++];
        if (fx_p[b][p] != x) {
            fx_p[b][p] = x;
            fs_mark(b, p);
        }
    }
    cur = (uint16_t)s;
    scene_moves++;
    tell();
    return 1;
}

int scene_step(int dir) { return scene_go((cur + (dir > 0 ? 1u : count - 1u)) % count); }

int scene_copy(uint32_t s)
{
    uint32_t i;
    if (s >= count)
        return 0;
    fs_let_go();
    scene_keep();
    for (i = 0; i < SCENE_N; i++) v[s][i] = v[cur][i];
    return 1;
}

int scene_add(void)
{
    if (count >= SCENES)
        return 0;
    count++;
    scene_copy(count - 1u);
    return scene_go(count - 1u);
}

int scene_delete(uint32_t s)
{
    uint32_t i;
    if (s >= count || count < 2u)
        return 0;
    if (s == cur) scene_go(s ? s - 1u : 1u);
    for (; s + 1u < count; s++) {
        for (i = 0; i < SCENE_N; i++) v[s][i] = v[s + 1u][i];
        if (cur == s + 1u) cur = (uint16_t)s;
    }
    count--;
    tell();
    return 1;
}

int scene_same(uint32_t block, uint32_t param)
{
    uint32_t b, p, i, s, any = 0;
    EACH(b, p, i) {
        if (b == block && (p == param || param == SAME_ALL))
            for (s = 0, any = 1; s < SCENES; s++) v[s][i] = fx_p[b][p];
        i++;
    }
    return (int)any;
}

uint32_t scene_value(uint32_t s, uint32_t block, uint32_t param)
{
    uint32_t b, p, i;
    EACH(b, p, i) {
        if (b == block && p == param)
            return v[s][i];
        i++;
    }
    return fx_p[block][param];
}

void scene_write(uint32_t s, uint8_t *b)
{
    uint32_t i;
    for (i = 0; i < SCENE_N; i++) {
        *b++ = (uint8_t)v[s][i];
        *b++ = (uint8_t)(v[s][i] >> 8);
    }
}

void scene_load(const uint8_t *f, uint32_t n, uint32_t held)
{
    uint32_t b, p, i, s;
    cur = 0;
    count = (uint16_t)(n >= 1u && n <= SCENES ? n : 1u);
    for (s = 1; s < count; s++)
        EACH(b, p, i) {
            const uint32_t x = i < held ? f[0] | (uint32_t)f[1] << 8 : 0xFFFFu;
            v[s][i] = held == SCENE_N10 && i >= held && b == FX_DERESO && p < DR_BRIGHT ? v[s][held - 1u] :     /* (the one width, for each) */
                      (uint16_t)(x <= fx_pmax[b][p] ? x : fx_p[b][p]);
            if (i++ < held) f += 2;
        }
}
