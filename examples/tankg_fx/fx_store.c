/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Presets, NAM models and IRs in flash (see fx_store.h). */
#include "fx_store.h"
#include "fx_chain.h"
#include "fx_nam.h"
#include "fx_ir.h"
#include "fx_switch.h"
#include "fx_scene.h"
#include "fx_knob.h"

#define SECTOR 0x1000u
#define USABLE 0xF00u                           /* the last 256 bytes of a sector stay erased */
#define PAGE 256u
#define MODEL_AT(k) (ST_LO + (k) * 2u * SECTOR)
#define LOG_AT (ST_LO + ST_MODELS * 2u * SECTOR)
#define IR_AT(k) (ST_IR_LO + (k) * 4u * SECTOR)
#define PRESET_AT(p) (LOG_AT + SECTOR + (p) * SECTOR)
#define M_HDR 32u
#define M_STREAM (M_HDR + NAM_WEIGHTS * 4u)     /* 7516 bytes: 30 pages, 15 to a sector */
#define M_PAGES ((M_STREAM + PAGE - 1u) / PAGE)
/* a preset (TGPD, the thirteenth; TGP1/TGP2, with five slots and five blocks, were never released): 0 magic, 4 CRC-32 of 8.., 8 name,
 * 24 model, 25 the 8 slots, 33 the IR + 1 (0: none, as in presets from before them), 40 the parameters of the 13 blocks (1..5, 9..16; 9 the parallel paths, erased (0xFFFF) in
 * presets from before them; 10 the cabinet, erased likewise; 12 holds block 22, erased or a phaser until TGP8; 13 block 23, erased or a tremolo until TGPC; 11, 14 and 15 unused now) [13][6] u16, 196 the footswitches' 12
 * actions u16, 220 the parameters of blocks 17 and 18 [2][6] u16, 244 those of block 21 (erased until TGP7), 256 those of blocks 19 (unused
 * since TGP6) and 20, 280 the equaliser's 12 u16, 304 how many scenes, (erased to 308), 308 the scenes after the first,
 * room for three, SCENE_N u16 each (fx_scene.h; the first is the parameters above); then the first scene's fixed cuts of the resonance remover, [13] u16 (its parameters 6..18); then what the knobs 2..15 do,
 * [14] u16 (fx_knob.h); four pages. TGP3 ends at 220, TGP4 at 244, TGP5 at 280 (its
 * equaliser had three bands) and TGP6 at 304 (one scene); TGP7 has no compressor, TGP8 no Tube
 * Screamer and TGP9 no fixed cuts, and their scenes are SCENE_N7, SCENE_N8 and SCENE_N9 long: the
 * blocks they do not hold come in off, and the cuts at none.
 * TGPA has one width for the four cuts and no highs given back: 9 values, scenes SCENE_N10 long. TGPB ends
 * before the knobs: they do nothing. TGPC has no saturation, which comes in off; its scenes, and TGPB's, are SCENE_N12 long. */
#define P_SLOTS 25u
#define P_IR 33u
#define P_PARAMS 40u
#define P_PER 6u                                /* parameters kept per block (the equaliser, the resonance remover and the saturation have more) */
#define P_NBLK 13u
#define P_SW (P_PARAMS + P_NBLK * P_PER * 2u)
#define P_V3 (P_SW + 24u)
#define P_V4 (P_V3 + 2u * P_PER * 2u)
#define P_V5 PAGE
#define P_V6 (P_V5 + 2u * P_PER * 2u)
#define P_SCENES (P_V6 + EQ_N * 2u)             /* (TGP6 ends here) */
#define P_SCENE(s) (P_SCENES + 4u + ((s) - 1u) * SCENE_N * 2u)
#define P_V7 (P_SCENES + 4u + (SCENES - 1u) * SCENE_N7 * 2u)
#define P_V8 (P_SCENES + 4u + (SCENES - 1u) * SCENE_N8 * 2u)
#define P_V9 (P_SCENES + 4u + (SCENES - 1u) * SCENE_N9 * 2u)
#define P_CUTS10 (P_SCENES + 4u + (SCENES - 1u) * SCENE_N10 * 2u)
#define P_V10 (P_CUTS10 + 9u * 2u)
#define P_CUTS12 (P_SCENES + 4u + (SCENES - 1u) * SCENE_N12 * 2u)
#define P_V11 (P_CUTS12 + (DR_N - M_N) * 2u)
#define P_V12 (P_V11 + KNOBS * 2u)
#define P_CUTS13 (P_SCENES + 4u + (SCENES - 1u) * SCENE_N13 * 2u)
#define P_KNOBS13 (P_CUTS13 + (DR_N - M_N) * 2u)
#define P_V13 (P_KNOBS13 + KNOBS * 2u)
#define P_CUTS P_SCENE(SCENES)
#define P_KNOBS (P_CUTS + (DR_N - M_N) * 2u)
#define P_RANGE (P_KNOBS + KNOBS * 2u)            /* the saturation's */
#define P_BYTES (P_RANGE + (SAT_N - P_PER) * 2u)
#define P_PAGES ((P_BYTES + PAGE - 1u) / PAGE)
#define LOG_ENTRY 8u
#define CHUNK 64u
#define M_CHUNK PAGE                            /* a capture's load: 30 reads, one after each audio block (90 ms) */
#define QLEN 4u
#define MAX_STEPS 4000u                         /* one erase or program: far more than any part takes */

typedef char st_check_layout[(PRESET_AT(ST_PRESETS) <= ST_HI && M_PAGES <= 2u * USABLE / PAGE && P_V4 + P_PER * 2u <= PAGE && M_N <= P_PER && TS_N <= P_PER && SAT_N - P_PER == 2u && P_PAGES <= USABLE / PAGE &&
                              P_SLOTS + FX_SLOTS <= P_IR && FS_SWITCHES * FG_N * 2u == 24u) ? 1 : -1];
/* where a block's parameter p is in a preset (blocks 1..5, then 9..16, after the footswitches 17..18, then on the
 * second page 19..20; 21 at the end of the first; 22 where 12 was, 23 where 13 was) */
