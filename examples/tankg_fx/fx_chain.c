/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The Tank-G effects chain (see fx_chain.h). The signal is stereo float from the input on (the left input feeds
 * both sides), so the blocks can go in any order.
 *
 * Overdrive: a 120 Hz high-pass ahead of the clipper (keeps the low end from turning to mud), gain 1.5x to
 * 300x, a soft clipper with a little asymmetry (even harmonics, as a diode pair that does not quite match),
 * a DC blocker, then a two-pole low-pass tone control (600 Hz to 8 kHz) and the level.
 * Delay: one 16-bit line of up to 1.2 s fed with the sum of both sides; the repeats darken (a low-pass in the
 * loop, the tone parameter). Turning the time glides it, so the repeats bend instead of clicking. Switched off,
 * it stops taking input and the repeats already in it fade out (trails).
 * Reverb: fx_reverb.c (GalaxiaSDK examples/reverb), with its own crossfading bypass.
 * NAM: fx_nam.c, an A2-Lite amp capture, on the mono sum; switching crossfades. Without a model it passes.
 * Pitch: fx_pitch.c, on the mono sum; switching crossfades.
 * Cabinet: fx_ir.c, an impulse response, on the mono sum; switching crossfades. Without a response it passes.
 * Blocks 16..23: GalaxiaSDK's lo-fi, the noise gate, the fuzz, the equaliser, the resonance remover, the compressor, the
 * Tube Screamer and the saturation, fx_mfx.c. The tuner (global parameter 2) listens to the input and silences
 * the output. NAM's work can be shared with the second core (global parameter 3; fx_nam.c).
 * Switching the overdrive or the mute crossfades over one block (about 3 ms): no clicks. A new chain order
 * fades out, swaps and fades back in, 12 ms each way; NAM, the pitch and the cabinet crossfade over 12 ms too.
 *
 * Parallel paths (block 9): the signal splits ahead of the first slot in a path, path A's blocks run on it, then
 * path B's on a copy, and the two are added. Each block exists once, so two paths cost the CPU of their blocks and
 * 1.3 % more (measured). Some blocks answer late (NAM on two cores or at 48 kHz, the oversampling of the fuzz, the Tube Screamer and the saturation) and the
 * paths would cancel at some frequencies when added, so the path that is ahead starts from an older signal. Not the
 * pitch shifter: its delay moves all the time, and what it plays is another note.
 *
 * Memory: a slot can be empty, and only the blocks in the chain hold their buffers. They share one pool (arena),
 * laid out in block order at the swap, while the output is faded out: a block that stays where it was keeps its
 * buffers (a new order alone moves nothing), one that arrives or moves starts silent (lay_go). fx_set refuses a chain whose
 * blocks do not fit (and the audio keeps the old chain if it ever sees one: a torn read of the slots). */
#include "fx_chain.h"
#include "fx_knob.h"
#include "fx_dsp.h"
#include "fx_reverb.h"
#include "fx_nam.h"
#include "fx_pitch.h"
#include "fx_resample.h"
#include "fx_mfx.h"
#include "fx_tuner.h"
#include "fx_hum.h"
#include "fx_ir.h"
#include "fx_view.h"

#define DLY_LEN 52992u                          /* 1.2 s at 44.1 kHz */
#define DLY_MIN 0.04f                           /* seconds */
#define DLY_MAX 1.18f
#define FRAMES_MAX 128u

volatile uint16_t fx_p[FX_BLOCKS][FX_PARAMS] = {
    [FX_GLOBAL] = {1023, 0, 0, 1, FX_PITCH, FX_OD, FX_NAM, FX_DLY, FX_RV, 0, 0, 0, 1},
    [FX_OD] = {0, 400, 600, 512},
    [FX_DLY] = {0, 400, 400, 400, 700},
    [FX_RV] = {0, 512, 512, 400, 0, 768},
    [FX_NAM] = {0, 568, 731, 0, 1},             /* input +8 dB, output 0 dB, at 48 kHz */
    [FX_PITCH] = {0, 36, 100, 1023},            /* +12 semitones, all wet */
    [FX_PAR] = {0, 0, PAR_LEVEL, PAR_LEVEL, 0},
    [FX_IR] = {0, 512},                         /* 0 dB */
    [FX_SCENE] = {0, 1},
    [FX_LOFI] = {0, 500, 500, 600, 300, 1023},
    [FX_GATE] = {0, 512, 400, 1023, 0, 1023},   /* -55 dBFS, 80 ms, closes all the way (90 dB); all wet */
    [FX_FUZZ] = {0, 600, 500, 600, 0, 1023},    /* a Big Muff */
    [FX_EQ] = {0, 438, 512, 427, 512, 375, 725, 512, 375, 662, 512, 512},   /* flat: 100 Hz, 400 Hz and 2 kHz (Q 1), 5 kHz */
    [FX_DERESO] = {0, 512, 600, 600, 400, 1023,    /* 7.5 dB above, cuts up to 10.5 dB, from 1.4 kHz, 0.3 s; */
                   344, 0, 492, 0, 640, 0, 770, 0, 520, 520, 520, 520, 0},   /* 500 Hz, 1, 2 and 3.7 kHz, none cut yet; Q 5 */
    [FX_COMP] = {0, 409, 387, 665, 512, 460},   /* -30 dBFS, 4:1, 10 ms, 200 ms, +8 dB */
    [FX_TS] = {0, 512, 512, 640, 1023},         /* all wet */
    [FX_SAT] = {0, 512, 512, 640, 1023, 0, 0, 1023},   /* tape, all wet, the whole range */
};
const uint8_t fx_nparams[FX_BLOCKS] = {G_N, OD_N, DLY_N, RV_N, NAM_N, PS_N, [FX_PAR] = PAR_N, [FX_IR] = IR_N, [FX_SCENE] = 2, [FX_KNOBS] = KN_N,
                                       [FX_LOFI] = M_N, M_N, M_N, EQ_N, DR_N, M_N, TS_N, SAT_N};
