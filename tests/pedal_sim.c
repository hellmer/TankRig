/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The pedal on a computer, for the editor's tests: the firmware's own chain, store and MIDI protocol (the part of main.c
 * that speaks it, cut out by the test as ed_protocol.inc) with a simulated flash. Standard input and output carry the
 * messages, two bytes each: the controller and its value. With an argument, over the Bluetooth link instead of USB.
 * With TONE in the environment something plays; if not, silence. TONE=resonance: buzzing notes, a new one every 0.3 s,
 * through a resonance of 12 dB, Q 8, at 3.2 kHz.
 * Built and run by tests/pedal_page.mjs. */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "fx_chain.h"
#include "fx_biquad.h"
#include "fx_ir.h"
#include "fx_knob.h"
#include "fx_nam.h"
#include "fx_scene.h"
#include "fx_store.h"
#include "fx_switch.h"
#include "fx_light.h"
#include "fx_tuner.h"
#include "fx_view.h"
#include "fx_multi.h"

static struct { uint32_t blocks, late; } load;
static uint32_t fm1_ticks(void)                 /* 24 MHz, of real time: the editor is slower than this program */
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 24000000u + (uint64_t)t.tv_nsec * 24u / 1000u);
}
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
#define BLOCK_TICKS 69000u
#define RING_PUBLISH() ((void)0)
#define MQ 64u                                  /* (the USB ring's size, bsp/chip/usb.c) */
static uint32_t fm1_cpu1_on, midi_in_q[MQ], mi_r, mi_w, bi_r, bi_w, bi_q[256], _bss_end[1];
static char _guard0[1];
static uint8_t obuf[4096];
static uint32_t ow, oroom;
static int ble;
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
static int put(uint32_t pkt)
{
    if (!oroom) return 0;
    oroom--;
    obuf[ow++] = (uint8_t)(pkt >> 16); obuf[ow++] = (uint8_t)(pkt >> 24);
    return 1;
}
static uint32_t midi_out_room(void) { return oroom; }
static int midi_out_try(uint32_t pkt) { return put(pkt); }
static uint32_t gx_ble_room(void) { return oroom; }
static int gx_ble_send(uint32_t pkt) { return put(pkt); }
static uint32_t gx_ble_packet_max(void) { return 182; }
static int gx_ble_connected(void) { return ble; }
static int gx_ble_receive(uint32_t *pkt) { if (bi_r == bi_w) return 0; *pkt = bi_q[bi_r++ % 256u]; return 1; }

static uint8_t flash[0x100000];
static int allowed(uint32_t off, uint32_t n) { return (off >= ST_LO && off + n <= ST_HI) || (off >= ST_CFG_LO && off + n <= ST_CFG_HI) || (off >= ST_IR_LO && off + n <= ST_IR_HI); }
int st_hw_step(uint32_t op, uint32_t off, const uint8_t *src, uint32_t n, uint32_t start)
{
    uint32_t i;
    if (!allowed(off, op ? n : 4096) || (op && ((off & 255) + n > 256 || (off & 4095) + n > 0xF00))) _exit(3);
    if (start) return 1;
    if (op) for (i = 0; i < n; i++) flash[off + i] &= src[i];
    else memset(flash + off, 0xFF, 4096);
    return 0;
}
int st_hw_read(uint32_t off, uint8_t *dst, uint32_t n) { if (!allowed(off, n)) _exit(3); memcpy(dst, flash + off, n); return 0; }
void st_hw_sync(void)
{
    static int32_t in[256], out[256];
    static uint32_t at;
    uint32_t n;
    if (getenv("TONE") && getenv("TONE")[0] == 'r')
        for (n = 0; n < 128u; n++, at++) {
            static const uint8_t note[8] = {0, 5, 3, 10, 7, 12, 2, 8};
            static struct bq res;
            static struct bq_st z;
            static double ph, low;
            if (res.b0 == 0.0f) res = bq_design(0, 3200.0f, 12.0f, 8.0f);
            ph += 82.4 * pow(2.0, note[at / 13000u % 8u] / 12.0) / 44118.0;
            ph -= floor(ph);
            low += 0.5 * (0.1 * (2.0 * ph - 1.0) - low);
            in[2 * n] = in[2 * n + 1] = (int32_t)(8388607.0 * bq_run(&res, &z, (float)low));
        }
    else if (getenv("TONE"))                         /* a -12 dBFS sine, 300 Hz */
        for (n = 0; n < 128u; n++, at++) in[2 * n] = in[2 * n + 1] = (int32_t)(2097152.0 * sin(at % 147u * 6.283185307 / 147.0));
    load.blocks++;
    fx_process(in, out, 128);
}

#include "ed_protocol.inc"
void fs_mark(uint32_t block, uint32_t param) { ed_mark(block, param); }

int main(int argc, char **argv)
{
    static uint8_t ib[2];
    uint32_t have = 0;
    (void)argv;
    ble = argc > 1;
    memset(flash, 0xFF, sizeof flash);
    if (!fx_init()) return 2;
    fs_defaults();
    lt_defaults();
    st_boot();
    fcntl(0, F_SETFL, O_NONBLOCK);
    for (;;) {
        uint32_t *w = ble ? &bi_w : &mi_w, *r = ble ? &bi_r : &mi_r;
        int idle = 1;
        while (*w - *r < MQ) {
            ssize_t n = read(0, ib + have, 1);
            if (n == 0) return 0;               /* the test ended */
            if (n < 0) { if (errno != EAGAIN) return 1; break; }
            idle = 0;
            if (++have < 2) continue;
            have = 0;
            (ble ? bi_q : midi_in_q)[*w % (ble ? 256u : MQ)] = 0x0Bu | 0xBFu << 8 | (uint32_t)ib[0] << 16 | (uint32_t)ib[1] << 24;
            ++*w;
        }
        fx_poll(ed_now_ms);                     /* (as app_poll) */
        view_poll(ed_now_ms);
        ed_receive();
        st_poll();
        st_hw_sync();
        {   /* (the turns go faster than real time; the meters must not) */
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            ed_now_ms = (uint32_t)((uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u);
        }
        stats_update(ed_now_ms);
        ow = 0; oroom = MQ;
        ed_send();
        if (ow) { if (write(1, obuf, ow) != (ssize_t)ow) return 1; }
        else if (idle && !st_busy()) usleep(500);
    }
}