static uint32_t p_off(uint32_t blk, uint32_t p)
{
    if (blk == FX_COMP)
        return P_V4 + p * 2u;
    if (blk == FX_DERESO && p >= M_N)
        return P_CUTS + (p - M_N) * 2u;
    if (blk == FX_SAT && p >= P_PER)
        return P_RANGE + (p - P_PER) * 2u;
    if (blk == FX_TS || blk == FX_SAT)
        blk -= 10u;
    return (blk <= FX_PITCH ? P_PARAMS + (blk - 1u) * P_PER * 2u : blk <= FX_LOFI ?
            P_PARAMS + (blk - 9u + FX_PITCH) * P_PER * 2u : blk <= FX_FUZZ ?
            P_V3 + (blk - FX_GATE) * P_PER * 2u : blk == FX_EQ ? P_V6 : P_V5 + (blk - FX_EQ) * P_PER * 2u) + p * 2u;
}

/* how many of a block's parameters a preset keeps */
static uint32_t kept(uint32_t blk) { return blk == FX_EQ ? EQ_N : blk == FX_DERESO ? DR_N : blk == FX_SAT ? SAT_N : P_PER; }

enum { J_SAVE_MODEL = 1, J_DEL_MODEL, J_LOAD_MODEL, J_SAVE_PRESET, J_DEL_PRESET, J_LOAD_PRESET, J_LOG, J_CFG,
       J_PUT, J_DEL_IR, J_LOAD_IR };
#define CFG_REC 64u
#define CFG_LIGHT 40u                           /* the lights' settings in it, and their CRC */
#define CFG_LCRC 60u
struct job {
    uint8_t kind, arg, use_params;
    char name[ST_NAME];
};

static struct { uint8_t used; char name[ST_NAME]; } dir_m[ST_MODELS], dir_p[ST_PRESETS], dir_i[ST_IRS];
static char name_buf[ST_NAME];
static uint8_t name_len, target = ST_NONE;
static uint32_t log_pos;
static struct job q[QLEN];
static uint8_t q_n;
static struct {                                 /* the job running: q[0] */
    uint32_t idx, steps, crc, word, have;
    uint8_t started, in_op;
} run;
static uint8_t page[P_PAGES * PAGE];            /* (a preset; the rest takes two. RAM: the flash is written from it) */
static uint8_t light_blob[ST_LIGHT], light_have;
static uint8_t cfg_blob[ST_CFG_MAX], cfg_len, cfg_queued, cfg_sector;
static uint32_t cfg_pos, cfg_seq;
uint8_t st_cfg_flags;
static void job_done(int ok);
static int op(uint32_t kind, uint32_t off, const uint8_t *src, uint32_t n, int *ok);

uint32_t st_dir_dirty;
uint8_t st_ir_dirty, st_ir_ask;
uint8_t st_cur_preset = ST_NONE, st_cur_model = ST_NONE, st_cur_ir = ST_NONE, st_cur_dirty, st_result, st_applied;

/* ---- small helpers ---- */