const uint16_t fx_pmax[FX_BLOCKS][FX_PARAMS] = {
    [FX_GLOBAL] = {1023, 1, 1, 1, FX_BLOCKS - 1, FX_BLOCKS - 1, FX_BLOCKS - 1, FX_BLOCKS - 1, FX_BLOCKS - 1,
                   FX_BLOCKS - 1, FX_BLOCKS - 1, FX_BLOCKS - 1, 1},   /* (slots: 0 empty) */
    [FX_OD] = {1, 1023, 1023, 1023},
    [FX_DLY] = {1, 1023, 1023, 1023, 1023},
    [FX_RV] = {1, 1023, 1023, 1023, 1023, 1023},
    [FX_NAM] = {1, 1023, 1023, 0, 1},           /* (loaded: read only, fx_poll sets it) */
    [FX_PITCH] = {1, 48, 200, 1023},
    [FX_PAR] = {(1u << FX_SLOTS) - 1u, (1u << FX_SLOTS) - 1u, PAR_LEVEL_MAX, PAR_LEVEL_MAX, 1},
    [FX_IR] = {1, 1023},                        /* (the scenes and the knobs: 0, fx_scene.c and fx_knob.c set them) */
#define MFX_MAX {1, 1023, 1023, 1023, 1023, 1023}
    [FX_LOFI] = MFX_MAX,
    [FX_GATE] = MFX_MAX, [FX_FUZZ] = MFX_MAX, [FX_COMP] = MFX_MAX,
    [FX_TS] = {1, 1023, 1023, 1023, 1023},
    [FX_SAT] = {1, 1023, 1023, 1023, 1023, 4, 1023, 1023},
    [FX_DERESO] = {1, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023},
    [FX_EQ] = {1, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023},
};

static struct mfx_line dly = {0, DLY_LEN, 0};    /* its line: DLY_LEN int16 of the pool */
static float dly_time, dly_lp, dly_in;          /* dly_in: the input gain, glides 0 <-> 1 with the switch */
static float od_hp[2], od_dc_x[2], od_dc_y[2], od_t1[2], od_t2[2], od_mix;
static float s_gain, s_level, s_vol, s_tone, s_fb, s_wet, s_dtone, s_order = 1.0f;
static uint8_t lane_a, lane_b;                  /* the slots in each path, now */
static uint8_t order[FX_SLOTS], started;        /* (all empty until the first block lays the chain out) */
static float nam_mix, ps_mix, ir_mix;
static float nam_open = 1.0f;                   /* NAM's output in silence (nam) */
static uint32_t nam_still;                      /* samples of silence into it, so far */
static uint8_t nam_rate, nam_idle = 1;        /* the rate NAM runs at; it was off (its history is stale) */
static uint8_t stereo;                          /* the two sides differ (after the reverb): until then, work on one */
static uint8_t dly_idle, rv_off;                /* switched off and silent: skipped */
static uint32_t dly_quiet;
#define FUZZ_LATE 19u                           /* how late the fuzz, the Tube Screamer and the saturation answer (fx_twice.h), samples; */
#define RS_LATE 19u                             /* and NAM's resampling (tests/parallel_test.c measures both) */
#define NAM_STILL 11025u
#define LIM_CEIL 0.97724f                       /* -0.2 dBFS */
static float lim_g = 1.0f;                      /* the output limiter's gain */
#define RAM3 __attribute__((section(".bss.ram3")))      /* (runtime/app.ld) */
static float mono[FRAMES_MAX] RAM3, buf_l[FRAMES_MAX] RAM3, buf_r[FRAMES_MAX] RAM3;
volatile uint32_t fx_block_ticks[FX_BLOCKS];

/* ---- the memory pool ---- */
#define DLY_BYTES (DLY_LEN * 2u)
#define RV_BYTES ((347u + 557u) * 4u + (1499u + 1877u + 2251u + 2647u + 3001u + 3373u + 3797u + 4373u + 5292u) * 2u)
#define NAM_BYTES (7803u * 3u * 4u + (81u * 16u + 74u * 20u) * 2u + (144u + 200u) * 4u)   /* its history + the resampler */
#define PAR_RING 256u                           /* (a block and the longest wait) */
#define PAR_BYTES ((PAR_RING + FRAMES_MAX) * 2u * 4u)
#define IR_BYTES (128u * (32u * 2u * 2u * 4u + 2u * 4u + 2u * 4u + 4u) + 96u * 2u * 4u)
#define PITCH_BYTES ((4096u + 16u) * 4u + 129u * 32u)
/* the pool: the chain holds as much as fits. The eight blocks that ask for most, in two paths, take 357 KiB; build.sh
 * says how much RAM is left outside it */
