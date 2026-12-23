/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Tank-G effects: overdrive, delay, reverb, a NAM A2-Lite amp, a pitch shifter, a cabinet (impulse
 * responses, .wav files loaded from the editor and kept in the pedal, 8), GalaxiaSDK's lo-fi, a noise gate, a
 * fuzz, a Tube Screamer, a saturation of five kinds, an equaliser, a resonance remover and a compressor, up to eight in any order (fx_chain.c; the
 * reverb is GalaxiaSDK's examples/reverb), and a tuner, edited from the browser (tools/editor, the protocol in
 * docs/EDITOR.md). NAM can run on both cores (the editor's switch; fx_nam.c).
 * NAM models are loaded from the editor and kept in the pedal (16), with presets (15) of the chain and its
 * parameters, each with up to four scenes (fx_scene.c); the last preset loaded or saved comes back at power-up
 * (fx_store.c).
 *   knob 1             master volume (fully clockwise: unity)
 *   knobs 2..15        set in the editor, for each preset: a parameter of a block (fx_knob.c); by default, nothing
 *   footswitches       set in the editor (fx_switch.c: tap, double tap, long press, momentary); by default
 *                      A overdrive on / off, B delay on / off (the repeats fade out), C reverb on / off, D mute
 * A knob takes over its parameter when it is turned: until then the editor's or the preset's value stays.
 * The editor can be on USB or on Bluetooth LE (runtime/gx_ble.c; from a phone, docs/EDITOR.md).
 * Console (/dev/ttyACM0): the status line every 0.5 s ('q' + Enter: off / on) shows the chain and the input and
 * output peaks (0..8388607, full scale) since the last line; 'b' + Enter: Bluetooth off / on until the next start.
 * Start with the amplifier or headphones turned down. */
#include "gx_name.h"                        /* the board's: Tank-G, or Tank-B (BOARD=tankb ./build.sh tankg_fx) */
#define GX_USB_PRODUCT TG_NAME " FX"
#define GX_MIDI_UPDATE 0                    /* installs go through tools/gx_flash.py only */
#define GX_SETTINGS 0                       /* the runtime's settings sectors are the stock firmware's data here */
#define BLE_DEVICE_NAME TG_NAME             /* over Bluetooth: short enough to go in every advertisement */
#define GX_UPDATE_ID TG_UPDATE_ID
#define GX_CPU1 1                           /* the second core, for NAM (a unit whose CPU1 misreads: one core) */
#define GX_BLE 1                            /* the editor over Bluetooth LE too (gx_ble.c) */
#include "gx_runtime.c"
#include "fx_view.h"
#include "fx_multi.h"
#include "fx_chain.h"
#include "fx_nam.h"
#include "fx_pitch.h"
#include "fx_store.h"
#include "fx_switch.h"
#include "fx_light.h"
#include "fx_scene.h"
#include "fx_knob.h"
#include "fx_tuner.h"
#include "fx_hum.h"

/* the second core for NAM (fx_nam.h): the CPU1 API is this translation unit's own */
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg)
{
    fm1_cpu1_sync();                            /* (the job's input, written by this core) */
    return fm1_cpu1_run(fn, arg);
}
int nam_hw_wait(void)
{
    int r = fm1_cpu1_wait();
    fm1_cpu1_sync();                            /* (its output, for this core) */
    return r;
}

/* ---- the flash for fx_store.c: 0x5C000..0x7BFFF, 0x81000..0x82FFF and 0x86000..0xB5FFF only ---- */
#define ST_IN(off, len) (((off) >= ST_LO && (off) < ST_HI && (len) <= ST_HI - (off)) || \
                         ((off) >= ST_CFG_LO && (off) < ST_CFG_HI && (len) <= ST_CFG_HI - (off)) || \
                         ((off) >= ST_IR_LO && (off) < ST_IR_HI && (len) <= ST_IR_HI - (off)))
/* One step of an erase (op 0) or a page program (op 1), interrupts off, from RAM: start it (start) or resume it,
 * let it run for up to budget_us, then suspend it (75h, resume 7Ah: the Puya P25Q80 and most NOR parts) and give
 * the flash back to XIP; as the runtime's settings writes. 0: done; 1: suspended, call again after the next audio
 * block; < 0: error. A part that does not suspend finishes here, as one longer stall. */
static RAMFN int st_step_ram(uint32_t op, uint32_t off, const uint8_t *src, uint32_t n, uint32_t start,
                             uint32_t budget_us)
{
    fl_saved_t s;
    uint32_t t0, i, took;
    int rc = 0;
    if (!ST_IN(off, op ? n : 0x1000u) || (op ? (n == 0 || n > 256u || ((off & 0xFFu) + n) > 256u) : (off & 0xFFFu) != 0))
        return -1;
    if (fl_enter(&s))
        return -2;
    if (start) {
        fl_wren();
        if (!(fl_rdsr(0x05) & 2u)) {
            fl_exit(&s);
            return -3;
        }
        fl_cs(0);
        if (op) {
            fl_tx(0x02); fl_addr(off);
            for (i = 0; i < n; i++) fl_tx(src[i]);
        } else {
            fl_tx(0x20); fl_addr(off);
        }
        fl_cs(1);
    } else {
        fl_cs(0); fl_tx(0x7A); fl_cs(1);          /* resume */
    }
    t0 = T4_CNT;
    while (fl_rdsr(0x05) & 1u)
        if ((T4_CNT - t0) / 24u > budget_us)
            break;
    if (fl_rdsr(0x05) & 1u) {                     /* still busy: suspend */
        fl_cs(0); fl_tx(0x75); fl_cs(1);
        t0 = T4_CNT;
        while ((fl_rdsr(0x05) & 1u) && (T4_CNT - t0) / 24u < 200u)
            ;
        if (fl_rdsr(0x05) & 1u)                   /* it does not suspend: finish here */
            rc = fl_wait_ready(500000u, &took);
        else if (fl_rdsr(0x35) & 0x80u) {         /* SUS: suspended, readable again */
            fl_exit(&s);
            return 1;
        }                                         /* else it finished meanwhile */
    }
    fl_inval(off, op ? n : 0x1000u);
    fl_exit(&s);
    return rc;
}

