/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The lights (see fx_light.h). The editor draws the same ones (tools/editor, lightKnobs and lightRings): a change here
 * goes there too. */
#include "fx_light.h"

uint16_t lt_cfg[LT_N];
uint16_t lt_dirty;
uint8_t lt_changed;

static const uint16_t lt_default[LT_N] = {LK_OFF, 40, 0xFF, 0x7F, LR_STEADY, 40, 71, 25, 0, 0, 0, 0};   /* (71, 25: the colour / 8, / 64) */
static const uint16_t lt_max[LT_N] = {LK_N - 1, 100, 0xFF, 0x7F, LR_N - 1, 100, 100, 100, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF};

static uint32_t last_ms, k_phase, r_phase, beat_phase;   /* 0..65535: where in its turn each one is */
static uint32_t level;                          /* 0..255, over 48 dB; falls in 0.8 s */
static uint32_t dice = 1, twinkle, twinkle_at;

static int valid(uint32_t p, uint32_t v) { return p < LT_N && v <= lt_max[p] && (p < LT_R_COLOR || v == 0u || v >= LT_OWN); }

void lt_defaults(void)
{
    uint32_t p;
    for (p = 0; p < LT_N; p++) lt_cfg[p] = lt_default[p];
    lt_dirty = (uint16_t)((1u << LT_N) - 1u);
}

int lt_set(uint32_t p, uint32_t v)
{
    if (!valid(p, v)) return 0;
    if (lt_cfg[p] != v) {
        lt_cfg[p] = (uint16_t)v;
        lt_changed = 1;
    }
    return 1;
}

void lt_pack(uint8_t *b)
{
    uint32_t p;
    for (p = 0; p < LT_R_COLOR; p++) *b++ = (uint8_t)lt_cfg[p];
    for (; p < LT_N; p++) { *b++ = (uint8_t)lt_cfg[p]; *b++ = (uint8_t)(lt_cfg[p] >> 8); }
}

void lt_unpack(const uint8_t *b)
{
    uint32_t p, v;
    for (p = 0; p < LT_N; p++) {
        v = *b++;
        if (p >= LT_R_COLOR) v |= (uint32_t)*b++ << 8;
        lt_cfg[p] = valid(p, v) ? (uint16_t)v : lt_default[p];
    }
    lt_dirty = (uint16_t)((1u << LT_N) - 1u);
}

/* a turn's length: 4 s at speed 0, 0.3 s at 100 */
static uint32_t turn_ms(uint32_t speed) { return 1200000u / (300u + 37u * speed); }

/* 0 at -48 dBFS or less, 255 at full scale */
static uint32_t loud(uint32_t peak)
{
    uint32_t e = 0, m = peak;
    if (peak >= 1u << 23) return 255u;
    if (peak < 1u << 15) return 0;
    while (m >= 2u << 15) { m >>= 1; e++; }     /* peak = m * 2^e, m in 2^15 .. 2^16 */
    return (e * 256u + ((m - (1u << 15)) >> 7)) / 8u;   /* (eight octaves, 6 dB each; straight lines between) */
}

void lt_tick(uint32_t now_ms, uint32_t peak, uint32_t beat_ms)
{
    uint32_t dt = now_ms - last_ms, l = loud(peak), fall;
    last_ms = now_ms;
    if (dt > 100u) dt = 100u;                   /* (the first time; or something kept the main loop) */
    k_phase = (k_phase + dt * 65536u / turn_ms(lt_cfg[LT_K_SPEED])) & 0xFFFFu;
    r_phase = (r_phase + dt * 65536u / turn_ms(lt_cfg[LT_R_SPEED])) & 0xFFFFu;
    beat_phase = (beat_phase + dt * 65536u / (beat_ms < 40u ? 40u : beat_ms)) & 0xFFFFu;
    fall = dt * 255u / 800u;
    level = level > fall ? level - fall : 0u;
    if (l > level) level = l;
    if (k_phase >> 13 != twinkle_at) {          /* eight draws a turn */
        twinkle_at = k_phase >> 13;
        dice = dice * 1103515245u + 12345u;
        twinkle = dice >> 16 & 0x7FFFu;
        dice = dice * 1103515245u + 12345u;
        twinkle &= dice >> 16;                  /* one in four */
    }
}