#define POOL_BYTES (383u * 1024u)                /* (12 KiB went to the editor's view, fx_view.c, 8 to Bluetooth, 1 to fx_hum.c) */
static float pool[POOL_BYTES / 4u] __attribute__((aligned(8)));
static uint32_t at[FX_BLOCKS];                  /* each block's place in the pool, in floats */
static volatile uint32_t in_chain;              /* bit per block: holding its memory now */

static uint32_t need(uint32_t block)            /* (the modules say it too: fx_init checks they agree) */
{
    switch (block) {
    case FX_DLY: return DLY_BYTES;
    case FX_RV: return RV_BYTES;
    case FX_NAM: return NAM_BYTES;
    case FX_PITCH: return PITCH_BYTES;
    case FX_PAR: return PAR_BYTES;
    case FX_IR: return IR_BYTES;
    default: return block >= FX_MFX_FIRST && block < FX_BLOCKS ? mfx_bytes(block) : 0u;
    }
}

/* its share of the pool: each block starts 8-byte aligned */
static uint32_t span(uint32_t block) { return (need(block) + 7u) & ~7u; }

/* each block's memory while it is in the chain, for the editor's meter */
uint32_t fx_bytes(uint32_t block) { return block < FX_BLOCKS && (in_chain >> block & 1u) ? span(block) : 0; }
uint32_t fx_pool_bytes(void) { return POOL_BYTES; }
uint32_t fx_pool_used(void)
{
    uint32_t b, sum = 0;
    for (b = FX_OD; b < FX_BLOCKS; b++) sum += fx_bytes(b);
    return sum;
}

static void par_attach(float *mem);
static void dly_clear(void)                     /* (two samples at a time) */
{
    uint32_t n, *w = (uint32_t *)(void *)dly.buf;
    for (n = 0; n < DLY_LEN / 2u; n++) w[n] = 0;
}
static void attach(uint32_t block, float *mem)
{
    switch (block) {
    case FX_DLY:
        dly.buf = (int16_t *)mem;
        dly_clear();
        dly.pos = 0;
        dly_lp = 0.0f;
        dly_idle = 0;
        dly_quiet = 0;
        break;
    case FX_RV: rv_attach(mem); rv_off = 0; break;
    case FX_NAM: nam_attach(mem); rs_attach(mem + nam_bytes / 4u); break;
    case FX_PITCH: pitch_attach(mem); break;
    case FX_PAR: par_attach(mem); break;
    case FX_IR: ir_attach(mem); break;
    default: if (block >= FX_MFX_FIRST) mfx_attach(block, mem);
    }
}

/* the swap, while the output is silent: the blocks of the new chain, in block order; those that move start clean.
 * Clearing their memory takes time (the delay's line alone, a tenth of an audio block), so it goes over as many blocks as it
 * needs, a quarter of each at most before the last one begun, and the chain rests meanwhile. All of it at once, with
 * the new chain on top, came late */
#define LAY_TICKS 17000u                        /* fx_ticks: 24 MHz, 69,600 an audio block */
static struct { uint32_t want, off; uint8_t on, b, slot[FX_SLOTS], a_, b_; } lay;
static void lay_begin(uint32_t want)
{
    uint32_t b, off = 0, stay = 0;
    for (b = FX_OD; b < FX_BLOCKS; b++) {
        if (!(want >> b & 1u) || need(b) == 0u)
            continue;
        if ((in_chain >> b & 1u) && at[b] == off)
            stay |= 1u << b;
        off += span(b) / 4u;
    }
    in_chain = stay;                            /* the others' memory is anyone's from here on */
    lay.want = want;
    lay.off = 0;
    lay.b = FX_OD;
    lay.on = 1;
}

static void lay_go(void)
{
    const uint32_t t0 = fx_ticks();
    uint32_t did = 0;
    for (; lay.b < FX_BLOCKS; lay.b++) {
        const uint32_t b = lay.b;
        if (!(lay.want >> b & 1u) || need(b) == 0u)
            continue;
        if (!(in_chain >> b & 1u)) {
            if (did++ && fx_ticks() - t0 > LAY_TICKS)      /* (one at least each time) */
                return;                         /* the rest, in the next audio block */
            at[b] = lay.off;
            attach(b, &pool[lay.off]);
            in_chain |= 1u << b;
        }
        lay.off += span(b) / 4u;
    }
    in_chain = lay.want;                        /* (with the blocks that need no memory) */
    lay.on = 0;
}

int fx_init(void)
{
    return DLY_BYTES == DLY_LEN * sizeof(int16_t) && RV_BYTES == rv_bytes && NAM_BYTES == nam_bytes + rs_bytes &&
           PITCH_BYTES == pitch_bytes && IR_BYTES == ir_bytes;
}

/* the blocks in these slots, and FX_PAR if any is in a path (par: the slots in either); 0: not a valid chain */
static uint32_t chain_bits(const uint32_t *slot, uint32_t par)
{
    uint32_t s, bits = 0;
    for (s = 0; s < FX_SLOTS; s++) {
        if (slot[s] == 0u)
            continue;                           /* empty */
        if (!FX_IS_BLOCK(slot[s]) || (bits >> slot[s] & 1u))
            return 0;
        bits |= 1u << slot[s] | (par >> s & 1u) << FX_PAR;
    }
    return bits | 1u;                           /* (bit 0: valid, even when empty) */
}