static uint32_t st_max_us, st_steps;            /* the longest step (interrupts off), for the status line */
int st_hw_step(uint32_t op, uint32_t off, const uint8_t *src, uint32_t n, uint32_t start)
{
    uint32_t f, t0 = fm1_ticks(), dt;
    int rc;
    if (op && (uint32_t)(uintptr_t)src >= 0x02000000u)
        return -1;                              /* (not RAM: the source must stay readable with XIP off) */
    f = irq_save();
    rc = FL_FAR(st_step_ram)(op, off, src, n, start, 200u);
    irq_restore(f);
    dt = (fm1_ticks() - t0) / 24u;
    if (dt > st_max_us) st_max_us = dt;
    st_steps++;
    return rc;
}

int st_hw_read(uint32_t off, uint8_t *dst, uint32_t n)
{
    uint32_t f;
    int rc;
    if (!ST_IN(off, n))
        return -1;
    f = irq_save();
    rc = FL_FAR(fl_read_ram)(off, dst, n);
    irq_restore(f);
    return rc;
}

void st_hw_sync(void)                           /* right after an audio block: the most time before the next */
{
    uint32_t b = load.blocks, t0 = fm1_ticks();
    while (load.blocks == b && fm1_ticks() - t0 < 24000u * 10u)
        ;
}

/* ---- the editor's MIDI protocol (docs/EDITOR.md): NRPN on channel 16 ---- */
#define ED_CH 15u
#define ED_VERSION 4u
enum { CC_DATA_MSB = 6, CC_DATA_LSB = 38, CC_PARAM = 98, CC_BLOCK = 99, CC_HELLO = 118, CC_DUMP = 119,
       CC_NAM_BEGIN = 20, CC_NAM_DATA = 21, CC_NAM_END = 22, CC_NAM_RESULT = 23,
       CC_ENTRY = 24, CC_CHAR = 25, CC_ENTRY_END = 26, CC_STORE_RESULT = 27, CC_NAME_CLEAR = 28,
       CC_CUR_PRESET = 30, CC_CUR_MODEL = 31, CC_VIEW = 32, CC_VIEW_DATA = 33, CC_PACKET = 34,
       CC_CUR_IR = 35, CC_IR_BEGIN = 36, CC_IR_DATA = 37, CC_IR_PAGE = 39,
       CC_PUT = 40, CC_GET = 41, CC_GET_PAGE = 42, CC_LISTEN = 43 };
/* CC 32 (editor): watch block v (0 none), asked again every second while it looks; CC 33 (pedal): a view frame,
 * VIEW_LEN values one after another, after a CC 32 with the block (fx_view.h).
 * CC 43 (editor): the resonance remover lets only the zone round v be heard (1..127: 100 Hz to 12 kHz), 0 no more; asked
 * again every second, or it lets go after three.
 * CC 35 (pedal): the IR in use. An IR upload: CC 36 (editor) the place; then, each time the pedal says CC 39 = 1, a page of
 * 256 bytes in CC 37s, 7 bits each, the low ones first, and CC 39 with their sum mod 128; the header page goes first
 * (fx_store.c). The pedal ends with CC 39 = 4 (saved), 2 (refused) or 3 (busy)
 * Whole objects, to export and import: CC 40 (pedal, after the hello) = 1, it can. CC 40 (editor) a directory id: as CC 36,
 * for a preset, a model or an IR as the flash holds it, and nothing that plays changes. CC 41 (editor) the id to read and
 * CC 42 a page of it: the pedal sends its 256 bytes in CC 37s and their sum mod 128 in CC 42, or CC 41 if it is not there
 * CC 34 (pedal, over Bluetooth, after the hello): half the largest BLE-MIDI packet the link takes */
/* block 7: the store's commands (NRPN writes, value = preset or model number) */
#define FX_STORE 7u
#define FX_SWITCHES_BLOCK 8u                    /* block 8: the footswitches' settings (fx_switch.h) */
#define FX_LIGHTS_BLOCK 24u                     /* block 24: the lights' settings (fx_light.h) */
enum { SC_PRESET_LOAD, SC_PRESET_SAVE, SC_PRESET_DELETE, SC_MODEL_USE, SC_MODEL_DELETE, SC_MODEL_TARGET, SC_IR_USE,
       SC_IR_DELETE };

static uint32_t ed_dirty[FX_BLOCKS];        /* bit p: parameter p to send */
static uint8_t ed_hello, ed_dump_end;
/* the two ways in: each reads its own messages, and the answers go to the one used last */
enum { L_USB, L_BLE, LINKS };
static struct { uint8_t block, param, msb; } ed_rx[LINKS];
static uint8_t ed_link;
static struct { uint8_t id, pg, on, bits; uint16_t at; uint32_t acc, sum; } ed_get;   /* the page being read */
static uint32_t ed_room(void) { return ed_link == L_BLE ? gx_ble_room() : midi_out_room(); }
static uint32_t ed_now_ms;
/* the meters, block 6 (read only, every 0.5 s once the editor has asked for the state):
 *   0 CPU average and 1 peak (per mille of the audio block), 2 RAM used and 3 RAM in all (KiB), 4 late blocks,
 *   5 the second core (0 off, 1 working, 2 retired: one core), 6 the blocks' memory pool used and 7 its size (KiB),
 *   8 + b each block's CPU (per mille), 25 + b its memory (KiB), b = 1..16; for b = 17, 18: 30 + b and 32 + b;
 *   for b = 19..21: 32 + b and 34 + b, but for 21's CPU, 56 (53 is 19's memory);
 *   for b = 22: 57 and 58; for b = 23: 59 and 60
 * and the tuner, as soon as it has a new reading: 42 / 43 the frequency in hundredths of a hertz (high / low 14
 * bits), then 44 its counter (the reading is complete when the counter arrives) */
#define FX_STATS 6u
#define ST_CPU_B 8u
#define ST_MEM_B 25u
#define ST_TUNER 42u
#define ST_OVERLOAD 45u                     /* 45: times the overload guard switched blocks off; 46: started after a
                                             * watchdog reset (NAM left off) */
