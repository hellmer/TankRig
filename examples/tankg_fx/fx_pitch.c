/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Pitch shifter (see fx_pitch.h).
 *
 * Each head reads the line at a delay d that moves by (1 - ratio) a sample: it falls when shifting up, grows when
 * shifting down. When it leaves its window (length J) it jumps to half a window from the other head; its gain
 * (sin^2 over its window) is zero there, while the other head, mid-window, carries the sound. Without tracking J is
 * fixed (30 ms). With it, half a window is a whole number of periods (J about 45 ms, at least two periods): the two
 * heads then always read the waveform in phase, so the crossfade neither cancels nor beats, which is what makes
 * low notes warble and thin out. The gains are normalized by their sum (the two windows can differ for a moment
 * after the pitch changes).
 *
 * High quality (pitch_hq): one head carries the sound, and only when it runs out of line does another one take over,
 * L samples away, in a 10 ms fade. L is where the signal looks most like itself (pitch_hq_detect, main loop: a
 * normalized autocorrelation; then a search around it, to a fraction of a sample, at the splice), so chords splice
 * too, not only single notes, and most of the time there is nothing to cancel or beat. The fade's gains keep the
 * level whatever the two sides have in common. Reads go through a 16-tap sinc instead of a straight line between two
 * samples. */
#include "fx_pitch.h"
#include "fx_pitch_taps.h"

#define PLEN 4096u                              /* 93 ms; the farthest read is about 92 ms back */
#define TAPS 16u
#define DMIN 64.0f                              /* the nearest a head reads: room for the block's writes */
#define J_FIXED 1323.0f                         /* 30 ms */
#define J_TRACK 1985.0f                         /* 45 ms */
#define J_MAX 2900.0f
#define DEC 4u                                  /* the detector's decimation */
#define DLEN 1024u

/* in the chain's shared memory (pitch_attach): the line, 2^24 = 1.0, its first TAPS samples again after its end (so a
 * filter never wraps), and the filter's taps */
static int32_t *line;
static int16_t *taps;
static uint32_t wpos;
static float d[2] = {DMIN, DMIN + 0.5f * J_FIXED}, J[2] = {J_FIXED, J_FIXED};
static int16_t dec[DLEN] __attribute__((section(".bss.ram2")));                      /* the input at 11 kHz, for the detector */
static float at_env, at_last;                   /* high quality: the input's slope, to find attacks */
static uint8_t hq_on;                           /* the high quality heads are placed */
static volatile uint32_t dec_w;
static float dec_acc;
static uint32_t dec_n;
volatile uint16_t pitch_period;
#define ONE 16777216.0f
const uint32_t pitch_bytes = (PLEN + TAPS) * sizeof(int32_t) + sizeof pitch_taps;

void pitch_attach(float *mem)
{
    uint32_t n;
    line = (int32_t *)mem;
    at_env = at_last = 0.0f;
    hq_on = 0;
    taps = (int16_t *)(line + PLEN + TAPS);
    for (n = 0; n < PLEN + TAPS; n++) line[n] = 0;
    for (n = 0; n < sizeof pitch_taps / 2u; n++) taps[n] = pitch_taps[n / TAPS][n % TAPS];
}

static float next_j(int tracking)                /* the window: twice a whole number of periods when tracking */
{
    uint32_t p = pitch_period;
    float n, j;
    if (!tracking || p == 0u)
        return tracking ? J_TRACK : J_FIXED;
    n = (float)(uint32_t)(0.5f * J_TRACK / (float)p + 0.5f);
    if (n < 1.0f) n = 1.0f;
    j = 2.0f * n * (float)p;
    while (j > J_MAX && n > 1.0f) {
        n -= 1.0f;
        j = 2.0f * n * (float)p;
    }
    return j > J_MAX ? J_MAX : j;
}