int fx_set(uint32_t block, uint32_t param, uint32_t v)
{
    if (block >= FX_BLOCKS || block == FX_SCENE || block == FX_KNOBS || param >= fx_nparams[block] || v > fx_pmax[block][param])
        return 0;
    if (block == FX_GLOBAL && param >= G_SLOT1 && param < G_SLOT1 + FX_SLOTS) {
        uint32_t s;
        uint8_t slot[FX_SLOTS];
        for (s = 0; s < FX_SLOTS; s++)
            slot[s] = (uint8_t)fx_p[FX_GLOBAL][G_SLOT1 + s];
        for (s = 0; s < FX_SLOTS; s++)          /* a block already in another slot swaps with this slot's */
            if (v != 0u && slot[s] == v)
                slot[s] = slot[param - G_SLOT1];
        slot[param - G_SLOT1] = (uint8_t)v;
        return fx_set_chain(slot, fx_p[FX_PAR][PAR_A], fx_p[FX_PAR][PAR_B]);
    }
    if (block == FX_PAR && param <= PAR_B) {
        uint32_t s;
        uint8_t slot[FX_SLOTS];
        for (s = 0; s < FX_SLOTS; s++)
            slot[s] = (uint8_t)fx_p[FX_GLOBAL][G_SLOT1 + s];
        return fx_set_chain(slot, param == PAR_A ? v : fx_p[FX_PAR][PAR_A], param == PAR_B ? v : fx_p[FX_PAR][PAR_B]);
    }
    fx_p[block][param] = (uint16_t)v;
    return 1;
}

static uint32_t chain_need(uint32_t bits)
{
    uint32_t b, bytes = 0;
    for (b = FX_OD; b < FX_BLOCKS; b++)
        if (bits >> b & 1u)
            bytes += span(b);
    return bytes;
}

int fx_set_chain(const uint8_t *slot, uint32_t a, uint32_t b)
{
    uint32_t s, w[FX_SLOTS], bits;
    for (s = 0; s < FX_SLOTS; s++)
        w[s] = slot[s];
    bits = chain_bits(w, a | b);
    if (!bits || chain_need(bits) > POOL_BYTES)
        return 0;                               /* does not fit */
    for (s = 0; s < FX_SLOTS; s++)              /* (one slot at a time: the audio keeps the old chain while it is torn) */
        fx_p[FX_GLOBAL][G_SLOT1 + s] = (uint16_t)w[s];
    fx_p[FX_PAR][PAR_A] = (uint16_t)a;
    fx_p[FX_PAR][PAR_B] = (uint16_t)b;
    return 1;
}

/* asymmetric soft clip: the positive side clips a little later than the negative one */
static inline float od_clip(float x)
{
    return mfx_soft(x >= 0.0f ? x * 0.85f : x) * (x >= 0.0f ? 1.1f : 1.0f);
}

static void overdrive(uint32_t frames)
{
    const float k = 1.0f / 1023.0f, hp_c = mfx_lp_coef(120.0f), dc_c = 0.995f, inv = 1.0f / (float)frames;
    float gain_t, tone_t, level_t, on_t, d_gain, d_tone, d_level, d_on;
    uint32_t n, c;
    gain_t = mfx_expo((float)fx_p[FX_OD][OD_DRIVE] * k, 1.5f, 300.0f);
    tone_t = mfx_lp_coef(mfx_expo((float)fx_p[FX_OD][OD_TONE] * k, 600.0f, 8000.0f));
    level_t = (float)fx_p[FX_OD][OD_LEVEL] * k;
    level_t = 0.5f * level_t * level_t;         /* the clipper peaks near full scale: half way is about the guitar's */
    on_t = fx_p[FX_OD][P_ON] ? 1.0f : 0.0f;
    if (!started) { s_gain = gain_t; s_tone = tone_t; s_level = level_t; }
    d_gain = (gain_t - s_gain) * inv;
    d_tone = (tone_t - s_tone) * inv;
    d_level = (level_t - s_level) * inv;
    d_on = (on_t - od_mix) * inv;
    for (c = 0; c <= stereo; c++) {             /* (mono: the left only, copied below; the state in registers) */
        float *b = c ? buf_r : buf_l, g = s_gain, t = s_tone, lv = s_level, m = od_mix;
        float hp = od_hp[c], dx = od_dc_x[c], dy = od_dc_y[c], t1 = od_t1[c], t2 = od_t2[c];
        for (n = 0; n < frames; n++) {
            const float x = b[n];
            float h;
            g += d_gain; t += d_tone; lv += d_level; m += d_on;
            hp += hp_c * (x - hp);
            h = od_clip((x - hp) * g);
            dy = h - dx + dc_c * dy;            /* DC blocker (the asymmetry leaves an offset) */
            dx = h;
            t1 += t * (dy - t1);
            t2 += t * (t1 - t2);
            b[n] = x + m * (t2 * lv - x);
        }
        od_hp[c] = hp; od_dc_x[c] = dx; od_dc_y[c] = dy; od_t1[c] = t1; od_t2[c] = t2;
    }
    s_gain = gain_t; s_tone = tone_t; s_level = level_t; od_mix = on_t;
    if (!stereo)
        for (n = 0; n < frames; n++)
            buf_r[n] = buf_l[n];
}