#define ST_HI_B 30u                         /* blocks 17 and 18: CPU 47, 48, memory 49, 50; 19, 20: 51, 52 and 53, 54; 21: 56 and 55; 22: 57 and 58; 23: 59 and 60 */
#define STATS_N 61u
#define TUNER_BITS (7ull << ST_TUNER)
static uint16_t stats[STATS_N];
static uint64_t stats_dirty;
static uint8_t ed_live;
static volatile uint32_t audio_ticks, audio_peak;
static volatile uint32_t overloads;             /* the overload guard (app_audio) */
static uint8_t wdt_boot;                        /* this start followed a watchdog reset */
uint32_t fx_ticks(void) { return fm1_ticks(); }
static uint8_t nam_result;                  /* 0 none, 1 loaded, 2 refused: sent once */
static uint32_t nam_words, nam_chunk, nam_wacc, nam_sum, nam_receiving;

/* a NAM model: 1871 words, each as five 7-bit chunks, low first (CC 21), then CC 22 with the sum of the chunks
 * mod 128 */
static void nam_rx(uint32_t cc, uint32_t v)
{
    if (cc == CC_NAM_BEGIN) {
        if (st_busy()) {                        /* the flash is reading or writing a model: not now */
            nam_receiving = 0;
            nam_result = 3;
            st_model_target(ST_NONE);
            return;
        }
        nam_receiving = 1;
        nam_words = nam_chunk = nam_wacc = nam_sum = 0;
        nam_rx_begin();
        return;
    }
    if (!nam_receiving)
        return;
    if (cc == CC_NAM_DATA) {
        nam_sum += v;
        nam_wacc |= v << (7u * nam_chunk);
        if (++nam_chunk == 5u) {
            nam_rx_word(nam_words++, nam_wacc);
            nam_chunk = nam_wacc = 0;
        }
        return;
    }
    if (cc == CC_NAM_END) {
        nam_receiving = 0;
        nam_result = nam_chunk == 0 && (nam_sum & 0x7Fu) == v && nam_rx_end(nam_words) ? 1 : 2;
        st_model_uploaded(nam_result == 1);
    }
}

static void ed_mark(uint32_t block, uint32_t param) { ed_dirty[block] |= 1u << param; }

static void ed_all_params(void)
{
    uint32_t b;
    for (b = 0; b < FX_BLOCKS; b++)
        ed_dirty[b] = (1u << fx_nparams[b]) - 1u;
}

static void ed_dump(void)
{
    ed_hello = 1;
    ed_live = 1;
    ed_all_params();
    st_dir_dirty = (1u << ST_PRESETS) - 1u | ((1u << ST_MODELS) - 1u) << 16;
    st_ir_dirty = (1u << ST_IRS) - 1u;
    st_cur_dirty = 1;
    fs_dirty = (uint16_t)((1u << FS_PARAMS) - 1u);
    lt_dirty = (uint16_t)((1u << LT_N) - 1u);
    ed_dump_end = 1;
}

/* the scenes: an order from the editor (block 11) */
static void scene_cmd(uint32_t cmd, uint32_t v)
{
    int ok = 0;
    switch (cmd) {
    case SN_CUR: ok = scene_go(v); break;
    case SN_ADD: ok = scene_add(); break;
    case SN_DELETE: ok = scene_delete(v); break;
    case SN_COPY: ok = scene_copy(v); break;
    case SN_SAME: ok = scene_same(v >> 4, v & 15u); break;
    }
    if (!ok) {                                  /* refused: how it is */
        ed_mark(FX_SCENE, SN_CUR);
        ed_mark(FX_SCENE, SN_COUNT);
    }
}

/* the store: a command from the editor (block 7) */
static void store_cmd(uint32_t cmd, uint32_t v)
{
    int ok = 1;
    switch (cmd) {
    case SC_PRESET_LOAD: ok = st_preset_load(v); break;
    case SC_PRESET_SAVE: ok = st_preset_save(v); break;
    case SC_PRESET_DELETE: ok = st_preset_delete(v); break;
    case SC_MODEL_USE: ok = !nam_receiving && st_model_use(v); break;
    case SC_MODEL_DELETE: ok = st_model_delete(v); break;
    case SC_MODEL_TARGET: st_model_target(v); break;
    case SC_IR_USE: ok = st_ir_use(v); break;
    case SC_IR_DELETE: ok = st_ir_delete(v); break;
    }
    if (!ok && !st_result)
        st_result = 2;
}

static int ed_cc(uint32_t cc, uint32_t v)
{
    uint32_t pkt = 0x0Bu | (0xB0u | ED_CH) << 8 | (cc & 0x7Fu) << 16 | (v & 0x7Fu) << 24;
    return ed_link == L_BLE ? gx_ble_send(pkt) : midi_out_try(pkt);
}

static void ed_stat(uint32_t p)             /* (room for 4) */
{
    stats_dirty &= ~(1ull << p);
    ed_cc(CC_BLOCK, FX_STATS);
    ed_cc(CC_PARAM, p);
    ed_cc(CC_DATA_MSB, stats[p] >> 7);
    ed_cc(CC_DATA_LSB, stats[p] & 0x7Fu);
}