static uint32_t crc32_byte(uint32_t c, uint32_t b)
{
    uint32_t i;
    c ^= b;
    for (i = 0; i < 8u; i++)
        c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    return c;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void bytes_set(uint8_t *p, uint32_t v, uint32_t n) { while (n--) *p++ = (uint8_t)v; }
static void bytes_cpy(void *d, const void *s, uint32_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; }

static int is_magic(const uint8_t *p, char c3) { return p[0] == 'T' && p[1] == 'G' && p[2] == (uint8_t)c3 && p[3] == '1'; }
static uint32_t preset_version(const uint8_t *p)
{
    if (p[0] != 'T' || p[1] != 'G' || p[2] != 'P')
        return 0;
    return p[3] == 'E' ? 14u : p[3] == 'D' ? 13u : p[3] == 'C' ? 12u : p[3] == 'B' ? 11u : p[3] == 'A' ? 10u : p[3] >= '3' && p[3] <= '9' ? (uint32_t)(p[3] - '0') : 0u;
}

/* the model stream's byte s, as it goes to flash: header, then the weights little-endian */
static uint32_t stream_off(uint32_t k, uint32_t s) { return MODEL_AT(k) + (s / USABLE) * SECTOR + s % USABLE; }

/* ---- the directory ---- */

int st_entry(uint32_t id, char *name)
{
    const char *src;
    uint32_t used;
    if (id < ST_PRESETS) { used = dir_p[id].used; src = dir_p[id].name; }
    else if (id >= 64u && id < 64u + ST_MODELS) { used = dir_m[id - 64u].used; src = dir_m[id - 64u].name; }
    else if (id >= 96u && id < 96u + ST_IRS) { used = dir_i[id - 96u].used; src = dir_i[id - 96u].name; }
    else return 0;
    bytes_cpy(name, src, ST_NAME);
    return (int)used;
}

static void dir_set(int model, uint32_t i, int used, const char *name)
{
    char *dst = model ? dir_m[i].name : dir_p[i].name;
    if (model) dir_m[i].used = (uint8_t)used; else dir_p[i].used = (uint8_t)used;
    if (used) bytes_cpy(dst, name, ST_NAME); else bytes_set((uint8_t *)dst, 0, ST_NAME);
    st_dir_dirty |= 1u << (model ? 16u + i : i);
}

static void dir_ir(uint32_t k, int used, const char *name)
{
    dir_i[k].used = (uint8_t)used;
    if (used) bytes_cpy(dir_i[k].name, name, ST_NAME); else bytes_set((uint8_t *)dir_i[k].name, 0, ST_NAME);
    st_ir_dirty |= (uint8_t)(1u << k);
}

static uint32_t preset_len(const uint8_t *b)
{
    const uint32_t v = preset_version(b);
    return v == 3u ? P_V3 : v == 4u ? P_V4 : v == 5u ? P_V6 : v == 6u ? P_SCENES : v == 7u ? P_V7 : v == 8u ? P_V8 : v == 9u ? P_V9 : v == 10u ? P_V10 : v == 11u ? P_V11 : v == 12u ? P_V12 : v == 13u ? P_V13 : P_BYTES;
}
static int preset_valid(const uint8_t *b)
{
    uint32_t c = 0xFFFFFFFFu, i;
    if (!preset_version(b))
        return 0;
    for (i = 8; i < preset_len(b); i++)
        c = crc32_byte(c, b[i]);
    return ~c == rd32(b + 4);
}

/* a preset into the chain (the main loop's fx_set, as the editor would); 1: the model it wants, if any, differs */
static void preset_apply(const uint8_t *b)
{
    uint32_t blk, p, ver = preset_version(b);
    uint16_t a[FS_SWITCHES * FG_N], par[PAR_N];
    uint8_t slots[FX_SLOTS];
    for (p = 0; p < FX_SLOTS; p++)              /* (a block taken out of the firmware since: an empty slot) */
        slots[p] = FX_IS_BLOCK(b[P_SLOTS + p]) ? b[P_SLOTS + p] : 0u;
    for (p = 0; p < PAR_N; p++) {               /* the parallel paths (until TGP6 this was the chorus; then, erased) */
        const uint8_t *v = b + p_off(FX_PAR, p);
        par[p] = (uint16_t)(v[0] | v[1] << 8);
        if (ver < 6u || par[p] > fx_pmax[FX_PAR][p])
            par[p] = p == PAR_LEVEL_A || p == PAR_LEVEL_B ? PAR_LEVEL : 0u;
        if (p > PAR_B) fx_set(FX_PAR, p, par[p]);
    }
    fx_set_chain(slots, par[PAR_A], par[PAR_B]);    /* (all at once: a chain that fits may pass through one that does not) */
    for (blk = FX_OD; blk < FX_BLOCKS; blk++) {
        if (!FX_IS_BLOCK(blk))
            continue;
        for (p = 0; p < fx_nparams[blk] && p < kept(blk); p++) {
            const uint8_t *v = b + p_off(blk, p);
            if (blk == FX_NAM && p == NAM_LOADED)
                continue;
            if (blk == FX_IR && (ver < 6u || (v[0] & v[1]) == 0xFFu)) {   /* (from before the cabinet: off) */
                if (p == P_ON) fx_set(blk, p, 0);
                continue;
            }
            if ((ver == 3u && blk >= FX_GATE) || (ver == 4u && blk >= FX_EQ) || (ver == 5u && blk == FX_EQ) || (ver < 8u && blk == FX_COMP) || (ver < 9u && blk == FX_TS) || (ver < 13u && blk == FX_SAT)) {   /* (not in it: off) */
                if (p == P_ON) fx_set(blk, p, 0);
                continue;
            }
            if (ver < 10u && blk == FX_DERESO && p >= M_N) {    /* (from before the fixed cuts: none) */
                fx_set(blk, p, p == DR_BRIGHT || (p < DR_Q && (p - M_N) & 1u) ? 0u : fx_p[blk][p]);
                continue;
            }
            if (ver == 10u && blk == FX_DERESO && p >= M_N) {   /* (its one width, for each; no highs) */
                v = b + P_CUTS10 + ((p > DR_Q ? DR_Q : p) - M_N) * 2u;
                fx_set(blk, p, p == DR_BRIGHT ? 0u : v[0] | (uint32_t)v[1] << 8);
                continue;
            }
            if (ver < 14u && blk == FX_SAT && p >= P_PER) {     /* (from before its range: all of it) */
                fx_set(blk, p, p == SAT_TO ? fx_pmax[blk][p] : 0u);
                continue;
            }
            if (ver < 14u && blk == FX_DERESO && p >= M_N)     /* (the scenes were shorter) */
                v -= P_CUTS - (ver == 13u ? P_CUTS13 : P_CUTS12);
            fx_set(blk, p, v[0] | (uint32_t)v[1] << 8);
        }
    }
    for (p = 0; p < FS_SWITCHES * FG_N; p++)   /* its footswitches (those that change presets stay as they are) */
        a[p] = (uint16_t)(b[P_SW + 2u * p] | b[P_SW + 2u * p + 1u] << 8);
    fs_preset_apply(a);
    kn_preset_apply(ver >= 14u ? b + P_KNOBS : ver == 13u ? b + P_KNOBS13 : ver == 12u ? b + P_V11 : 0);
    scene_load(b + P_SCENE(1), ver >= 7u ? b[P_SCENES] : 1u, ver >= 14u ? SCENE_N : ver == 13u ? SCENE_N13 : ver >= 11u ? SCENE_N12 : ver == 10u ? SCENE_N10 : ver == 9u ? SCENE_N9 : ver == 8u ? SCENE_N8 : SCENE_N7);
    if (b[P_IR] >= 1u && b[P_IR] <= ST_IRS) {   /* its IR (st_poll loads it) */
        st_cur_ir = dir_i[b[P_IR] - 1u].used ? b[P_IR] - 1u : ST_NONE;
        st_cur_dirty = 1;
    }
    st_applied = 1;
    fs_preset_loaded();
}

static void preset_build(uint8_t *b, const char *name, uint32_t model)
{
    uint32_t c = 0xFFFFFFFFu, i, blk, p;
    scene_keep();
    bytes_set(b, 0xFF, P_BYTES);
    b[0] = 'T'; b[1] = 'G'; b[2] = 'P'; b[3] = 'E';
    bytes_cpy(b + 8, name, ST_NAME);
    b[24] = (uint8_t)model;
    for (i = P_SLOTS; i < P_PARAMS; i++)
        b[i] = i < P_SLOTS + FX_SLOTS ? (uint8_t)fx_p[FX_GLOBAL][G_SLOT1 + i - P_SLOTS] : 0u;
    b[P_IR] = st_cur_ir < ST_IRS ? st_cur_ir + 1u : 0u;
    for (blk = FX_OD; blk < FX_BLOCKS; blk++) {
        if (!FX_IS_BLOCK(blk) && blk != FX_PAR)
            continue;
        for (p = 0; p < kept(blk); p++) {
            uint32_t v = p < fx_nparams[blk] ? scene_value(0, blk, p) : 0u, o = p_off(blk, p);
            b[o] = (uint8_t)v;
            b[o + 1u] = (uint8_t)(v >> 8);
        }
    }
    for (i = 0; i < FS_SWITCHES * FG_N; i++) {
        b[P_SW + 2u * i] = (uint8_t)fs_cfg[i];
        b[P_SW + 2u * i + 1u] = (uint8_t)(fs_cfg[i] >> 8);
    }
    for (i = 0; i < KNOBS; i++) {
        b[P_KNOBS + 2u * i] = (uint8_t)fx_p[FX_KNOBS][i];
        b[P_KNOBS + 2u * i + 1u] = (uint8_t)(fx_p[FX_KNOBS][i] >> 8);
    }
    b[P_SCENES] = (uint8_t)fx_p[FX_SCENE][SN_COUNT];
    for (i = 1; i < fx_p[FX_SCENE][SN_COUNT]; i++)
        scene_write(i, b + P_SCENE(i));
    for (i = 8; i < P_BYTES; i++)
        c = crc32_byte(c, b[i]);
    wr32(b + 4, ~c);
}

static int queue(uint32_t kind, uint32_t arg, uint32_t use_params)
{
    struct job *j;
    if (q_n >= QLEN) {
        st_result = 3;
        return 0;
    }
    j = &q[q_n++];
    j->kind = (uint8_t)kind;
    j->arg = (uint8_t)arg;
    j->use_params = (uint8_t)use_params;
    bytes_cpy(j->name, name_buf, ST_NAME);
    return 1;
}

/* ---- the cabinet's responses ---- */

/* an IR's header page: 0 magic, 4 CRC-32 of 8..35 and the samples, 8 how many samples, 12 the sum of |sample| (>> 12, up),
 * 16 the gain (a float's bits, up to 256), 20 name; the samples from the next page, 24 bits, little-endian */
#define I_HDR 36u
#define I_LOOK 128u                             /* bytes read at a time: three make a partition */
#define I_WAIT (24000000u * 5u)                 /* the editor went away: 5 s without a page */
static uint32_t ir_bits, ir_nbits, ir_got, ir_sum7, ir_abs, ir_last;    /* the page coming in */
static uint8_t ir_full;                         /* 0 coming, 1 whole, 2 bad */

static uint32_t ir_samples(const uint8_t *h) { return rd32(h + 8); }
static int ir_hdr_ok(const uint8_t *h)
{
    const uint32_t n = ir_samples(h), g = rd32(h + 16);
    return is_magic(h, 'I') && n >= 1u && n <= IR_MAX && rd32(h + 12) >= 1u && rd32(h + 12) <= n << 11 && g > 0u && g <= 0x43800000u;
}
static uint32_t ir_off(uint32_t k, uint32_t pg) { return IR_AT(k) + (pg / (USABLE / PAGE)) * SECTOR + pg % (USABLE / PAGE) * PAGE; }

/* n bytes of samples, from 3 * first: into the CRC, and the sum of their magnitudes */
static uint32_t ir_count(uint32_t c, const uint8_t *b, uint32_t at, uint32_t n)
{
    static uint32_t v;
    uint32_t i;
    for (i = 0; i < n; i++) {
        c = crc32_byte(c, b[i]);
        v = v >> 8 | (uint32_t)b[i] << 24;
        if ((at + i) % 3u == 2u) {
            const int32_t s = (int32_t)v >> 8;
            run.word += (uint32_t)(s < 0 ? -s : s) & 0xFFFu;   /* (in two parts: 4096 of them pass 32 bits) */
            ir_abs += (uint32_t)(s < 0 ? -s : s) >> 12;
        }
    }
    return c;
}

int st_ir_use(uint32_t k)
{
    if (k >= ST_IRS || !dir_i[k].used)
        return 0;
    st_cur_ir = (uint8_t)k;                     /* (st_poll loads it) */
    st_cur_dirty = 1;
    return 1;
}
int st_ir_delete(uint32_t k) { return k < ST_IRS && dir_i[k].used && queue(J_DEL_IR, k, 0); }
static void ir_ask(void)                        /* the next page */
{
    ir_bits = ir_nbits = ir_got = ir_sum7 = 0;
    ir_full = 0;
    ir_last = fx_ticks();
    st_ir_ask = 1;
}
static int ir_coming(void) { return q_n && q[0].kind == J_PUT && run.in_op && !ir_full; }
void st_ir_data(uint32_t v)
{
    if (!ir_coming())
        return;
    ir_last = fx_ticks();
    ir_sum7 += v;
    ir_bits |= v << ir_nbits;
    ir_nbits += 7u;
    if (ir_nbits >= 8u) {
        if (ir_got < PAGE) page[ir_got] = (uint8_t)ir_bits;
        ir_got++;
        ir_bits >>= 8;
        ir_nbits -= 8u;
    }
}
void st_ir_page(uint32_t sum)
{
    if (ir_coming())
        ir_full = ir_got == PAGE && (ir_sum7 & 0x7Fu) == sum ? 1u : 2u;
}

/* ---- whole objects, between the editor and the flash ----
 * An object is a preset, a model or an IR as the flash holds it, in pages of 256 bytes, by its number in the directory
 * (0..14, 64..79, 96..103). */
static uint32_t obj_k(uint32_t id) { return id < 64u ? id : id < 96u ? id - 64u : id - 96u; }
static int obj_is(uint32_t id) { return id < ST_PRESETS || (id >= 64u && id < 64u + ST_MODELS) || (id >= 96u && id < 96u + ST_IRS); }
static uint32_t obj_off(uint32_t id, uint32_t pg)
{
    const uint32_t k = obj_k(id);
    return id < 64u ? PRESET_AT(k) + pg * PAGE : id < 96u ? stream_off(k, pg * PAGE) : ir_off(k, pg);
}
/* how many bytes it has, from its first page */
static uint32_t obj_bytes(uint32_t id, const uint8_t *h)
{
    return id < 64u ? preset_len(h) : id < 96u ? M_STREAM : PAGE + ir_samples(h) * 3u;
}
static int obj_hdr_ok(uint32_t id, const uint8_t *h)
{
    return id < 64u ? preset_version(h) != 0u : id < 96u ? is_magic(h, 'N') && h[8] <= 1u : ir_hdr_ok(h);
}
static void obj_dir(uint32_t id, int used, const uint8_t *h)
{
    if (id >= 96u) dir_ir(obj_k(id), used, (const char *)h + 20);
    else dir_set(id >= 64u, obj_k(id), used, (const char *)h + (id < 64u ? 8 : 16));
}

int st_get(uint32_t id, uint32_t pg, uint32_t at, uint8_t *dst, uint32_t n)
{
    char name[ST_NAME];
    if (!obj_is(id) || !st_entry(id, name) || at + n > PAGE ||
        pg >= (id < 64u ? P_PAGES : id < 96u ? M_PAGES : 1u + (IR_MAX * 3u + PAGE - 1u) / PAGE))
        return 0;
    st_hw_sync();
    return st_hw_read(obj_off(id, pg) + at, dst, n) == 0;
}

int st_put(uint32_t id, uint32_t use)
{
    if (!obj_is(id) || q_n) {                   /* (nothing else waiting: a page would have no place to go) */
        st_ir_ask = !obj_is(id) ? 2u : 3u;
        return 0;
    }
    return queue(J_PUT, id, use);
}
int st_ir_begin(uint32_t k) { return st_put(k < ST_IRS ? 96u + k : ST_NONE, 1); }

/* a page's bytes into the CRC */
static void obj_count(uint32_t id, const uint8_t *h, const uint8_t *b, uint32_t pg)
{
    const uint32_t at = pg * PAGE, end = obj_bytes(id, h);
    uint32_t i = pg ? 0u : id >= 64u && id < 96u ? M_HDR : 8u, n = end - at < PAGE ? end - at : PAGE;
    if (id >= 96u && pg) {
        run.crc = ir_count(run.crc, b, at - PAGE, n);
        return;
    }
    if (id >= 96u) n = I_HDR;
    for (; i < n; i++) run.crc = crc32_byte(run.crc, b[i]);
}

/* run.idx: 0 the header is to come, then an erase per sector it takes, then each page after the first, then the header:
 * until it is there, the place is empty */
static void job_put(const struct job *j)
{
    const uint8_t *hdr = page + PAGE;
    const uint32_t id = j->arg, k = obj_k(id);
    uint32_t pages, sectors, pg;
    int ok = 0;
    if (!run.in_op && run.idx == 0u) {
        ir_ask();
        run.in_op = 1;
        return;
    }
    if (run.in_op) {                            /* a page on its way */
        if (ir_full == 0u) {
            if (fx_ticks() - ir_last < I_WAIT)
                return;
            ir_full = 2;
        }
        if (ir_full == 2u || (run.idx == 0u && !obj_hdr_ok(id, page)))
            goto bad;
        run.in_op = 0;
        if (run.idx == 0u) {
            bytes_cpy(page + PAGE, page, PAGE);
            run.crc = 0xFFFFFFFFu;
            run.word = ir_abs = 0;
            obj_count(id, hdr, hdr, 0);
            run.idx = 1;
            return;
        }
    }
    pages = (obj_bytes(id, hdr) - 1u) / PAGE;   /* after the first */
    sectors = (pages + 1u + USABLE / PAGE - 1u) / (USABLE / PAGE);
    if (run.idx <= sectors) {
        if (!op(0, obj_off(id, 0) + (run.idx - 1u) * SECTOR, 0, 0, &ok)) return;
        if (!ok) goto bad;
        if (run.idx == 1u) {                    /* (what is playing goes on: the chain and the blocks have their own copy) */
            obj_dir(id, 0, hdr);
            if (id < 64u && st_cur_preset == k) { st_cur_preset = ST_NONE; st_cur_dirty = 1; }
            if (id >= 64u && id < 96u && st_cur_model == k) { st_cur_model = ST_NONE; st_cur_dirty = 1; }
        }
        if (++run.idx > sectors && pages) { ir_ask(); run.in_op = 1; }
        return;
    }
    pg = run.idx - sectors;                     /* 1..pages, then the header */
    if (pg <= pages) {
        if (!op(1, obj_off(id, pg), page, PAGE, &ok)) return;
        if (!ok) goto bad;
        obj_count(id, hdr, page, pg);
        run.idx++;
        if (pg < pages) { ir_ask(); run.in_op = 1; }
        return;
    }
    if (!run.started && (~run.crc != rd32(hdr + 4) || (id >= 96u && ir_abs + ((run.word + 0xFFFu) >> 12) != rd32(hdr + 12))))
        goto bad;
    if (!op(1, obj_off(id, 0), hdr, PAGE, &ok)) return;
    if (!ok) goto bad;
    obj_dir(id, 1, hdr);
    if (id >= 96u) {
        if (ir_have == k) ir_have = IR_NONE;    /* (the one it replaces: load this) */
        if (j->use_params) st_ir_use(k);
    }
    st_ir_ask = 4;
    job_done(1);
    st_result = 0;                              /* (st_ir_ask says it) */
    return;
bad:
    if (id >= 96u && !dir_i[k].used && st_cur_ir == k) { st_cur_ir = ST_NONE; st_cur_dirty = 1; }
    st_ir_ask = 2;
    job_done(0);
    st_result = 0;
}

/* the response the cabinet should play, from flash into its block; checked whole: a bad one is not used again */
static void job_load_ir(const struct job *j)
{
    const uint32_t k = j->arg;
    uint8_t *rx;
    if (run.idx == 0u) {
        uint8_t h[I_HDR];
        uint32_t i;
        st_hw_sync();
        if (st_hw_read(IR_AT(k), h, I_HDR) || !ir_hdr_ok(h)) goto bad;
        run.crc = 0xFFFFFFFFu;
        for (i = 8; i < I_HDR; i++) run.crc = crc32_byte(run.crc, h[i]);
        run.have = rd32(h + 4);
        ir_got = ir_samples(h) * 3u;
        run.word = 0;                           /* (bytes read) */
        ir_rx_begin(ir_samples(h), rd32(h + 12), rd32(h + 16));
        run.idx = 1;
        return;
    }
    if (!ir_rx_on() || !fx_bytes(FX_IR)) {      /* it plays; or the block left the chain: when it is back, again */
        job_done(1);
        st_result = 0;
        return;
    }
    if (!(rx = ir_rx_buf()))
        return;                                 /* the audio has not taken the last one yet */
    if (run.word < ir_got) {
        const uint32_t at = run.word % (3u * IR_PART), n = ir_got - run.word < I_LOOK ? ir_got - run.word : I_LOOK;
        uint32_t i;
        st_hw_sync();
        if (st_hw_read(ir_off(k, 1u + run.word / PAGE) + run.word % PAGE, rx + at, n)) goto bad;
        for (i = 0; i < n; i++) run.crc = crc32_byte(run.crc, rx[at + i]);
        run.word += n;
        if (run.word == ir_got || at + n == 3u * IR_PART) {
            bytes_set(rx + at + n, 0, 3u * IR_PART - at - n);
            ir_rx_part((run.word - 1u) / (3u * IR_PART));
        }
        return;
    }
    if (~run.crc != run.have) goto bad;
    ir_rx_end(k);
    return;
bad:
    if (st_cur_ir == k) { st_cur_ir = ST_NONE; st_cur_dirty = 1; }
    job_done(0);
}

void st_boot(void)
{
    uint8_t *const b = page;                    /* (free: no job yet) */
    uint32_t k, p, o, last = ST_NONE;
    for (k = 0; k < ST_MODELS; k++) {
        if (st_hw_read(MODEL_AT(k), b, M_HDR) == 0 && is_magic(b, 'N'))
            dir_set(1, k, 1, (const char *)b + 16);
    }
    for (k = 0; k < ST_IRS; k++) {
        if (st_hw_read(IR_AT(k), b, I_HDR) == 0 && ir_hdr_ok(b))
            dir_ir(k, 1, (const char *)b + 20);
    }
    for (p = 0; p < ST_PRESETS; p++) {
        if (st_hw_read(PRESET_AT(p), b, P_BYTES) == 0 && preset_valid(b))
            dir_set(0, p, 1, (const char *)b + 8);
    }
    for (o = 0, log_pos = 0; o < USABLE; o += CHUNK) {     /* the log: the last entry written */
        uint32_t i;
        if (st_hw_read(LOG_AT + o, b, CHUNK))
            break;
        for (i = 0; i < CHUNK; i += LOG_ENTRY) {
            if (b[i] == 0xFFu)
                continue;
            log_pos = o + i + LOG_ENTRY;
            if (b[i] == 0x5Au && b[i + 1] < ST_PRESETS && (uint8_t)~b[i + 2] == b[i + 1])
                last = b[i + 1];
        }
    }
    st_dir_dirty = 0;
    st_ir_dirty = 0;
    if (last != ST_NONE && dir_p[last].used && st_hw_read(PRESET_AT(last), b, P_BYTES) == 0 && preset_valid(b)) {
        preset_apply(b);
        st_cur_preset = (uint8_t)last;
        if (b[24] < ST_MODELS && dir_m[b[24]].used)
            queue(J_LOAD_MODEL, b[24], 0);
    }
    st_result = 0;
}

/* ---- from the editor ---- */

int st_busy(void) { return q_n != 0; }
void st_name_clear(void) { name_len = 0; bytes_set((uint8_t *)name_buf, 0, ST_NAME); }
void st_name_char(uint32_t c)
{
    if (name_len < ST_NAME && c >= 0x20u && c < 0x7Fu)
        name_buf[name_len++] = (char)c;
}

int st_preset_save(uint32_t p) { return p < ST_PRESETS && queue(J_SAVE_PRESET, p, 0); }
int st_preset_load(uint32_t p) { return p < ST_PRESETS && dir_p[p].used && queue(J_LOAD_PRESET, p, 0); }
int st_preset_delete(uint32_t p) { return p < ST_PRESETS && dir_p[p].used && queue(J_DEL_PRESET, p, 0); }
int st_preset_step(int dir)
{
    uint32_t i, p = st_cur_preset < ST_PRESETS ? st_cur_preset : (dir > 0 ? ST_PRESETS - 1u : 0u);
    for (i = 0; i < ST_PRESETS; i++) {
        p = dir > 0 ? (p + 1u) % ST_PRESETS : (p + ST_PRESETS - 1u) % ST_PRESETS;
        if (dir_p[p].used)
            return st_preset_load(p);
    }
    return 0;
}

/* ---- the footswitch settings ---- */

typedef char st_check_cfg[12u + ST_CFG_MAX <= CFG_LIGHT && CFG_LIGHT + ST_LIGHT <= CFG_LCRC && CFG_LCRC + 4u <= CFG_REC ? 1 : -1];
static uint32_t crc_of(const uint8_t *r, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--)
        c = crc32_byte(c, *r++);
    return ~c;
}
static uint32_t cfg_crc(const uint8_t *r) { return crc_of(r + 12, r[7]); }