static void delay(uint32_t frames)
{
    const float k = 1.0f / 1023.0f, inv = 1.0f / (float)frames;
    float time_t, fb_t, wet_t, in_t, tone_t, d_fb, d_wet, d_in, d_tone;
    uint32_t n;
    time_t = (float)fx_p[FX_DLY][DLY_TIME] * k;
    time_t = mfx_clamp((DLY_MIN + (DLY_MAX - DLY_MIN) * time_t * time_t) * MFX_SR, 1.0f, (float)(DLY_LEN - 4u));
    fb_t = 0.9f * (float)fx_p[FX_DLY][DLY_REPEATS] * k;
    wet_t = (float)fx_p[FX_DLY][DLY_MIX] * k;
    in_t = fx_p[FX_DLY][P_ON] ? 1.0f : 0.0f;
    tone_t = mfx_lp_coef(mfx_expo((float)fx_p[FX_DLY][DLY_TONE] * k, 800.0f, 12000.0f));
    if (!started) { s_fb = fb_t; s_wet = wet_t; s_dtone = tone_t; dly_time = time_t; }
    if (in_t == 0.0f && dly_in == 0.0f) {       /* off: once the repeats have died away for a whole line, rest */
        if (dly_idle)
            return;
        if (dly_lp < 1e-6f && dly_lp > -1e-6f) {
            dly_quiet += frames;
            if (dly_quiet >= DLY_LEN) {         /* the line holds nothing audible: clear it and stop */
                dly_clear();
                dly_lp = 0.0f;
                dly_idle = 1;
                return;
            }
        } else
            dly_quiet = 0;
    } else {
        dly_idle = 0;
        dly_quiet = 0;
    }
    d_fb = (fb_t - s_fb) * inv;
    d_wet = (wet_t - s_wet) * inv;
    d_in = (in_t - dly_in) * inv;
    d_tone = (tone_t - s_dtone) * inv;
    for (n = 0; n < frames; n++) {
        float w;
        s_fb += d_fb; s_wet += d_wet; dly_in += d_in; s_dtone += d_tone;
        dly_time += 0.0004f * (time_t - dly_time);
        w = mfx_line_read(&dly, dly_time);
        dly_lp += s_dtone * (w - dly_lp);
        mfx_line_write(&dly, dly_in * (stereo ? 0.5f * (buf_l[n] + buf_r[n]) : buf_l[n]) + s_fb * dly_lp);
        buf_l[n] += s_wet * dly_lp;
        buf_r[n] += s_wet * dly_lp;
    }
    s_fb = fb_t; s_wet = wet_t; dly_in = in_t; s_dtone = tone_t;
}

static inline float db(float v) { return mfx_exp2(v * 0.16609640f); }   /* 10^(v/20) */

/* a mono block (NAM, pitch): runs on the sum of both sides and crossfades in over one block */
static void mono_in(uint32_t frames)
{
    uint32_t n;
    if (!stereo)
        for (n = 0; n < frames; n++)
            mono[n] = buf_l[n];
    else
        for (n = 0; n < frames; n++)
            mono[n] = 0.5f * (buf_l[n] + buf_r[n]);
}

static void mono_out(uint32_t frames, float *mix, float target)
{
    /* at most a quarter of the way a block: switching crossfades over 12 ms */
    const float step = target - *mix > 0.25f ? 0.25f : target - *mix < -0.25f ? -0.25f : target - *mix;
    const float d = step / (float)frames;
    uint32_t n;
    float m = *mix;
    if (!stereo)
        for (n = 0; n < frames; n++) {
            m += d;
            buf_l[n] += m * (mono[n] - buf_l[n]);
            buf_r[n] = buf_l[n];
        }
    else
        for (n = 0; n < frames; n++) {
            m += d;
            buf_l[n] += m * (mono[n] - buf_l[n]);
            buf_r[n] += m * (mono[n] - buf_r[n]);
        }
    *mix = step == target - *mix ? target : *mix + step;
}

static void nam48(float *y, uint32_t n, void *arg)
{
    (void)arg;
    nam_process(y, n, 1.0f, 1.0f);
}
/* its input and output levels, gliding: a step a sample (a scene may move them a long way at once) */
static float nam_in = -1.0f, nam_out;
static void glide(float *x, uint32_t frames, float *g, float to)
{
    const float d = (to - *g) / (float)frames;
    float a = *g;
    uint32_t n;
    for (n = 0; n < frames; n++) {
        a += d;
        x[n] *= a;
    }
    *g = to;
}