static void ed_send(void)                   /* a few messages a call, while the out ring has room */
{
    uint32_t b, p;
    if (ed_room() < 8u)
        return;
    if (ed_hello) {
        ed_cc(CC_HELLO, ED_VERSION);
        ed_cc(CC_PUT, 1);
        if (ed_link == L_BLE)
            ed_cc(CC_PACKET, gx_ble_packet_max() / 2u);
        ed_hello = 0;
        return;
    }
    if (stats_dirty & TUNER_BITS) {   /* a tuner reading, whole and before all the rest */
        if (ed_room() < 12u)
            return;
        for (p = ST_TUNER; p < ST_TUNER + 3u; p++) ed_stat(p);
        return;
    }
    if (nam_result) {
        ed_cc(CC_NAM_RESULT, nam_result);
        nam_result = 0;
        ed_mark(FX_NAM, NAM_LOADED);
        return;
    }
    if (st_ir_ask) {
        ed_cc(CC_IR_PAGE, st_ir_ask);
        st_ir_ask = 0;
        return;
    }
    if (st_applied) {                           /* a preset or a model's settings changed parameters */
        st_applied = 0;
        ed_all_params();
    }
    if (fs_dirty) {                             /* the footswitches' settings, block 8 */
        uint32_t q = 0;
        while (!(fs_dirty >> q & 1u)) q++;
        fs_dirty &= (uint16_t)~(1u << q);
        ed_cc(CC_BLOCK, FX_SWITCHES_BLOCK);
        ed_cc(CC_PARAM, q);
        ed_cc(CC_DATA_MSB, fs_cfg[q] >> 7);
        ed_cc(CC_DATA_LSB, fs_cfg[q] & 0x7Fu);
        return;
    }
    if (lt_dirty) {                             /* the lights' settings, block 24 */
        uint32_t q = 0;
        while (!(lt_dirty >> q & 1u)) q++;
        lt_dirty &= (uint16_t)~(1u << q);
        ed_cc(CC_BLOCK, FX_LIGHTS_BLOCK);
        ed_cc(CC_PARAM, q);
        ed_cc(CC_DATA_MSB, lt_cfg[q] >> 7);
        ed_cc(CC_DATA_LSB, lt_cfg[q] & 0x7Fu);
        return;
    }
    if (st_dir_dirty | st_ir_dirty) {                         /* a directory entry: CC 24 id, CC 25 its name's characters, CC 26 */
        static char name[ST_NAME];
        static uint8_t id, at, live;
        if (ed_room() < 24u)
            return;
        if (!live) {
            const uint32_t d = st_dir_dirty ? st_dir_dirty : st_ir_dirty;
            uint32_t bit = 0;
            while (!(d >> bit & 1u)) bit++;
            id = (uint8_t)(!st_dir_dirty ? 96u + bit : bit < 16u ? bit : 64u + bit - 16u);
            live = (uint8_t)(1u + st_entry(id, name));
            at = 0;
            ed_cc(CC_ENTRY, id);
        }
        while (live == 2u && at < ST_NAME && name[at] && ed_room() >= 2u)
            ed_cc(CC_CHAR, (uint32_t)name[at++]);
        if (live == 1u || at >= ST_NAME || !name[at]) {
            ed_cc(CC_ENTRY_END, live - 1u);
            if (id >= 96u) st_ir_dirty &= (uint8_t)~(1u << (id - 96u));
            else st_dir_dirty &= ~(1u << (id < 64u ? id : id - 64u + 16u));
            live = 0;
        }
        return;
    }
    if (st_cur_dirty) {
        st_cur_dirty = 0;
        ed_cc(CC_CUR_PRESET, st_cur_preset);
        ed_cc(CC_CUR_MODEL, st_cur_model);
        ed_cc(CC_CUR_IR, st_cur_ir);
        return;
    }
    if (st_result) {
        ed_cc(CC_STORE_RESULT, st_result);
        st_result = 0;
        return;
    }
    if (ed_get.on && !st_busy()) {              /* a page of an object: 7 bytes in 8 messages, and at its end the sum */
        uint8_t d[49];
        uint32_t i, n = 256u - ed_get.at < sizeof d ? 256u - ed_get.at : sizeof d;
        if (ed_room() < 58u)
            return;
        if (!st_get(ed_get.id, ed_get.pg, ed_get.at, d, n)) {
            ed_cc(CC_GET, ed_get.id);
            ed_get.on = 0;
            return;
        }
        ed_get.at += (uint16_t)n;
        for (i = 0; i < n || (ed_get.at == 256u && ed_get.bits); i++) {
            if (i < n) { ed_get.acc |= (uint32_t)d[i] << ed_get.bits; ed_get.bits += 8u; }
            do {
                ed_cc(CC_IR_DATA, ed_get.acc & 0x7Fu);
                ed_get.sum += ed_get.acc & 0x7Fu;
                ed_get.acc >>= 7;
                ed_get.bits = ed_get.bits > 7u ? ed_get.bits - 7u : 0u;
            } while (ed_get.bits >= 7u);
        }
        if (ed_get.at == 256u) {
            ed_cc(CC_GET_PAGE, ed_get.sum & 0x7Fu);
            ed_get.on = 0;
        }
        return;
    }
    for (b = 0; b < FX_BLOCKS; b++)
        for (p = 0; p < fx_nparams[b]; p++)
            if (ed_dirty[b] & (1u << p)) {
                uint32_t v = fx_p[b][p];
                ed_dirty[b] &= ~(1u << p);
                ed_cc(CC_BLOCK, b);
                ed_cc(CC_PARAM, p);
                ed_cc(CC_DATA_MSB, v >> 7);
                ed_cc(CC_DATA_LSB, v & 0x7Fu);
                return;
            }
    {                                           /* a view frame, behind the parameters, as the ring has room */
        static uint32_t at;
        const uint8_t *f;
        uint32_t len = view_frame(&f);
        if (len) {
            if (at == 0u) ed_cc(CC_VIEW, view_which());   /* (again if the ring filled before the first value: harmless) */
            while (at < len && ed_room() >= 2u) ed_cc(CC_VIEW_DATA, f[at++]);
            if (at >= len) { at = 0; view_sent(); }
            return;
        }
    }
    if (ed_dump_end) {
        ed_cc(CC_DUMP, 2);
        ed_dump_end = 0;
        return;
    }
    for (p = 0; p < STATS_N && ed_room() >= 24u; p++)   /* the meters, leaving room for what matters more */
        if (stats_dirty >> p & 1u) ed_stat(p);
}