int st_cfg_boot(void *dst, uint32_t n)
{
    uint8_t r[CFG_REC];
    uint32_t sec, o, found = 0, used[2] = {0, 0};
    for (sec = 0; sec < 2u; sec++)
        for (o = 0; o + CFG_REC <= USABLE; o += CFG_REC) {
            uint32_t i, blank = 1;
            if (st_hw_read(ST_CFG_LO + sec * SECTOR + o, r, CFG_REC))
                break;
            for (i = 0; i < CFG_REC; i++)
                if (r[i] != 0xFFu) blank = 0;
            if (blank)
                continue;
            used[sec] = o + CFG_REC;
            if (is_magic(r, 'C') && r[7] <= ST_CFG_MAX && rd32(r + 8) == cfg_crc(r)) {
                uint32_t seq = r[4] | (uint32_t)r[5] << 8;
                if (!found || (int16_t)(uint16_t)(seq - cfg_seq) > 0) {
                    found = 1;
                    cfg_seq = seq;
                    cfg_sector = (uint8_t)sec;
                    cfg_len = r[7];
                    st_cfg_flags = r[6];
                    bytes_cpy(cfg_blob, r + 12, r[7]);
                    light_have = rd32(r + CFG_LCRC) == crc_of(r + CFG_LIGHT, CFG_LCRC - CFG_LIGHT);
                    bytes_cpy(light_blob, r + CFG_LIGHT, ST_LIGHT);
                }
            }
        }
    cfg_pos = used[cfg_sector];
    if (!found || cfg_len != n)
        return 0;
    bytes_cpy(dst, cfg_blob, n);
    return 1;
}