static inline float mfx_clamp_p(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

static inline float win(float pos, float len)   /* sin^2(pi pos / len), pos in 0..len: a parabola pair */
{
    float t = pos / len, s;
    if (t <= 0.0f || t >= 1.0f) return 0.0f;
    s = 4.0f * t * (1.0f - t);                  /* close to sin(pi t) */
    return s * s;
}

static inline float tap(float delay)
{
    uint32_t i = (uint32_t)delay;
    float f = delay - (float)i, a, b;
    a = (float)line[(wpos - i) & (PLEN - 1u)];
    b = (float)line[(wpos - i - 1u) & (PLEN - 1u)];
    return (a + f * (b - a)) * (1.0f / ONE);
}

static inline void push(float in)               /* a sample into the line and the detectors' input */
{
    const int32_t v = (int32_t)(mfx_clamp_p(in, -15.0f, 15.0f) * ONE);
    line[wpos] = v;
    if (wpos < TAPS) line[PLEN + wpos] = v;
    dec_acc += in;                              /* 4-sample means, as int16 */
    if (++dec_n == DEC) {
        float m = dec_acc * (32767.0f / (float)DEC);
        m = m > 32767.0f ? 32767.0f : m < -32767.0f ? -32767.0f : m;
        dec[dec_w & (DLEN - 1u)] = (int16_t)m;
        dec_w++;
        dec_acc = 0.0f;
        dec_n = 0;
    }
}

/* off: only keep the line and the detector's input current, so switching on starts from the present */
void pitch_feed(const float *x, uint32_t frames)
{
    uint32_t n;
    hq_on = 0;
    for (n = 0; n < frames; n++) {
        push(x[n]);
        wpos = (wpos + 1u) & (PLEN - 1u);
    }
}

void pitch_process(float *x, uint32_t frames, float ratio, float mix, int tracking)
{
    const float step = 1.0f - ratio;
    uint32_t n, h;
    hq_on = 0;
    for (n = 0; n < frames; n++) {
        float in = x[n], y = 0.0f, gs = 0.0f;
        push(in);
        for (h = 0; h < 2u; h++)
            d[h] += step;
        for (h = 0; h < 2u; h++) {
            float g;
            if (d[h] < DMIN || d[h] > DMIN + J[h]) {   /* out of its window: half a window from the other head */
                J[h] = next_j(tracking);
                d[h] = d[h ^ 1u] + (d[h] < DMIN ? 0.5f : -0.5f) * J[h];
                d[h] = mfx_clamp_p(d[h], DMIN, DMIN + J[h]);
            }
            g = win(d[h] - DMIN, J[h]);
            y += g * tap(d[h]);
            gs += g;
        }
        y = gs > 0.05f ? y / gs : y * 20.0f;
        x[n] = in + mix * (y - in);
        wpos = (wpos + 1u) & (PLEN - 1u);
    }
}

/* ---- high quality ---- */
#define CHUNK 32u                               /* a splice starts at one of these */
#define NEAR (TAPS / 2u + 2u)                   /* the least delay a head reads at */
#define FADE 448u                               /* 10 ms; shorter for large shifts up, which use up the line faster */
#define L_MIN 441u                              /* the splice's jump: 10 to 55 ms, for a bass's low fifths and fourths */
#define L_MAX 2404u
#define Q 20u                                   /* read points: 12 bits of line, 20 of fraction (they wrap by themselves) */
static uint32_t hq_pos[2];                      /* the head that carries the sound, the one taking over */
static float hq_t, hq_dt;                       /* the fade: 0 to 1, and its step per sample; no step: one head */
static float hq_rho;                            /* how alike the two sides are, 0..1 */
static volatile uint16_t hq_jump = 882;         /* from the main loop */

/* n outputs from the read point p on */
struct run { const int16_t *k; const int32_t *line; float *out; uint32_t n, p, step; };
static void read_c(struct run *j)
{
    for (; j->n; j->n--, j->p += j->step) {
        const uint32_t ph = j->p >> (Q - 8u) & 255u, back = ph > 128u;
        const int16_t *k = j->k + (back ? 256u - ph : ph) * TAPS;
        const int32_t *s = j->line + (((j->p >> Q) - (TAPS / 2u - 1u)) & (PLEN - 1u));
        int64_t a = 0;
        uint32_t t;
        for (t = 0; t < TAPS; t++) a += (int64_t)k[back ? TAPS - 1u - t : t] * s[t];
        *j->out++ = (float)(int32_t)(a >> 15) * (1.0f / ONE);
    }
}
#ifndef __PI32V2__
#define pitch_read read_c                       /* (on the pedal: fx_pitch_taps.h, the same in assembly) */
#endif

static float inv_sqrt(float x)                     /* x in 0.. ; three steps from the exponent's guess */
{
    union { float f; uint32_t u; } v = {x};
    float h = 0.5f * x;
    v.u = 0x5F3759DFu - (v.u >> 1);
    v.f *= 1.5f - h * v.f * v.f;
    v.f *= 1.5f - h * v.f * v.f;
    return v.f * (1.5f - h * v.f * v.f);
}

static float wide(int64_t x) { return (float)(int32_t)(x >> 24) * ONE + (float)(int32_t)(x & 0xFFFFFF); }

/* where the other head starts: about a jump from p (further back: +1, nearer: -1), at the best match: 256 samples from
 * p on against those there, every other one, at 9 places. delay: the nearer side's; both start earlier if it is short,
 * to end before the newest sample */
static uint32_t match(uint32_t p, int32_t jump, uint32_t delay)
{
    const uint32_t from = (p >> Q) - (delay < 256u + 16u ? 256u + 16u - delay : 0u);
    const int32_t base = jump;
    int32_t a[128], b[128 + 8], best = 0, i;    /* place i's samples: b[8 - i] on */
    float c[9], top = -1.0f, ea, frac = 0.0f;
    int64_t aa = 0, bb = 0;
    uint32_t n;
    for (n = 0; n < 128u + 8u; n++) {
        b[n] = line[(from - (uint32_t)base - 8u + 2u * n) & (PLEN - 1u)] >> 8;
        if (n >= 8u) bb += (int64_t)b[n] * b[n];
        if (n < 128u) {
            a[n] = line[(from + 2u * n) & (PLEN - 1u)] >> 8;
            aa += (int64_t)a[n] * a[n];
        }
    }
    ea = inv_sqrt(wide(aa) + 1.0f);
    for (i = 0; i < 9; i++) {
        const int32_t *bi = b + 8 - i;
        int64_t ab = 0;
        for (n = 0; n < 128u; n++) ab += (int64_t)a[n] * bi[n];
        if (i) bb += (int64_t)bi[0] * bi[0] - (int64_t)bi[128] * bi[128];
        c[i] = wide(ab) * ea * inv_sqrt(wide(bb) + 1.0f);
        if (c[i] > top) { top = c[i]; best = i; }
    }
    if (best > 0 && best < 8) {                 /* between places: a parabola's top */
        const float l = c[best - 1], r = c[best + 1], den = l - 2.0f * top + r;
        if (den < -1e-6f) frac = 0.5f * (l - r) / den;
    }
    hq_rho = top < 0.0f ? 0.0f : top > 1.0f ? 1.0f : top;
    return p - ((uint32_t)(base + 2 * (best - 4)) << Q) - (uint32_t)(int32_t)(2.0f * frac * (float)(1u << Q));
}

/* A note's attack. Upwards each stretch of input is read more than once, and an attack read twice is heard twice. So
 * when one comes in, the head first goes back far enough to read past it and still have a
 * whole jump behind it when the line runs out; and no jump goes back over it, if there is any other. */
#define ATTACK 120u                             /* 2.7 ms: the attack itself, not to be read again */
#define FADE_NEAR 64u                           /* the fade when a longer one would have to jump over the attack */
#define ROOM 1190.0f                            /* a low E's period and its attack */
static uint32_t at_age = 1u << 20;              /* samples since the last attack came in */
static volatile uint32_t at_dec;                /* where, in the detector's samples */
static uint8_t at_new;
#define END 0.9999f                             /* a fade is over (a sum of steps may stop just short of 1) */

static void attack_find(const float *x, uint32_t n)     /* a chunk of input: does a note start? */
{
    float e = 0.0f;
    uint32_t i;
    for (i = 0; i < n; i++) {                   /* (the slope: plucks are bright) */
        const float s = x[i] - at_last;
        e += s < 0.0f ? -s : s;
        at_last = x[i];
    }
    at_age += n;
    if (e > 2.0f * at_env + 0.02f && at_age > 2646u) {      /* (60 ms) */
        at_age = n + 8u;
        at_dec = dec_w - at_age / DEC;
        at_new = 1;
    }
    at_env = e > at_env ? e : at_env * 0.988f;  /* down by half in 42 ms: more than a low E's period */
}

static void splice(int32_t jump, uint32_t delay, uint32_t len)
{
    hq_pos[1] = match(hq_pos[0], jump, delay);
    hq_t = 0.0f;
    hq_dt = 1.0f / (float)len;
}

void pitch_hq(float *x, uint32_t frames, float ratio, float mix)
{
    const uint32_t step = (uint32_t)(ratio * (float)(1u << Q) + 0.5f);
    const float over = ratio > 1.0f ? ratio - 1.0f : 0.0f;
    uint32_t n, i, now, len = FADE;
    float y[2][CHUNK];
    int32_t jump = hq_jump;
    /* upwards the fade itself uses up the line: jumps long enough (whole ones: still in step), and the fade to fit */
    while ((float)jump < 320.0f * over) jump += hq_jump;
    while (len > CHUNK && ((float)(len + 2u * CHUNK) * over > (float)jump ||
                           (float)(len + CHUNK) * over + (float)jump > (float)(PLEN - 440u))) len -= CHUNK;
    if (!hq_on) {
        hq_on = 1;
        hq_pos[0] = (wpos - 600u) << Q;
        hq_dt = 0.0f;
    }
    now = wpos;
    for (n = 0; n < frames; n++) {              /* the whole block in: a read may be up to its end */
        push(x[n]);
        wpos = (wpos + 1u) & (PLEN - 1u);
    }
    for (n = 0; n < frames; n += CHUNK) {
        const uint32_t nf = frames - n < CHUNK ? frames - n : CHUNK;
        struct run j = {taps, line, y[0], nf, hq_pos[0], step};
        const uint32_t d = (now - (hq_pos[0] >> Q)) & (PLEN - 1u);          /* the delay */
        attack_find(x + n, nf);
        now += nf;
        if (at_new && step > 1u << Q) {
            const uint32_t da = d + nf;                                     /* (from the newest sample now) */
            const float left = da > at_age ? (float)(da - at_age) / ratio : 0.0f;   /* until it reads the attack */
            if (hq_dt != 0.0f) {                /* in a fade: over before that */
                if ((1.0f - hq_t) > hq_dt * left)
                    hq_dt = (1.0f - hq_t) / (left > (float)CHUNK ? left : (float)CHUNK);
            } else {
                float want = ROOM * over + ratio * (float)(NEAR + FADE_NEAR + CHUNK);
                int32_t back = 0;
                if (want > 2000.0f) want = 2000.0f;
                /* (no further than needed, in step or not: that would make the attack late, and it hides the splice) */
                if ((float)da < want) back = (int32_t)want - (int32_t)da;
                if (back && da + (uint32_t)back < PLEN - 440u)
                    splice(back, d, left < (float)CHUNK ? CHUNK : left > (float)FADE ? FADE : (uint32_t)left);
                at_new = 0;
            }
        } else if (hq_dt == 0.0f) {
            uint32_t l = len;
            int32_t go = jump;
            if (step > 1u << Q) {
                /* read since the attack, if a jump would go back over it */
                const int32_t since = (int32_t)(at_age - nf) - (int32_t)d;
                const int32_t over_it = since > 0 && since < jump + (int32_t)ATTACK;
                if (over_it && l > FADE_NEAR) l = FADE_NEAR;
                if (d <= NEAR + (uint32_t)((float)(l + 2u * CHUNK) * over)) {
                    if (over_it && since > (int32_t)(ATTACK + 200u)) {
                        go = hq_jump;
                        if (go > since - (int32_t)ATTACK) go = since - (int32_t)ATTACK;
                        while (l > CHUNK && (float)(l + 2u * CHUNK) * over > (float)go) l -= CHUNK;
                    }
                    while (l > CHUNK && NEAR + (uint32_t)((float)l * over) > d) l -= CHUNK;     /* (what is left of the line) */
                    splice(go, d, l);
                }
            } else if (step < 1u << Q && d >= NEAR + 10u + (uint32_t)jump)
                splice(-jump, d - (uint32_t)jump, l);
        }
        pitch_read(&j);
        hq_pos[0] = j.p;
        if (hq_dt != 0.0f) {
            struct run k = {taps, line, y[1], nf, hq_pos[1], step};
            pitch_read(&k);
            hq_pos[1] = k.p;
            for (i = 0; i < nf && hq_t < END; i++, hq_t += hq_dt) {
                const float t = hq_t, b = t * t * (3.0f - 2.0f * t), a = 1.0f - b;
                const float u = 2.0f * a * b * (1.0f - hq_rho);     /* the sum's power is 1 - u: / sqrt(1 - u) */
                y[0][i] = (a * y[0][i] + b * y[1][i]) * (1.0f + u * (0.5f + u * (0.375f + u * 0.42f)));
            }
            for (; i < nf; i++) y[0][i] = y[1][i];
            if (hq_t >= END) {
                hq_pos[0] = hq_pos[1];
                hq_dt = 0.0f;
            }
        }
        for (i = 0; i < nf; i++) x[n + i] += mix * (y[0][i] - x[n + i]);
    }
}

/* the main loop: the jump. The normalized autocorrelation of the last 23 ms at 11 kHz, for jumps of 10 to 55 ms; of
 * those nearly as good as the best, the shortest (the least delay) */
void pitch_hq_detect(void)
{
    enum { W = 256, A = L_MIN / DEC, B = L_MAX / DEC };
    static int16_t s[W + B] __attribute__((section(".bss.ram3")));
    uint32_t i, t, sh = 0, best = 0, since;
    const uint32_t end = dec_w;
    int64_t aa = 0, top = 0, top_b = 1;
    for (i = 0; i < W + B; i++)
        s[i] = dec[(end - (W + B) + i) & (DLEN - 1u)];
    for (i = 0; i < W; i += 2) aa += (int32_t)s[B + i] * s[B + i];
    if (aa < (int64_t)W / 2 * 400) return;      /* silence (about -64 dBFS): as it was */
    while (aa >> sh >= 1 << 14) sh++;
    since = end - at_dec;                       /* only what came after the last attack, once it says something */
    for (t = A; t <= B; t++) {                  /* the largest ab^2 / bb, compared without dividing */
        const int16_t *a = s + B, *b = s + B - t;
        int64_t ab = 0, bb = 0;
        uint32_t from = 0;
        int64_t ea = aa;
        if (since >= A + 48u && since < W + B) {
            if (t + 48u > since) break;
            if (t + W > since) from = (t + W - since + 1u) & ~1u;
        }
        for (i = 0; i < from; i += 2) ea -= (int32_t)a[i] * a[i];
        for (i = from; i < W; i += 2) {
            ab += (int32_t)a[i] * b[i];
            bb += (int32_t)b[i] * b[i];
        }
        ea = (ea >> sh) + 1;                    /* (the shorter window's own energy) */
        ab >>= sh;
        bb = (bb >> sh) + 1;
        if (ab <= 0 || ab >= 1 << 17 || bb >= 1 << 19) continue;
        ab = (ab * ab >> 3) * (int32_t)(2048u - (t - A)) >> 6;  /* (a little less for the longer ones) */
        bb = (bb * ea >> 13) + 1;
        if (ab * top_b > top * bb) { top = ab; top_b = bb; best = t; }
    }
    if (best) hq_jump = (uint16_t)(best * DEC);
}

/* YIN on the last 300 + 276 decimated samples: lags 10..276 (1100 Hz down to 40 Hz). Integer, main loop. */
#define YW 300u
#define LAG_MIN 10u
#define LAG_MAX 276u
void pitch_detect(void)
{
    static int16_t s[YW + LAG_MAX] __attribute__((section(".bss.ram3")));
    uint32_t end = dec_w, i, t, best = 0;
    uint64_t cum = 0;
    int64_t energy = 0;
    for (i = 0; i < YW + LAG_MAX; i++)
        s[i] = dec[(end - (YW + LAG_MAX) + i) & (DLEN - 1u)];
    for (i = 0; i < YW; i++)
        energy += (int32_t)(s[i] >> 5) * (s[i] >> 5);
    if (energy < (int64_t)YW * 4) {             /* silence (below about -50 dBFS): keep the last period */
        return;
    }
    for (t = 1; t <= LAG_MAX; t++) {
        uint32_t acc = 0;
        for (i = 0; i < YW; i++) {
            int32_t e = (s[i] >> 5) - (s[i + t] >> 5);
            acc += (uint32_t)(e * e);
        }
        cum += acc;
        /* cumulative mean normalized difference below 0.15: acc * t < 0.15 * cum */
        if (t >= LAG_MIN && (uint64_t)acc * t * 20u < cum * 3u) {
            /* walk on to the bottom of this dip */
            while (t < LAG_MAX) {
                uint32_t a2 = 0;
                for (i = 0; i < YW; i++) {
                    int32_t e = (s[i] >> 5) - (s[i + t + 1u] >> 5);
                    a2 += (uint32_t)(e * e);
                }
                if (a2 >= acc) break;
                acc = a2;
                t++;
            }
            best = t;
            break;
        }
    }
    if (best)
        pitch_period = (uint16_t)(best * DEC);
}