extern uint32_t _bss_end[];
static void stats_update(uint32_t now_ms)
{
    static uint32_t last_ms, last_t, tuner_last;
    uint32_t t = fm1_ticks(), span, b, f, sum, peak, blk[FX_BLOCKS];
    if (tuner_seq != tuner_last) {              /* the tuner: each new reading at once */
        uint32_t chz = tuner_chz;
        tuner_last = tuner_seq;
        stats[ST_TUNER] = (uint16_t)(chz >> 14 & 0x3FFFu);
        stats[ST_TUNER + 1u] = (uint16_t)(chz & 0x3FFFu);
        stats[ST_TUNER + 2u] = (uint16_t)(tuner_last & 0x3FFFu);
        if (ed_live)
            stats_dirty |= TUNER_BITS;
    }
    if (now_ms - last_ms < 500u)
        return;
    last_ms = now_ms;
    span = t - last_t;
    last_t = t;
    f = irq_save();
    sum = audio_ticks; peak = audio_peak;
    audio_ticks = audio_peak = 0;
    for (b = 0; b < FX_BLOCKS; b++) {
        blk[b] = fx_block_ticks[b];
        fx_block_ticks[b] = 0;
    }
    irq_restore(f);
    if (!span) return;
    stats[0] = (uint16_t)((uint64_t)sum * 1000u / span);
    stats[1] = (uint16_t)((uint64_t)peak * 1000u / BLOCK_TICKS);
    /* in use: everything but the blocks' pool, plus what the chain holds of it */
    stats[2] = (uint16_t)(((uint32_t)(uintptr_t)_bss_end - 0x01C08000u - fx_pool_bytes() + fx_pool_used() + 1023u) / 1024u);
    stats[3] = (uint16_t)(((uint32_t)(uintptr_t)_guard0 - 0x01C08000u) / 1024u);
    stats[4] = (uint16_t)(load.late > 16383u ? 16383u : load.late);
    stats[5] = (uint16_t)(!fx_p[FX_GLOBAL][G_CPU1] ? 0u : fm1_cpu1_on ? 1u : 2u);
    stats[6] = (uint16_t)((fx_pool_used() + 1023u) / 1024u);
    stats[7] = (uint16_t)(fx_pool_bytes() / 1024u);
    stats[ST_OVERLOAD] = (uint16_t)(overloads > 16383u ? 16383u : overloads);
    stats[ST_OVERLOAD + 1u] = wdt_boot;
    for (b = 1; b < FX_BLOCKS; b++) {
        uint32_t c = b <= 16u ? ST_CPU_B + b : b <= 18u ? ST_HI_B + b : b <= 20u ? ST_HI_B + 2u + b : b == 21u ? 56u : 2u * b + 13u;
        uint32_t m = b <= 16u ? ST_MEM_B + b : b <= 18u ? ST_HI_B + 2u + b : b <= 21u ? ST_HI_B + 4u + b : 2u * b + 14u;
        stats[c] = (uint16_t)((uint64_t)blk[b] * 1000u / span);
        stats[m] = (uint16_t)((fx_bytes(b) + 1023u) / 1024u);
    }
    if (ed_live)
        stats_dirty |= ((1ull << STATS_N) - 1u) & ~TUNER_BITS;
}

static uint32_t listen_ms;                      /* when the editor last asked to listen */
static void ed_message(uint32_t link, uint32_t pkt)
{
    uint32_t st = (pkt >> 8) & 0xFFu, cc = (pkt >> 16) & 0x7Fu, v = pkt >> 24;
    if (st != (0xB0u | ED_CH))
        return;
    if (link != ed_link) {
        if (cc == CC_VIEW || (cc == CC_LISTEN && !v))                      /* (asked again every second by an open page: not a use of it) */
            return;
        ed_get.on = 0;
        ed_link = (uint8_t)link;                /* the other editor from now on: with the state as it is */
        ed_dump();
    }
    switch (cc) {
    case CC_NAM_BEGIN: case CC_NAM_DATA: case CC_NAM_END: nam_rx(cc, v); break;
    case CC_IR_BEGIN: st_ir_begin(v); break;
    case CC_IR_DATA: st_ir_data(v); break;
    case CC_IR_PAGE: st_ir_page(v); break;
    case CC_PUT: st_put(v, 0); break;
    case CC_GET: ed_get.id = (uint8_t)v; break;
    case CC_GET_PAGE:
        ed_get.pg = (uint8_t)v;
        ed_get.bits = 0; ed_get.at = 0;
        ed_get.acc = ed_get.sum = 0;
        ed_get.on = 1;
        break;
    case CC_BLOCK: ed_rx[link].block = (uint8_t)v; break;
    case CC_PARAM: ed_rx[link].param = (uint8_t)v; break;
    case CC_DATA_MSB: ed_rx[link].msb = (uint8_t)v; break;
    case CC_CHAR: st_name_char(v); break;
    case CC_NAME_CLEAR: st_name_clear(); break;
    case CC_DATA_LSB: {
        const uint32_t block = ed_rx[link].block, param = ed_rx[link].param, val = (uint32_t)ed_rx[link].msb << 7 | v;
        if (block == FX_STORE) {
            store_cmd(param, val);
            break;
        }
        if (block == FX_SWITCHES_BLOCK) {
            if (!fs_set(param, val) && param < FS_PARAMS)
                fs_dirty |= (uint16_t)(1u << param);    /* refused: the value that stands */
            break;
        }
        if (block == FX_LIGHTS_BLOCK) {
            if (!lt_set(param, val) && param < LT_N)
                lt_dirty |= (uint16_t)(1u << param);
            break;
        }
        if (block == FX_SCENE) {
            scene_cmd(param, val);
            break;
        }
        if (block == FX_KNOBS) {
            if (!kn_set(param, val) && param < KN_N)
                ed_mark(block, param);
            break;
        }
        if (fx_set(block, param, val)) {
            if (block == FX_GLOBAL && param >= G_SLOT1 && param < G_SLOT1 + FX_SLOTS)
                ed_dirty[FX_GLOBAL] |= ((1u << FX_SLOTS) - 1u) << G_SLOT1;   /* (a swap) */
            if (block == FX_GLOBAL && param == G_HUM && st_cfg_flags != !val) {
                st_cfg_flags = !val;            /* kept with the footswitches' settings, in every preset */
                fs_changed = 1;
            }
        } else if (block < FX_BLOCKS && param < fx_nparams[block]) {
            ed_mark(block, param);              /* refused: tell the editor the value that stands */
        }
        break;
    }
    case CC_DUMP:
        if (v == 1u) ed_dump();
        break;
    case CC_VIEW: view_watch(v, ed_now_ms); break;
    case CC_LISTEN: mfx_listen = (uint8_t)v; listen_ms = ed_now_ms; break;
    }
}