void st_light_save(const uint8_t *src) { bytes_cpy(light_blob, src, ST_LIGHT); light_have = 1; }
int st_light_boot(uint8_t *dst)
{
    if (light_have) bytes_cpy(dst, light_blob, ST_LIGHT);
    return light_have;
}

void st_cfg_save(const void *src, uint32_t n)
{
    if (n > ST_CFG_MAX)
        return;
    bytes_cpy(cfg_blob, src, n);
    cfg_len = (uint8_t)n;
    if (!cfg_queued && queue(J_CFG, 0, 0))
        cfg_queued = 1;                         /* (one in the queue: it writes the latest) */
}

static void job_cfg(void)
{
    int ok;
    if (run.idx == 0u) {
        if (cfg_pos + CFG_REC > USABLE) {       /* this sector is full: erase the other, move there */
            if (!op(0, ST_CFG_LO + (cfg_sector ^ 1u) * SECTOR, 0, 0, &ok)) return;
            if (!ok) { cfg_queued = 0; job_done(0); return; }
            cfg_sector ^= 1u;
            cfg_pos = 0;
        }
        bytes_set(page, 0xFF, CFG_REC);
        page[0] = 'T'; page[1] = 'G'; page[2] = 'C'; page[3] = '1';
        cfg_seq = (cfg_seq + 1u) & 0xFFFFu;
        page[4] = (uint8_t)cfg_seq; page[5] = (uint8_t)(cfg_seq >> 8);
        page[6] = st_cfg_flags; page[7] = cfg_len;
        bytes_cpy(page + 12, cfg_blob, cfg_len);
        wr32(page + 8, cfg_crc(page));
        if (light_have) {
            bytes_cpy(page + CFG_LIGHT, light_blob, ST_LIGHT);
            wr32(page + CFG_LCRC, crc_of(page + CFG_LIGHT, CFG_LCRC - CFG_LIGHT));
        }
        cfg_queued = 0;                         /* (a change from here on queues another) */
        run.idx = 1;
        return;
    }
    if (!op(1, ST_CFG_LO + cfg_sector * SECTOR + cfg_pos, page, CFG_REC, &ok)) return;
    cfg_pos += CFG_REC;
    job_done(ok);
    if (ok) st_result = 0;                      /* (a quiet save: nothing to tell the editor) */
}