static void nam(uint32_t frames)
{
    /* (while a model comes in it stays on, silent: a load does not let the dry signal through for a moment) */
    const float k = 1.0f / 1023.0f, on = fx_p[FX_NAM][P_ON] && (nam_loaded() || nam_loading()) ? 1.0f : 0.0f;
    const uint8_t rate = fx_p[FX_NAM][NAM_RATE48] != 0;
    float in, out;
    uint32_t n;
    if (on == 0.0f && nam_mix == 0.0f) {
        rs_reset();                             /* (the next start resamples from silence) */
        nam_rate = rate;
        nam_idle = 1;
        return;
    }
    if (nam_idle) {                             /* back on: from silence, not from what it heard last time */
        nam_idle = 0;
        nam_restart();
    }
    if (rate != nam_rate) {                     /* a new rate: fade out at the old one, then start over at the new */
        nam_quiet(1);
        if (nam_is_quiet()) {
            nam_quiet(0);
            nam_rate = rate;
            rs_reset();
            nam_restart();
        }
    }
    in = db(-12.0f + 36.0f * (float)fx_p[FX_NAM][NAM_IN] * k);
    out = db(-30.0f + 42.0f * (float)fx_p[FX_NAM][NAM_OUT] * k);
    if (nam_in < 0.0f) { nam_in = in; nam_out = out; }
    mono_in(frames);
    for (n = 0; n < frames && mono[n] < 1e-6f && mono[n] > -1e-6f; n++)
        ;
    nam_still = n < frames ? 0u : nam_still < NAM_STILL ? nam_still + frames : nam_still;
    glide(mono, frames, &nam_in, in);
    if (nam_rate)                               /* a 48 kHz capture: run it at 48 kHz */
        rs_process(mono, frames, nam48, 0);
    else {
        rs_reset();
        nam_process(mono, frames, 1.0f, 1.0f);
    }
    glide(mono, frames, &nam_out, out);
    /* silence in, silence out: the capture's constant output and the rounding of its 16-bit layers, which repeats every
     * sub-block, are a faint whistle at multiples of 344.5 Hz (heard on a pedal). After 0.25 s of silence, longer than
     * the model remembers, the output fades out (12 ms); it comes back in 1.5 ms, which the block's delay covers */
    if (nam_still >= NAM_STILL || nam_open < 1.0f)
        for (n = 0; n < frames; n++) {
            nam_open += nam_still >= NAM_STILL ? -1.0f / 512.0f : 1.0f / 64.0f;
            nam_open = mfx_clamp(nam_open, 0.0f, 1.0f);
            mono[n] *= nam_open;
        }
    mono_out(frames, &nam_mix, on);
}

static void pitch(uint32_t frames)
{
    const float on = fx_p[FX_PITCH][P_ON] ? 1.0f : 0.0f;
    float semis = (float)fx_p[FX_PITCH][PS_SEMI] - 24.0f + ((float)fx_p[FX_PITCH][PS_CENTS] - 100.0f) * 0.01f;
    mono_in(frames);
    if (on == 0.0f && ps_mix == 0.0f) {         /* off: only the line and the detector keep up */
        pitch_feed(mono, frames);
        return;
    }
    pitch_process(mono, frames, mfx_exp2(semis * (1.0f / 12.0f)), (float)fx_p[FX_PITCH][PS_MIX] * (1.0f / 1023.0f));
    mono_out(frames, &ps_mix, on);
}

static void cabinet(uint32_t frames)
{
    /* (a response on its way counts as there: silence, not the bare signal, until it plays) */
    const float on = fx_p[FX_IR][P_ON] && ir_want != IR_NONE ? 1.0f : 0.0f;
    if ((on == 0.0f && ir_mix == 0.0f) || frames != IR_PART) {
        ir_rest();
        return;
    }
    mono_in(frames);
    ir_process(mono, db(-24.0f + 48.0f * (float)fx_p[FX_IR][IR_LEVEL] * (1.0f / 1024.0f)));
    mono_out(frames, &ir_mix, on);
}

void fx_poll(uint32_t now)
{
    static uint32_t last;
    fx_p[FX_NAM][NAM_LOADED] = (uint16_t)nam_loaded();
    if (fx_p[FX_GLOBAL][G_TUNER])
        tuner_detect(now);
    if ((in_chain >> FX_PITCH & 1u) && fx_p[FX_PITCH][P_ON] && now - last >= 20u) {
        last = now;
        pitch_detect();
    }
}

static void reverb(uint32_t frames)
{
    uint32_t size = fx_p[FX_RV][RV_SIZE];
    rv_ctl.decay = fx_p[FX_RV][RV_DECAY];
    rv_ctl.tone = fx_p[FX_RV][RV_TONE];
    rv_ctl.mix = fx_p[FX_RV][RV_MIX];
    rv_ctl.predelay = fx_p[FX_RV][RV_PREDELAY];
    rv_ctl.size = (uint8_t)((size * 9u) >> 10);  /* 0..1023 -> 0..8 */
    rv_ctl.level = 512;                          /* unity */
    rv_ctl.bypass = !fx_p[FX_RV][P_ON];
    if (rv_ctl.bypass && rv_bypassed()) {       /* off and faded out: skip it, and start clean when it comes back */
        rv_off = 1;
        return;
    }
    if (rv_off) {
        rv_clear();
        rv_off = 0;
    }
    if (!stereo) {
        uint32_t n;
        for (n = 0; n < frames; n++) buf_r[n] = buf_l[n];
    }
    rv_process_f(buf_l, buf_r, frames);
    stereo = 1;
}

/* ---- the parallel paths ---- */

static float *ring_l, *ring_r, *pa_l, *pa_r;    /* in the pool: the signal at the split, and path A's result */
static uint32_t ring_w;
static uint8_t wait_a, wait_b;                  /* how far back each path starts, samples */
static float s_ga, s_gb;                        /* the paths' gains, gliding */

static void par_attach(float *mem)
{
    uint32_t n;
    ring_l = mem;
    ring_r = ring_l + PAR_RING;
    pa_l = ring_r + PAR_RING;
    pa_r = pa_l + FRAMES_MAX;
    for (n = 0; n < 2u * PAR_RING; n++) ring_l[n] = 0.0f;
    ring_w = 0;
    wait_a = wait_b = 0;
    s_ga = s_gb = 0.0f;
}