static void ed_receive(void)
{
    uint32_t pkt;
    while (mi_r != mi_w) {
        pkt = midi_in_q[mi_r % MQ];
        RING_PUBLISH();
        mi_r++;
        ed_message(L_USB, pkt);
    }
    while (gx_ble_receive(&pkt))
        ed_message(L_BLE, pkt);
    if (mfx_listen && ed_now_ms - listen_ms > 3000u)
        mfx_listen = 0;                         /* the editor went away */
    if (ed_link == L_BLE && !gx_ble_connected())
        ed_link = L_USB;                        /* the phone left */
}

/* ---- knobs, footswitches ---- */
static uint32_t held[KNOBS + 1u], last_volume = 0xFFFFu;   /* (knob 1's first reading sets the volume) */
static volatile int32_t peak_in, peak_out;
static volatile int32_t light_peak;             /* the output's, since the lights last looked */

static int fx_ok;                               /* 0: a block's memory size disagrees with the pool (the status line says) */

static void app_init(void)
{
    fx_ok = fx_init() && scene_init();
    fs_defaults();
    st_cfg_boot(fs_cfg, sizeof fs_cfg);         /* the saved footswitch settings, if any */
    fs_changed = 0;
    lt_defaults();
    {
        uint8_t b[LT_BYTES];
        if (st_light_boot(b)) lt_unpack(b);
    }
    fx_p[FX_GLOBAL][G_HUM] = !(st_cfg_flags & 1u);
    st_boot();                                  /* (before the audio: the last preset's parameters) */
    if (GX_DBG[DBG_P3RST] & 4u) {               /* the watchdog reset us (P3 reset source, kept by the runtime
                                                 * before .bss is cleared): start with NAM off, in case it was that */
        wdt_boot = 1;
        fx_p[FX_NAM][P_ON] = 0;
    }
}

static int32_t mag(int32_t v) { return v < 0 ? -v : v; }
static uint32_t over_run;

static void app_audio(const int32_t *in, int32_t *out, uint32_t frames)
{
    uint32_t i;
    int32_t pi = peak_in, po = 0;
    uint32_t t0 = fm1_ticks(), dt;
    fx_process(in, out, frames);
    dt = fm1_ticks() - t0;
    audio_ticks += dt;
    /* the overload guard: three blocks in a row past 90 % of the block's time leave nothing for the main loop
     * (USB, the editor, the watchdog): NAM goes off, and if that was not it, every block */
    if (dt > BLOCK_TICKS * 9u / 10u) {
        if (++over_run >= 3u) {
            uint32_t b;
            over_run = 0;
            if (fx_p[FX_NAM][P_ON])
                fx_p[FX_NAM][P_ON] = 0;
            else
                for (b = FX_OD; b < FX_BLOCKS; b++)
                    if (FX_IS_BLOCK(b)) fx_p[b][P_ON] = 0;
            overloads++;
        }
    } else
        over_run = 0;
    if (dt > audio_peak) audio_peak = dt;
    for (i = 0; i < frames; i++) {
        if (mag(in[2 * i]) > pi) pi = mag(in[2 * i]);
        if (mag(out[2 * i]) > po) po = mag(out[2 * i]);
    }
    peak_in = pi;
    if (po > peak_out) peak_out = po;
    if (po > light_peak) light_peak = po;
}

void fs_mark(uint32_t block, uint32_t param) { ed_mark(block, param); }

/* ---- the tuner on the pedal: the note on the display (a dot for a sharp); out of tune, the knob
 * LEDs, whose colours are fixed, all dark but one, the needle (15 steps over +-50 cents; the middle one is left for in
 * tune, so the needle always tells flat from sharp); in tune, all dark. The footswitch LEDs and the indicator over the display are red out
 * of tune and green in tune: within 3 cents, and until it is more than 5 off. With no note, a dash and all the LEDs
 * dark. Integers only. ---- */
#define TUNE_IN 3
#define TUNE_OUT 5
static enum { TUNE_NONE, TUNE_RED, TUNE_GREEN } tune_state;   /* (panel_poll's, for leds_poll) */
static const uint8_t tg_note_seg[12] = {0x77, 0xF7, 0x7C, 0x39, 0xB9, 0x5E, 0xDE, 0x79, 0x71, 0xF1, 0x3D, 0xBD};  /* A..G# */
static const uint32_t tg_note_chz[12] = {44000, 46616, 49388, 52325, 55437, 58733, 62225, 65926, 69846, 73999,
                                         78399, 83061};   /* A4..G#5, hundredths of a hertz */
static uint32_t tuner_panel_word(uint32_t f)
{
    uint32_t k, best = 0, in_tune;
    int32_t c, bc = 1000, p;
    if (!f) {
        tune_state = TUNE_NONE;
        return 0x40u << 16;
    }
    while (f < 42747u) f *= 2u;                 /* into the octave A4 - 50 cents .. A5 - 50 cents */
    while (f >= 85494u) f /= 2u;
    for (k = 0; k < 12u; k++) {                 /* cents = 1200 log2(f / fk) ~ 3462 (f - fk) / (f + fk) */
        c = 3462 * ((int32_t)f - (int32_t)tg_note_chz[k]) / (int32_t)(f + tg_note_chz[k]);
        if ((c < 0 ? -c : c) < (bc < 0 ? -bc : bc)) { bc = c; best = k; }
    }
    p = 7 + (bc * 7 + (bc < 0 ? -25 : 25)) / 50;   /* step 0..14 */
    if (p == 7) p = bc < 0 ? 6 : 8;
    if (p < 0) p = 0;
    if (p > 14) p = 14;
    c = bc < 0 ? -bc : bc;
    in_tune = c <= (tune_state == TUNE_GREEN ? TUNE_OUT : TUNE_IN);
    tune_state = in_tune ? TUNE_GREEN : TUNE_RED;
    return (uint32_t)tg_note_seg[best] << 16 |
           (in_tune ? TG_PANEL_GREEN : TG_PANEL_RED | 1u << p);
}