int st_model_use(uint32_t k) { return k < ST_MODELS && dir_m[k].used && queue(J_LOAD_MODEL, k, 1); }
int st_model_delete(uint32_t k) { return k < ST_MODELS && dir_m[k].used && queue(J_DEL_MODEL, k, 0); }
void st_model_target(uint32_t k) { target = (uint8_t)(k < ST_MODELS ? k : ST_NONE); }

void st_model_uploaded(int ok)
{
    if (!ok) {                                  /* the engine was cleared for it: no model now */
        st_cur_model = ST_NONE;
        st_cur_dirty = 1;
        target = ST_NONE;
        return;
    }
    if (target < ST_MODELS && queue(J_SAVE_MODEL, target, 0))
        st_cur_model = target;
    else
        st_cur_model = ST_NONE;                 /* in the engine, not in flash */
    st_cur_dirty = 1;
    target = ST_NONE;
}

/* ---- the jobs ---- */

static void job_done(int ok)
{
    uint32_t i;
    st_result = ok ? 1u : 2u;
    for (i = 1; i < q_n; i++)
        q[i - 1] = q[i];
    q_n--;
    run.idx = run.steps = run.crc = run.word = run.have = 0;
    run.started = run.in_op = 0;
}

/* one erase / program, over as many calls as it takes; 1: finished (ok in *ok), 0: call again */
static int op(uint32_t kind, uint32_t off, const uint8_t *src, uint32_t n, int *ok)
{
    int rc;
    uint32_t end = off + (kind ? n : SECTOR);
    if (!((off >= ST_LO && end <= ST_HI) || (off >= ST_CFG_LO && end <= ST_CFG_HI) || (off >= ST_IR_LO && end <= ST_IR_HI))) { *ok = 0; return 1; }
    st_hw_sync();
    rc = st_hw_step(kind, off, src, n, !run.started);
    run.started = 1;
    if (rc == 1 && ++run.steps < MAX_STEPS)
        return 0;
    *ok = rc == 0;
    run.started = 0;
    run.steps = 0;
    return 1;
}