static uint32_t late(uint32_t block)            /* how late a block answers, in samples */
{
    if (!fx_p[block][P_ON])
        return 0;
    if (block == FX_FUZZ || block == FX_TS || block == FX_SAT)
        return FUZZ_LATE;
    if (block == FX_NAM && nam_loaded())
        return nam_rate ? RS_LATE + nam_late() * 147u / 160u : nam_late();
    return 0;
}

/* the signal at the split, from `now` samples back (was: in the block before; a change crossfades), as a path's input */
static void par_take(uint32_t frames, uint32_t was, uint32_t now, uint32_t two_sides)
{
    const uint32_t from = ring_w - frames;
    const float d = 1.0f / (float)frames;
    uint32_t c, n;
    for (c = 0; c <= two_sides; c++) {
        const float *q = c ? ring_r : ring_l;
        float *x = c ? buf_r : buf_l, t = 0.0f;
        if (was == now)
            for (n = 0; n < frames; n++) x[n] = q[(from + n - now) & (PAR_RING - 1u)];
        else
            for (n = 0; n < frames; n++) {
                const float a = q[(from + n - was) & (PAR_RING - 1u)];
                t += d;
                x[n] = a + t * (q[(from + n - now) & (PAR_RING - 1u)] - a);
            }
    }
    if (!two_sides)
        for (n = 0; n < frames; n++) buf_r[n] = buf_l[n];
}

/* the editor's view of a block (fx_view.h): the left side before and after it, until the capture is full */
static uint32_t view_at;
static void grab(int16_t *to, uint32_t frames)
{
    uint32_t n;
    for (n = 0; n < frames && view_at + n < VIEW_N; n++) {
        float v = buf_l[n] * 32767.0f;
        to[view_at + n] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
    }
}

static void run_slots(uint32_t slots, uint32_t frames)
{
    const uint32_t look = view_full ? 0u : view_block;
    uint32_t s;
    for (s = 0; s < FX_SLOTS; s++) {
        uint32_t t0;
        if (!(slots >> s & 1u))
            continue;
        if (look && order[s] == look) grab(view_pre, frames);
        t0 = fx_ticks();
        switch (order[s]) {
        case FX_OD: overdrive(frames); break;
        case FX_DLY: delay(frames); break;
        case FX_RV: reverb(frames); break;
        case FX_NAM: nam(frames); break;
        case FX_PITCH: pitch(frames); break;
        case FX_IR: cabinet(frames); break;
        case 0: continue;                       /* empty */
        default: mfx_block(order[s], buf_l, buf_r, frames, &stereo); break;
        }
        fx_block_ticks[order[s]] += fx_ticks() - t0;
        if (look && order[s] == look) {
            grab(view_post, frames);
            view_at += frames;
            if (view_at >= VIEW_N) { view_at = 0; view_full = 1; }
        }
    }
}

static float par_gain(uint32_t v) { return v ? db(-48.0f + 0.5f * (float)v) : 0.0f; }

/* the slots from the first in a path to the last: A's (and any in neither), B's, and their sum */
static void parallel(uint32_t a, uint32_t b, uint32_t frames)
{
    const uint8_t split = stereo;
    const float inv = 1.0f / (float)frames;
    uint32_t n, s, la = 0, lb = 0, wa, wb, t0 = fx_ticks();
    float ga, gb, da, db_;
    uint8_t sa;

    for (s = 0; s < FX_SLOTS; s++) {
        if (a >> s & 1u) la += late(order[s]);
        if (b >> s & 1u) lb += late(order[s]);
    }
    wa = lb > la ? lb - la : 0u;
    wb = la > lb ? la - lb : 0u;
    if (wa > PAR_RING - FRAMES_MAX) wa = PAR_RING - FRAMES_MAX;
    if (wb > PAR_RING - FRAMES_MAX) wb = PAR_RING - FRAMES_MAX;
    for (n = 0; n < frames; n++) {
        const uint32_t w = ring_w++ & (PAR_RING - 1u);
        ring_l[w] = buf_l[n];
        ring_r[w] = buf_r[n];
    }
    if (wa | wait_a)                            /* (else it is in the buffers already) */
        par_take(frames, wait_a, wa, split);
    fx_block_ticks[FX_PAR] += fx_ticks() - t0;
    run_slots(a, frames);
    t0 = fx_ticks();
    sa = stereo;
    for (n = 0; n < frames; n++) pa_l[n] = buf_l[n];
    if (sa)
        for (n = 0; n < frames; n++) pa_r[n] = buf_r[n];
    stereo = split;
    par_take(frames, wait_b, wb, split);
    wait_a = (uint8_t)wa;
    wait_b = (uint8_t)wb;
    fx_block_ticks[FX_PAR] += fx_ticks() - t0;
    run_slots(b, frames);
    t0 = fx_ticks();

    ga = par_gain(fx_p[FX_PAR][PAR_LEVEL_A]);
    gb = par_gain(fx_p[FX_PAR][PAR_LEVEL_B]);
    if (fx_p[FX_PAR][PAR_INVERT]) gb = -gb;
    da = (ga - s_ga) * inv;
    db_ = (gb - s_gb) * inv;
    if (!(sa | stereo))
        for (n = 0; n < frames; n++) {
            s_ga += da; s_gb += db_;
            buf_l[n] = buf_r[n] = s_ga * pa_l[n] + s_gb * buf_l[n];
        }
    else {
        const float *ar = sa ? pa_r : pa_l;
        for (n = 0; n < frames; n++) {
            s_ga += da; s_gb += db_;
            buf_l[n] = s_ga * pa_l[n] + s_gb * buf_l[n];
            buf_r[n] = s_ga * ar[n] + s_gb * buf_r[n];
        }
        stereo = 1;
    }
    s_ga = ga;
    s_gb = gb;
    fx_block_ticks[FX_PAR] += fx_ticks() - t0;
}