/* the display out of the tuner: the preset loaded, 1..9 then A b C d E F (presets 0..14), a dash with none (the
 * knob LEDs: lights_poll). After a change of scene, its number (1..4) with the dot for a moment */
static const uint8_t tg_digit_seg[16] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
                                         0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};   /* 0..9, A b C d E F */
#define SCENE_SHOW_MS 1200u
static uint32_t preset_panel_word(uint32_t now_ms)
{
    static uint32_t since;
    static uint8_t moves, showing;
    const uint32_t p = st_cur_preset;
    if (moves != scene_moves) {
        moves = scene_moves;
        since = now_ms;
        showing = 1;
    }
    if (showing && now_ms - since < SCENE_SHOW_MS)
        return (0x80u | tg_digit_seg[fx_p[FX_SCENE][SN_CUR] + 1u]) << 16;
    showing = 0;
    return (uint32_t)(p < ST_PRESETS ? tg_digit_seg[p + 1u] : 0x40u) << 16;
}

static uint32_t knob_lights;                    /* the knob LEDs out of the tuner, and what lets them light */
static void panel_poll(uint32_t now_ms)
{
    static uint32_t shown = TG_PANEL_BOOT;
    uint32_t w = fx_p[FX_GLOBAL][G_TUNER] ? tuner_panel_word(tuner_chz) : preset_panel_word(now_ms) | knob_lights;
    if (w != shown) {
        shown = w;
        gx_panel(w);
    }
}

/* ---- the footswitch LEDs: each switch shows what its tap does. A block: its colour in the editor, bright while on,
 * faint while off; the mute: red while muted; a preset change: white, bright on the preset it calls; tap tempo:
 * yellow; the tuner: cyan; a scene: its colour, bright while in use (dark if the preset has no such scene); the next or
 * the previous scene: the colour of the one in use; nothing: dark. The colours, the brightness and the animations can be
 * changed in the editor (fx_light.c). While tuning, all red or green (dark with no note). ---- */
static const uint8_t block_rgb[FX_BLOCKS][3] = {
    [FX_OD] = {0xE0, 0x80, 0x3A}, [FX_DLY] = {0x3A, 0x9B, 0xE0}, [FX_RV] = {0x9A, 0x6B, 0xE0},
    [FX_NAM] = {0xD4, 0xB1, 0x3A}, [FX_PITCH] = {0x3A, 0xC0, 0xB0}, [FX_IR] = {0xB0, 0x8A, 0x62}, [FX_LOFI] = {0xE0, 0x7A, 0x9A}, [FX_GATE] = {0x8F, 0xBF, 0x5A}, [FX_FUZZ] = {0xE0, 0x56, 0x3A},
    [FX_EQ] = {0xC9, 0xC3, 0x6A}, [FX_DERESO] = {0x6A, 0xD0, 0xC9}, [FX_COMP] = {0xB8, 0x5C, 0xC8}, [FX_TS] = {0x3F, 0xB5, 0x4F}, [FX_SAT] = {0xD0, 0x5A, 0x86},
};
static const uint8_t scene_rgb[SCENES][3] = {{0x00, 0xFF, 0x30}, {0xFF, 0x70, 0x00}, {0x00, 0x50, 0xFF}, {0xFF, 0x00, 0x90}};
#define LED_TUNE 0x60u                          /* brighter: the knob LEDs' light leaks into the rings */
#define LIGHT_MS 20u                            /* the animations' step */
static uint8_t ring_lights[TG_LEDS * 3u];       /* the rings out of the tuner */

typedef char light_check[LT_LEDS == TG_LEDS && LT_SWITCHES == FS_SWITCHES && LT_KNOBS == GX_KNOBS ? 1 : -1];
static void lights_poll(uint32_t now_ms)
{
    static uint32_t last;
    uint8_t c[FS_SWITCHES][3];
    uint32_t sw, i, on = 0, peak, v = fx_p[FX_DLY][DLY_TIME];
    if (now_ms - last < LIGHT_MS)
        return;
    last = now_ms;
    peak = (uint32_t)light_peak;
    light_peak = 0;
    lt_tick(now_ms, peak, 40u + 1140u * (v * v / 1023u) / 1023u);   /* (the delay's time, fx_chain.c) */
    /* the knob LEDs need the indicator's bit (gx_board.h): steady, or it would blink with them */
    knob_lights = lt_cfg[LT_K_ANIM] == LK_OFF ? 0u : lt_knobs(kn_mask()) | TG_PANEL_GREEN;
    for (sw = 0; sw < FS_SWITCHES; sw++) {
        static const uint8_t red[3] = {0xFF, 0, 0}, white[3] = {0xC0, 0xC0, 0xC0}, yellow[3] = {0xFF, 0xC0, 0}, cyan[3] = {0, 0xC0, 0xFF};
        const uint32_t a = fs_cfg[sw * FG_N + FG_TAP], t = a >> 7, arg = a & 0x7Fu;
        const uint8_t *rgb = 0;
        uint32_t lit = 0;
        if ((t == FA_TOGGLE || t == FA_MOMENTARY) && FX_IS_BLOCK(arg)) {
            rgb = block_rgb[arg];
            lit = fx_p[arg][P_ON] != 0;
        } else if (t == FA_MUTE || t == FA_MUTE_MOM) {
            rgb = red;
            lit = fx_p[FX_GLOBAL][G_MUTE] != 0;
        } else if (t == FA_PRESET_NEXT || t == FA_PRESET_PREV || t == FA_PRESET) {
            rgb = white;
            lit = t == FA_PRESET && arg == st_cur_preset;
        } else if (t == FA_TAP_TEMPO) {
            rgb = yellow;
        } else if (t == FA_TUNER) {
            rgb = cyan;
        } else if (t == FA_SCENE || t == FA_SCENE_NEXT || t == FA_SCENE_PREV) {
            const uint32_t now = fx_p[FX_SCENE][SN_CUR], s = t == FA_SCENE ? arg : now;
            if (s < fx_p[FX_SCENE][SN_COUNT]) {
                rgb = scene_rgb[s];
                lit = s == now;
            }
        }
        for (i = 0; i < 3u; i++) c[sw][i] = rgb ? rgb[i] : 0u;
        on |= lit << sw;
    }
    lt_rings((const uint8_t (*)[3])c, on, ring_lights);
}