static void model_page(uint32_t j, const struct job *jb)
{
    uint32_t i, c = 0xFFFFFFFFu;
    uint8_t hdr[M_HDR];
    bytes_set(hdr, 0, M_HDR);
    hdr[0] = 'T'; hdr[1] = 'G'; hdr[2] = 'N'; hdr[3] = '1';
    if (j == 0u) {                              /* (the header page goes last: the CRC over all the weights) */
        for (i = 0; i < NAM_WEIGHTS * 4u; i++)
            c = crc32_byte(c, (nam_word(i >> 2) >> ((i & 3u) * 8u)) & 0xFFu);
        wr32(hdr + 4, ~c);
    }
    hdr[8] = (uint8_t)fx_p[FX_NAM][NAM_RATE48];
    hdr[10] = (uint8_t)fx_p[FX_NAM][NAM_IN]; hdr[11] = (uint8_t)(fx_p[FX_NAM][NAM_IN] >> 8);
    hdr[12] = (uint8_t)fx_p[FX_NAM][NAM_OUT]; hdr[13] = (uint8_t)(fx_p[FX_NAM][NAM_OUT] >> 8);
    bytes_cpy(hdr + 16, jb->name, ST_NAME);
    for (i = 0; i < PAGE; i++) {
        uint32_t s = j * PAGE + i;
        page[i] = s < M_HDR ? hdr[s] : s < M_STREAM ? (uint8_t)(nam_word((s - M_HDR) >> 2) >> (((s - M_HDR) & 3u) * 8u)) : 0xFFu;
    }
}

static void job_save_model(const struct job *j)
{
    uint32_t k = j->arg, pg;
    int ok;
    if (run.idx < 2u) {                         /* erase both sectors */
        if (op(0, MODEL_AT(k) + run.idx * SECTOR, 0, 0, &ok)) {
            if (!ok) { job_done(0); return; }
            if (run.idx == 0u) dir_set(1, k, 0, 0);
            run.idx++;
        }
        return;
    }
    pg = run.idx - 2u + 1u;                     /* pages 1..29, then 0 */
    if (pg >= M_PAGES) pg = 0;
    if (!run.started) model_page(pg, j);
    if (op(1, MODEL_AT(k) + (pg / (USABLE / PAGE)) * SECTOR + (pg % (USABLE / PAGE)) * PAGE, page, PAGE, &ok)) {
        if (!ok) { job_done(0); return; }
        if (pg == 0u) {
            dir_set(1, k, 1, j->name);
            job_done(1);
            return;
        }
        run.idx++;
    }
}