void fx_process(const int32_t *in, int32_t *out, uint32_t frames)
{
    const float to_f = 1.0f / 8388608.0f, k = 1.0f / 1023.0f;
    uint32_t n, s, want[FX_SLOTS], same, bits, used = 0, want_a, want_b;
    float vol_t, d_vol, ord_t, d_ord;

    if (frames > FRAMES_MAX)
        frames = FRAMES_MAX;
    for (n = 0; n < frames; n++)
        buf_l[n] = (float)in[2 * n] * to_f;
    stereo = 0;
    if (fx_p[FX_GLOBAL][G_TUNER])               /* the tuner listens to the input itself */
        tuner_feed(buf_l, frames);
    hum_process(buf_l, frames, fx_p[FX_GLOBAL][G_HUM]);
    for (n = 0; n < frames; n++)
        buf_r[n] = buf_l[n];
    nam_cpu1(fx_p[FX_GLOBAL][G_CPU1] != 0);

    /* the chain order: a change fades the output out over one block, then swaps and fades back in */
    same = 1;
    for (s = 0; s < FX_SLOTS; s++) {
        want[s] = fx_p[FX_GLOBAL][G_SLOT1 + s];
        if (want[s] != order[s])
            same = 0;
        if (want[s]) used |= 1u << s;
    }
    want_a = fx_p[FX_PAR][PAR_A] & used;        /* (an empty slot is in no path, one in both is in A) */
    want_b = fx_p[FX_PAR][PAR_B] & used & ~want_a;
    if (want_a != lane_a || want_b != lane_b)
        same = 0;
    bits = chain_bits(want, want_a | want_b);                    /* (a torn read while it changes, a repeated block, a chain past the
                                                 * pool: keep the old one) */
    same = same || !bits || chain_need(bits) > POOL_BYTES;
    if (!lay.on && !same && (s_order == 0.0f || !started)) {
        lay_begin(bits & ~1u);
        for (s = 0; s < FX_SLOTS; s++)
            lay.slot[s] = (uint8_t)want[s];
        lay.a_ = (uint8_t)want_a;
        lay.b_ = (uint8_t)want_b;
    }
    if (lay.on) {                               /* the swap is on: silence, until its last part is done */
        lay_go();
        if (!lay.on) {
            for (s = 0; s < FX_SLOTS; s++)
                order[s] = lay.slot[s];
            lane_a = lay.a_;
            lane_b = lay.b_;
        }
        s_order = 0.0f;
        for (n = 0; n < 2u * frames; n++) out[n] = 0;
        return;
    }
    ord_t = same ? 1.0f : 0.0f;

    if (!(lane_a | lane_b))
        run_slots((1u << FX_SLOTS) - 1u, frames);
    else {
        uint32_t first = 0, last = FX_SLOTS - 1u, in_it;
        while (!((lane_a | lane_b) >> first & 1u)) first++;
        while (!((lane_a | lane_b) >> last & 1u)) last--;
        in_it = (2u << last) - (1u << first);
        run_slots((1u << first) - 1u, frames);
        parallel(in_it & ~(uint32_t)lane_b, lane_b, frames);
        run_slots(((1u << FX_SLOTS) - 1u) & ~((2u << last) - 1u), frames);
    }
    started = 1;

    /* master volume, mute and the order fade */
    {
        const uint32_t silent = fx_p[FX_GLOBAL][G_MUTE] || fx_p[FX_GLOBAL][G_TUNER];   /* (tuning: silent) */
        vol_t = silent ? 0.0f : (float)fx_p[FX_GLOBAL][G_VOLUME] * k;
        vol_t = fx_p[FX_GLOBAL][G_VOLUME] >= 1015u && !silent ? 1.0f : vol_t * vol_t;
    }
    d_vol = (vol_t - s_vol) / (float)frames;
    if (ord_t - s_order > 0.25f) ord_t = s_order + 0.25f;   /* a new order fades out and in over 12 ms each way */
    if (ord_t - s_order < -0.25f) ord_t = s_order - 0.25f;
    d_ord = (ord_t - s_order) / (float)frames;
    for (n = 0; n < frames; n++) {
        float g, l, r, pk;
        s_vol += d_vol;
        s_order += d_ord;
        g = s_vol * s_order;
        l = buf_l[n] * g;
        r = buf_r[n] * g;
        /* the limiter: never above -0.2 dBFS; a peak over it turns the gain down at once (both sides alike), and
         * the gain comes back up over about 50 ms (no look-ahead: no added latency) */
        pk = l < 0.0f ? -l : l;
        if (r > pk) pk = r;
        else if (-r > pk) pk = -r;
        lim_g += (1.0f - lim_g) * 0.00045f;
        if (pk * lim_g > LIM_CEIL)
            lim_g = LIM_CEIL / pk;
        out[2 * n] = (int32_t)(l * lim_g * 8388607.0f);
        out[2 * n + 1] = (int32_t)(r * lim_g * 8388607.0f);
    }
    s_vol = vol_t;
    s_order = ord_t;
}
