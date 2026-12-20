/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The Tank-G effects chain (see fx_chain.h).
 *
 * Overdrive: a 120 Hz high-pass ahead of the clipper (keeps the low end from turning to mud), gain 1.5x to
 * 300x, a soft clipper with a little asymmetry (even harmonics, as a diode pair that does not quite match),
 * a DC blocker, then a two-pole low-pass tone control (600 Hz to 8 kHz) and the level.
 * Delay: one 16-bit line of up to 1.2 s; the repeats darken (a 4.5 kHz low-pass in the loop). Turning the time
 * glides it, so the repeats bend instead of clicking. Switched off, it stops taking input and the repeats
 * already in it fade out (trails).
 * Switching the overdrive or the master mute crossfades over one block (about 1.5 ms): no clicks. */
#include "fx_chain.h"
#include "fx_dsp.h"
#include "fx_reverb.h"

#define DLY_LEN 52992u                          /* 1.2 s at 44.1 kHz */
#define DLY_MIN 0.04f                           /* seconds */
#define DLY_MAX 1.18f

struct fx_controls fx_ctl = {400, 600, 600, 400, 400, 400, 1023, 0, 0, 0, 0};

static int16_t dly_mem[DLY_LEN];
static struct mfx_line dly = {dly_mem, DLY_LEN, 0};
static float dly_time, dly_lp, dly_in;          /* dly_in: the input gain, glides 0 <-> 1 with the switch */
static float od_hp, od_dc_x, od_dc_y, od_t1, od_t2, od_mix;
static float s_gain, s_level, s_vol, s_tone, s_fb, s_wet;

void fx_init(void)
{
    rv_init();
    dly_time = DLY_MIN * MFX_SR;
}

/* asymmetric soft clip: the positive side clips a little later than the negative one */
static inline float od_clip(float x)
{
    return mfx_soft(x >= 0.0f ? x * 0.85f : x) * (x >= 0.0f ? 1.1f : 1.0f);
}

void fx_process(const int32_t *in, int32_t *out, uint32_t frames)
{
    const float to_f = 1.0f / 8388608.0f, k = 1.0f / 1023.0f;
    const float hp_c = mfx_lp_coef(120.0f), dc_c = 0.995f, dly_lp_c = mfx_lp_coef(4500.0f);
    float gain_t, level_t, vol_t, tone_t, fb_t, wet_t, time_t, on_t, in_t;
    float d_gain, d_level, d_vol, d_tone, d_fb, d_wet, d_on, d_in, inv = 1.0f / (float)frames;
    uint32_t n;

    /* targets, once per block */
    gain_t = mfx_expo((float)fx_ctl.drive * k, 1.5f, 300.0f);
    tone_t = mfx_lp_coef(mfx_expo((float)fx_ctl.tone * k, 600.0f, 8000.0f));
    level_t = (float)fx_ctl.od_level * k;
    level_t = 0.5f * level_t * level_t;         /* the clipper peaks near full scale: half way is about the guitar's level */
    on_t = fx_ctl.od_on ? 1.0f : 0.0f;
    time_t = (float)fx_ctl.time * k;
    time_t = mfx_clamp((DLY_MIN + (DLY_MAX - DLY_MIN) * time_t * time_t) * MFX_SR, 1.0f, (float)(DLY_LEN - 4u));
    fb_t = 0.9f * (float)fx_ctl.feedback * k;
    wet_t = (float)fx_ctl.dly_mix * k;
    in_t = fx_ctl.dly_on ? 1.0f : 0.0f;
    vol_t = fx_ctl.mute ? 0.0f : (float)fx_ctl.volume * k;
    vol_t = fx_ctl.volume >= 1015u && !fx_ctl.mute ? 1.0f : vol_t * vol_t;
    if (s_gain == 0.0f) {                       /* first block: start at the targets */
        s_gain = gain_t; s_tone = tone_t; s_level = level_t; s_fb = fb_t; s_wet = wet_t;
        dly_time = time_t;
    }
    d_gain = (gain_t - s_gain) * inv;
    d_tone = (tone_t - s_tone) * inv;
    d_level = (level_t - s_level) * inv;
    d_on = (on_t - od_mix) * inv;
    d_fb = (fb_t - s_fb) * inv;
    d_wet = (wet_t - s_wet) * inv;
    d_in = (in_t - dly_in) * inv;
    d_vol = (vol_t - s_vol) * inv;

    for (n = 0; n < frames; n++) {
        float x = (float)in[2 * n] * to_f, y, h, w;

        /* overdrive */
        s_gain += d_gain; s_tone += d_tone; s_level += d_level; od_mix += d_on;
        od_hp += hp_c * (x - od_hp);
        h = od_clip((x - od_hp) * s_gain);
        od_dc_y = h - od_dc_x + dc_c * od_dc_y;  /* DC blocker (the asymmetry leaves an offset) */
        od_dc_x = h;
        od_t1 += s_tone * (od_dc_y - od_t1);
        od_t2 += s_tone * (od_t1 - od_t2);
        y = x + od_mix * (od_t2 * s_level - x);

        /* delay */
        s_fb += d_fb; s_wet += d_wet; dly_in += d_in;
        dly_time += 0.0004f * (time_t - dly_time);
        w = mfx_line_read(&dly, dly_time);
        dly_lp += dly_lp_c * (w - dly_lp);
        mfx_line_write(&dly, dly_in * y + s_fb * dly_lp);
        y += s_wet * dly_lp;

        y = mfx_clamp(y, -0.999f, 0.999f) * 8388607.0f;
        out[2 * n] = out[2 * n + 1] = (int32_t)y;
    }
    s_gain = gain_t; s_tone = tone_t; s_level = level_t; od_mix = on_t;
    s_fb = fb_t; s_wet = wet_t; dly_in = in_t;

    /* reverb (it has its own bypass crossfade, rv_ctl.bypass) */
    rv_ctl.bypass = !fx_ctl.rv_on;
    rv_process(out, out, frames, 1);

    /* master volume and mute */
    for (n = 0; n < frames; n++) {
        float v;
        s_vol += d_vol;
        v = (float)out[2 * n] * s_vol;
        out[2 * n] = (int32_t)v;
        v = (float)out[2 * n + 1] * s_vol;
        out[2 * n + 1] = (int32_t)v;
    }
    s_vol = vol_t;
}