static void job_load_model(const struct job *j)
{
    uint8_t b[M_CHUNK];
    uint32_t k = j->arg, s = run.idx * M_CHUNK, i, n = M_STREAM - s < M_CHUNK ? M_STREAM - s : M_CHUNK;
    st_hw_sync();
    if (st_hw_read(stream_off(k, s), b, n)) {
        if (run.idx) nam_rx_end(0);
        job_done(0);
        return;
    }
    if (s == 0u) {
        if (!is_magic(b, 'N')) { job_done(0); return; }
        nam_rx_begin();                         /* the block is silent until the model is in */
        run.crc = 0xFFFFFFFFu;
        run.have = rd32(b + 4);
        if (j->use_params) {
            fx_set(FX_NAM, NAM_RATE48, b[8] ? 1u : 0u);
            fx_set(FX_NAM, NAM_IN, b[10] | (uint32_t)b[11] << 8);
            fx_set(FX_NAM, NAM_OUT, b[12] | (uint32_t)b[13] << 8);
            scene_same(FX_NAM, NAM_IN);         /* (the capture's levels: in every scene) */
            scene_same(FX_NAM, NAM_OUT);
            st_applied = 1;
        }
    }
    for (i = 0; i < n; i++) {
        uint32_t at = s + i;
        if (at < M_HDR)
            continue;
        run.crc = crc32_byte(run.crc, b[i]);
        run.word |= (uint32_t)b[i] << (((at - M_HDR) & 3u) * 8u);
        if (((at - M_HDR) & 3u) == 3u) {
            nam_rx_raw((at - M_HDR) >> 2, run.word);
            run.word = 0;
        }
    }
    run.idx++;
    if (s + n >= M_STREAM) {
        int ok = ~run.crc == run.have && nam_rx_end(NAM_WEIGHTS);
        if (!ok)
            nam_rx_end(0);
        st_cur_model = ok ? (uint8_t)k : ST_NONE;
        st_cur_dirty = 1;
        job_done(ok);
    }
}

static void log_write(uint32_t p, int *ok_out, int *done)
{
    int ok;
    *done = 0;
    if (run.idx == 0u) {
        if (log_pos + LOG_ENTRY > USABLE) {     /* full: erase and start over */
            if (!op(0, LOG_AT, 0, 0, &ok)) return;
            if (!ok) { *ok_out = 0; *done = 1; return; }
            log_pos = 0;
        }
        run.idx = 1;
        bytes_set(page, 0xFF, LOG_ENTRY);
        page[0] = 0x5A; page[1] = (uint8_t)p; page[2] = (uint8_t)~p;
        return;
    }
    if (!op(1, LOG_AT + log_pos, page, LOG_ENTRY, &ok)) return;
    log_pos += LOG_ENTRY;
    *ok_out = ok;
    *done = 1;
}

void st_poll(void)
{
    struct job *j = &q[0];
    int ok, done;
    ir_want = st_cur_ir;
    if (!q_n) {                                 /* the cabinet came into the chain, or its response changed: load it */
        if (st_cur_ir == ST_NONE || ir_have == st_cur_ir || !fx_bytes(FX_IR))
            return;
        queue(J_LOAD_IR, st_cur_ir, 0);
    }
    switch (j->kind) {
    case J_SAVE_MODEL: job_save_model(j); break;
    case J_LOAD_MODEL: job_load_model(j); break;
    case J_DEL_MODEL:
        if (op(0, MODEL_AT(j->arg), 0, 0, &ok)) {
            dir_set(1, j->arg, 0, 0);
            if (st_cur_model == j->arg) { st_cur_model = ST_NONE; st_cur_dirty = 1; }
            job_done(ok);
        }
        break;
    case J_DEL_PRESET:
        if (op(0, PRESET_AT(j->arg), 0, 0, &ok)) {
            dir_set(0, j->arg, 0, 0);
            if (st_cur_preset == j->arg) { st_cur_preset = ST_NONE; st_cur_dirty = 1; }
            job_done(ok);
        }
        break;
    case J_SAVE_PRESET:
        if (run.idx == 0u) {
            if (op(0, PRESET_AT(j->arg), 0, 0, &ok)) {
                if (!ok) { job_done(0); return; }
                dir_set(0, j->arg, 0, 0);
                preset_build(page, j->name, st_cur_model);
                run.idx = 1;
            }
        } else {                                /* its pages */
            const uint32_t at = (run.idx - 1u) * PAGE;
            if (!op(1, PRESET_AT(j->arg) + at, page + at, P_BYTES - at < PAGE ? P_BYTES - at : PAGE, &ok)) return;
            if (!ok) { job_done(0); return; }
            if (run.idx++ < P_PAGES) return;
            dir_set(0, j->arg, 1, j->name);
            st_cur_preset = j->arg;
            st_cur_dirty = 1;
            j->kind = J_LOG;                    /* and remember it for power-up */
            run.idx = 0;
        }
        break;
    case J_LOAD_PRESET: {
        uint8_t *const b = page;                /* (free: one job at a time) */
        uint32_t at;
        for (at = 0; at < P_BYTES; at += PAGE) {    /* a page after each audio block */
            st_hw_sync();
            if (st_hw_read(PRESET_AT(j->arg) + at, b + at, P_BYTES - at < PAGE ? P_BYTES - at : PAGE)) break;
        }
        if (at < P_BYTES || !preset_valid(b)) {
            job_done(0);
            return;
        }
        preset_apply(b);
        st_cur_preset = j->arg;
        st_cur_dirty = 1;
        if (b[24] < ST_MODELS && (b[24] != st_cur_model || !nam_loaded()) && dir_m[b[24]].used) {   /* its model: next */
            struct job lg = *j;
            j->kind = J_LOAD_MODEL;
            j->arg = b[24];
            j->use_params = 0;
            if (q_n < QLEN) {                   /* the log entry after it */
                lg.kind = J_LOG;
                q[q_n++] = lg;
            }
        } else
            j->kind = J_LOG;
        run.idx = 0;
        break;
    }
    case J_CFG: job_cfg(); break;
    case J_PUT: job_put(j); break;
    case J_LOAD_IR: job_load_ir(j); break;
    case J_DEL_IR:
        if (op(0, IR_AT(j->arg), 0, 0, &ok)) {
            dir_ir(j->arg, 0, 0);
            if (st_cur_ir == j->arg) { st_cur_ir = ST_NONE; st_cur_dirty = 1; }
            job_done(ok);
        }
        break;
    case J_LOG:
        log_write(j->arg, &ok, &done);
        if (done) job_done(ok);
        break;
    default:
        job_done(0);
    }
}