uint32_t lt_knobs(uint32_t used)
{
    const uint32_t all = lt_cfg[LT_K_LOW] | lt_cfg[LT_K_HIGH] << 8, a = lt_cfg[LT_K_ANIM];
    uint32_t k, n = 0, i = 0, at = 0, w = 0;
    for (k = 0; k < LT_KNOBS; k++) n += all >> k & 1u;
    if (a == LK_USED) return used & 0x7FFFu;
    if (a == LK_OFF || !n) return 0;
    if (a == LK_FIXED) return all;
    if (a == LK_TWINKLE) return twinkle & all;
    if (a == LK_BLINK) return k_phase < 0x8000u ? all : 0u;
    if (a == LK_TEMPO) return beat_phase < 0x4000u ? all : 0u;
    if (a == LK_CHASE) at = k_phase * n >> 16;
    if (a == LK_BOUNCE && n > 1u) {
        at = k_phase * (2u * n - 2u) >> 16;
        if (at >= n) at = 2u * n - 2u - at;
    }
    if (a == LK_FILL) at = k_phase * (2u * n) >> 16;
    if (a == LK_LEVEL) at = (level * n + 254u) / 255u;
    for (k = 0; k < LT_KNOBS; k++) {
        uint32_t lit;
        if (!(all >> k & 1u)) continue;
        lit = a == LK_FILL ? (at < n ? i <= at : i > at - n) : a == LK_ALTERNATE ? (i & 1u) == k_phase >> 15 :
              a == LK_LEVEL ? i < at : i == at;
        w |= lit << k;
        i++;
    }
    return w;
}

/* up and down once a turn, 24..256, squared: to the eye, even */
static uint32_t swell(uint32_t phase)
{
    const uint32_t t = (phase & 0x8000u ? 0xFFFFu - (phase & 0xFFFFu) : phase) >> 7;   /* 0..255 */
    return 24u + t * t * 232u / (255u * 255u);
}

/* the brightness (0..100, squared too) of 256 */
static uint32_t bright(uint32_t v) { return v * v * LT_FULL / 10000u; }

static void hue(uint32_t h, uint32_t *c)        /* 0..65535 */
{
    const uint32_t x = (h & 0xFFFFu) * 3u, up = (x & 0xFFFFu) >> 8, s = x >> 16;
    c[s] = 255u - up;
    c[(s + 1u) % 3u] = up;
    c[(s + 2u) % 3u] = 0;
}

void lt_rings(const uint8_t color[LT_SWITCHES][3], uint32_t on, uint8_t *rgb)
{
    const uint32_t a = lt_cfg[LT_R_ANIM];
    uint32_t s, i, j;
    for (s = 0; s < LT_SWITCHES; s++) {
        const uint32_t own = lt_cfg[LT_R_COLOR + s], lit = on >> s & 1u;
        for (i = 0; i < 3u; i++) {
            uint32_t c[3], g = 256u, b = bright(lt_cfg[lit ? LT_R_ON : LT_R_OFF]);
            for (j = 0; j < 3u; j++) c[j] = own ? (own >> (8u - 4u * j) & 15u) * 17u : color[s][j];
            if (a == LR_RAINBOW) hue(0x10000u + (s * 3u + i) * 0x10000u / LT_LEDS - r_phase, c);
            else if (lit) switch (a) {
            case LR_BREATHE: g = swell(r_phase); break;
            case LR_WAVE: g = swell((0x10000u + r_phase - s * 0x2800u) & 0xFFFFu); break;
            case LR_SPIN: g = r_phase * 3u >> 16 == i ? 256u : 32u; break;
            case LR_BLINK: g = r_phase < 0x8000u ? 256u : 0u; break;
            case LR_LEVEL: g = 24u + level * level * 232u / (255u * 255u); break;
            case LR_TEMPO: { const uint32_t t = 255u - (beat_phase >> 8); g = 24u + t * t * 232u / (255u * 255u); break; }
            }
            for (j = 0; j < 3u; j++) *rgb++ = (uint8_t)(c[j] * b * g >> 16);
        }
    }
}