static void leds_poll(void)
{
    static uint8_t shown[TG_LEDS * 3u], sent;
    uint8_t want[TG_LEDS * 3u];
    uint32_t i;
    for (i = 0; i < sizeof want; i++)
        want[i] = !fx_p[FX_GLOBAL][G_TUNER] ? ring_lights[i] :
                  (tune_state == TUNE_RED && i % 3u == 0u) || (tune_state == TUNE_GREEN && i % 3u == 1u) ? LED_TUNE : 0u;
    for (i = 0; i < sizeof want && want[i] == shown[i]; i++)
        ;
    if ((i < sizeof want || !sent) && tg_leds(want) == 0) {
        for (i = 0; i < sizeof want; i++) shown[i] = want[i];
        sent = 1;
    }
}

static void app_poll(uint32_t now_ms)
{
    static uint32_t settled, fs_since;
    uint32_t sw = gx_in.switches, i;
    fs_poll((sw & GX_SW_A ? 1u : 0u) | (sw & GX_SW_B ? 2u : 0u) | (sw & GX_SW_C ? 4u : 0u) | (sw & GX_SW_D ? 8u : 0u),
            now_ms);
    if (fs_changed | lt_changed) {              /* the footswitches' and the lights' settings: saved 1.5 s after the last change */
        fs_changed = lt_changed = 0;
        fs_since = now_ms | 1u;
    }
    if (fs_since && now_ms - fs_since >= 1500u) {
        fs_since = 0;
        {
            uint8_t b[LT_BYTES];
            lt_pack(b);
            st_light_save(b);
        }
        st_cfg_save(fs_cfg, sizeof fs_cfg);
    }
    if (!settled && now_ms > 300u)
        settled = 1;
    for (i = 0; settled && i <= KNOBS; i++) {
        const uint32_t v = gx_knob_steady(&held[i], gx_in.knob[i]);
        if (i)
            kn_turn(i - 1u, v);                 /* what the preset says (fx_knob.c) */
        else if (v != last_volume) {            /* knob 1: always the volume */
            last_volume = v;
            fx_set(FX_GLOBAL, G_VOLUME, v);
            ed_mark(FX_GLOBAL, G_VOLUME);
        }
    }
    {
        static uint32_t seen;
        if (overloads != seen) {                /* the guard switched blocks off: the editor shows it */
            seen = overloads;
            ed_all_params();
        }
    }
    fx_poll(now_ms);
    lights_poll(now_ms);
    panel_poll(now_ms);
    leds_poll();
    stats_update(now_ms);
    ed_now_ms = now_ms;
    gx_ble_poll();
    view_poll(now_ms);
    ed_receive();
    ed_send();
    st_poll();
}

static int app_command(const char *line, uint32_t n)
{
    if (line[0] == 'h' && n == 1u) {
        gx_puts("tankg_fx: q status line off / on, b Bluetooth off / on\r\n");
        return 0;
    }
    if (n == 1u && line[0] == 'q') { gx_quiet ^= 1; return 1; }
    if (n == 1u && line[0] == 'b') { gx_ble_on(gx_ble.state == GB_UP); return 1; }
    return 0;
}

static void app_status(void)
{
    uint32_t s;
    char chain[FX_SLOTS * 3u + 8u], *c = chain;
    for (s = 0; s < FX_SLOTS; s++) {            /* chain=4.1.0.. : the block in each slot */
        uint32_t b = fx_p[FX_GLOBAL][G_SLOT1 + s];
        if (b >= 10u) *c++ = (char)('0' + b / 10u);
        *c++ = (char)('0' + b % 10u);
        *c++ = s + 1u < FX_SLOTS ? '.' : ' ';
    }
    *c = 0;
    if (fx_p[FX_PAR][PAR_A] | fx_p[FX_PAR][PAR_B]) {   /* the slots in each parallel path */
        gx_putd("par_a=", fx_p[FX_PAR][PAR_A]);
        gx_putd("par_b=", fx_p[FX_PAR][PAR_B]);
    }
    if (!fx_ok)
        gx_puts("fx: POOL SIZE MISMATCH ");
    gx_puts("chain=");
    gx_puts(chain);
    gx_putd("ram_kib=", stats[2]);
    gx_putd("preset=", st_cur_preset);
    gx_putd("scene=", fx_p[FX_SCENE][SN_CUR] + 1u);
    gx_putd("scenes=", fx_p[FX_SCENE][SN_COUNT]);
    gx_putd("model=", st_cur_model);
    gx_putd("st_busy=", (uint32_t)st_busy());
    gx_putd("st_steps=", st_steps);
    gx_putd("st_max_us=", st_max_us);
    gx_putd("od=", fx_p[FX_OD][P_ON]);
    gx_putd("dly=", fx_p[FX_DLY][P_ON]);
    gx_putd("rv=", fx_p[FX_RV][P_ON]);
    gx_putd("nam=", fx_p[FX_NAM][P_ON] + 2u * nam_loaded());
    gx_putd("ps=", fx_p[FX_PITCH][P_ON]);
    gx_putd("fx_avg_pm=", stats[0]);
    gx_putd("fx_peak_pm=", stats[1]);
    gx_putd("mute=", fx_p[FX_GLOBAL][G_MUTE]);
    gx_putd("pool_kib=", stats[6]);
    gx_putd("overloads=", overloads);
    gx_putd("wdt_boot=", wdt_boot);
    gx_putd("cpu1=", stats[5]);
    if (fx_p[FX_GLOBAL][G_TUNER])
        gx_putd("tuner_chz=", tuner_chz);
    gx_putd("hum=", fx_p[FX_GLOBAL][G_HUM]);
    gx_putd("hum_level_ppm=", hum_level);
    gx_putd("hum_open=", hum_open);
    gx_putd("vol=", fx_p[FX_GLOBAL][G_VOLUME]);
    gx_putd("peak_in=", (uint32_t)peak_in);
    gx_putd("peak_out=", (uint32_t)peak_out);
    peak_in = 0;
    peak_out = 0;
}
