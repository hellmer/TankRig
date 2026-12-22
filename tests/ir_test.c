/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The cabinet (examples/tankg_fx/fx_ir.c) and its place in the flash (fx_store.c), on a computer with a simulated
 * flash: an upload as the editor sends it, the output against the convolution worked out directly in double, no added
 * latency, replacing, cutting short and deleting a response, presets, a restart, and no clicks.
 *   gcc -m32 -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/ir_test.c $(ls examples/tankg_fx/fx_*.c | grep -v view) \
 *      -lm -o /tmp/ir && /tmp/ir */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx_chain.h"
#include "fx_ir.h"
#include "fx_store.h"
#include "fx_switch.h"
#include "fx_view.h"

#define B 128
volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
static uint32_t ticks;
uint32_t fx_ticks(void) { return ticks; }
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
void fs_mark(uint32_t block, uint32_t param) { (void)block; (void)param; }
static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static float rnd(void) { return (float)rand() / (float)RAND_MAX * 2.0f - 1.0f; }

/* ---- the flash: a program only clears bits; each step has to be asked for twice (a suspend) ---- */
static uint8_t flash[0x100000];
static int outside;
static int allowed(uint32_t off, uint32_t n) { return (off >= ST_LO && off + n <= ST_HI) || (off >= ST_CFG_LO && off + n <= ST_CFG_HI) || (off >= ST_IR_LO && off + n <= ST_IR_HI); }
int st_hw_step(uint32_t op, uint32_t off, const uint8_t *src, uint32_t n, uint32_t start)
{
    uint32_t i;
    if (!allowed(off, op ? n : 4096) || (op && ((off & 255) + n > 256 || (off & 4095) + n > 0xF00))) { outside = 1; return -1; }
    if (start) return 1;
    if (op) for (i = 0; i < n; i++) flash[off + i] &= src[i];
    else memset(flash + off, 0xFF, 4096);
    return 0;
}
int st_hw_read(uint32_t off, uint8_t *dst, uint32_t n) { if (!allowed(off, n)) { outside = 1; return -1; } memcpy(dst, flash + off, n); return 0; }
/* the audio goes on while the main loop works */
#define N (B * 1200)
static float in[N], out[N];
static int at;
void st_hw_sync(void)
{
    int32_t a[2 * B], b[2 * B];
    int i;
    ticks += 69000;
    for (i = 0; i < B; i++) a[2 * i] = a[2 * i + 1] = at < N ? (int32_t)lrintf(8388607.0f * in[at + i]) : 0;
    fx_process(a, b, B);
    for (i = 0; at < N && i < B; i++) out[at + i] = (float)b[2 * i] / 8388607.0f;
    if (at < N) at += B;
}
static void turn(int n) { while (n--) { st_poll(); st_hw_sync(); } }

/* ---- the editor's side ---- */
static uint32_t crc(uint32_t c, const uint8_t *p, int n) { int i; while (n--) for (c ^= *p++, i = 0; i < 8; i++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1; return c; }
static void w32(uint8_t *p, uint32_t v) { int i; for (i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static void send_page(const uint8_t *p, int spoil)
{
    uint32_t sum = 0, i, acc = 0, n = 0;
    for (i = 0; i < 256; i++) {
        for (acc |= (uint32_t)p[i] << n, n += 8; n >= 7; n -= 7, acc >>= 7) { sum += acc & 127; st_ir_data(acc & 127); }
    }
    if (n) { sum += acc & 127; st_ir_data(acc & 127); }
    st_ir_page((sum + (uint32_t)spoil) & 127);
}
static int32_t h24[IR_MAX];
/* 4 saved, 2 refused, 0 cut off after `pages` pages */
static int upload(uint32_t k, int len, float gain, const char *name, int pages, int spoil)
{
    static uint8_t b[256 * 50];
    double l1 = 0;
    int i, pg = 0;
    memset(b, 0, sizeof b);
    memcpy(b, "TGI1", 4);
    for (i = 0; i < len; i++) {
        b[256 + 3 * i] = (uint8_t)h24[i]; b[257 + 3 * i] = (uint8_t)(h24[i] >> 8); b[258 + 3 * i] = (uint8_t)(h24[i] >> 16);
        l1 += abs(h24[i]);
    }
    w32(b + 8, (uint32_t)len); w32(b + 12, (uint32_t)ceil(l1 / 4096.0));
    memcpy(b + 16, &gain, 4);
    memcpy(b + 20, name, strlen(name));
    w32(b + 4, ~crc(crc(0xFFFFFFFFu, b + 8, 28), b + 256, 3 * len));
    if (!st_ir_begin(k)) return st_ir_ask;
    for (i = 0; i < 20000; i++) {
        turn(1);
        if (st_ir_ask == 1) {
            st_ir_ask = 0;
            if (pg == pages) return 0;
            send_page(b + 256 * pg, spoil == pg + 1);
            pg++;
        } else if (st_ir_ask) { int r = st_ir_ask; st_ir_ask = 0; return r; }
    }
    return -1;
}

/* the largest difference between out and the direct convolution of in with h, over [from, to), against out's peak */
static double error(int from, int to, int len, double gain)
{
    double worst = 0, top = 0;
    int n, i;
    for (n = from; n < to; n++) {
        double y = 0;
        for (i = 0; i < len && i <= n; i++) y += h24[i] / 8388608.0 * in[n - i];
        y *= gain;
        worst = fmax(worst, fabs(y - out[n])); top = fmax(top, fabs(y));
    }
    return 20 * log10(worst / top);
}
static void cab(int len)                        /* something like one: noise that dies away */
{
    int i;
    for (i = 0; i < len; i++) h24[i] = (int32_t)(8388607.0 * exp(-7.0 * i / len) * rnd());
    h24[0] = 8388607;
}
static void play(float level) { int i; at = 0; for (i = 0; i < N; i++) in[i] = level * rnd(); }
static double click(int from, int to) { double t = 0; int n; for (n = from + 1; n < to; n++) t = fmax(t, fabs(out[n] - out[n - 1])); return t; }

int main(void)
{
    static const int lens[] = {1, 100, 128, 129, 1000, 2048, 3750, 4096};
    uint8_t chain[FX_SLOTS] = {FX_IR};
    char what[200], name[16];
    unsigned k;
    int i;
    memset(flash, 0xFF, sizeof flash);
    check(fx_init(), "the memory sizes agree");
    fs_defaults();
    st_boot();
    fx_set(FX_GLOBAL, G_HUM, 0);                /* (it shuts the input in silence: not what this measures) */
    check(fx_set_chain(chain, 0, 0) && fx_set(FX_IR, P_ON, 1), "the cabinet in the chain");
    printf("     %u KiB of %u\n", (unsigned)((ir_bytes + 1023) / 1024), (unsigned)(fx_pool_bytes() / 1024));
    play(0.02f); turn(40);
    for (i = B * 20, k = 0; i < B * 30; i++) if (fabsf(out[i] - in[i]) > 1e-6f) k = 1;
    check(!k, "with no response the signal passes");
    for (k = 0; k < 8; k++) {
        double e;
        cab(lens[k]);
        i = upload(k, lens[k], 0.05f, "Mesa 4x12", 99, 0);
        play(0.3f); turn(400);
        e = error(B * 200, B * 220, lens[k], 0.05);
        snprintf(what, sizeof what, "response of %d samples: saved, exact and with no latency (error %.0f dB)", lens[k], e);
        check(i == 4 && st_cur_ir == k && ir_have == k && e < -100, what);
    }
    /* (k = 7 is the one in h24) */
    fx_set(FX_IR, IR_LEVEL, 512 + 128);
    play(0.05f); turn(100);
    check(error(B * 60, B * 70, 4096, 0.05 * pow(10, 6 / 20.0)) < -80, "level: +6 dB");
    fx_set(FX_IR, IR_LEVEL, 512);
    check(upload(7, 4096, 0.05f, "Bad", 99, 5) == 2 && st_cur_ir == ST_NONE && !st_entry(103, name), "a page that arrives wrong: refused, the place empty");
    check(upload(6, 3750, 0.05f, "Cut", 0, 0) == 0, "an upload cut off before the header");
    turn(3000);
    check(st_ir_ask == 2 && !st_busy() && st_entry(102, name) && !strcmp(name, "Mesa 4x12"), "it gives up after 5 s, and what was there stays");
    st_ir_ask = 0;
    /* replacing the one that plays */
    cab(2000);
    check(upload(5, 2000, 0.05f, "One", 99, 0) == 4, "one more");
    turn(200);
    cab(500);
    check(upload(5, 500, 0.05f, "Two", 99, 0) == 4, "and another in its place while it plays");
    play(0.3f); turn(400);
    check(error(B * 200, B * 220, 500, 0.05) < -105, "the new one plays");
    /* presets */
    st_name_clear(); st_name_char('P');
    st_preset_save(0); turn(300);
    st_ir_use(1); fx_set(FX_IR, P_ON, 0); turn(300);
    check(ir_have == 1, "another response");
    st_preset_load(0); turn(300);
    check(st_cur_ir == 5 && ir_have == 5 && fx_p[FX_IR][P_ON] == 1, "a preset brings back its own, and the block on");
    chain[0] = 0; fx_set_chain(chain, 0, 0); turn(100);
    check(!fx_bytes(FX_IR) && !st_busy(), "out of the chain, no memory");
    chain[0] = FX_IR; fx_set_chain(chain, 0, 0); turn(3);
    chain[0] = 0; fx_set_chain(chain, 0, 0); turn(100);
    check(!st_busy(), "in and out at once: nothing hangs");
    chain[0] = FX_IR; fx_set_chain(chain, 0, 0);
    play(0.3f); turn(600);
    check(ir_have == 5 && error(B * 300, B * 320, 500, 0.05) < -105, "back in, loaded again");
    /* a restart */
    st_cur_ir = ST_NONE; ir_have = IR_NONE; fx_set(FX_IR, P_ON, 0);
    st_boot(); turn(300);
    check(st_cur_ir == 5 && ir_have == 5 && fx_p[FX_IR][P_ON] == 1 && st_entry(101, name) && !strcmp(name, "Two"), "after a restart, the same");
    /* clicks: a low sine through a response that leaves it alone, swapped, switched and swapped back */
    memset(h24, 0, sizeof h24); h24[0] = 8388607;
    upload(0, 1, 1.0f, "Unit", 99, 0); upload(2, 1, 1.0f, "Unit", 99, 0); turn(300);
    at = 0; for (i = 0; i < N; i++) in[i] = 0.5f * sinf(2 * 3.14159265f * 60.0f / 44118.0f * i);
    turn(100); st_ir_use(0); turn(100); fx_set(FX_IR, P_ON, 0); turn(100); fx_set(FX_IR, P_ON, 1); turn(100);
    st_ir_use(2); turn(100);
    snprintf(what, sizeof what, "no clicks: steps up to %.4f, the sine's own %.4f", click(B * 20, B * 480), 0.5 * 2 * 3.14159265 * 60 / 44118);
    check(click(B * 20, B * 480) < 0.0055, what);
    /* silence, and back */
    play(0.0f); turn(60);
    for (i = B * 40, k = 0; i < B * 60; i++) k |= out[i] != 0.0f;
    check(!k, "silence in, silence out");
    cab(4096); upload(3, 4096, 0.05f, "Long", 99, 0); play(0.3f);
    memset(in, 0, sizeof(float) * B * 200);
    turn(400);
    check(error(B * 200, B * 240, 4096, 0.05) < -105, "after silence, from the first sample");
    st_ir_delete(3); turn(100);
    check(st_cur_ir == ST_NONE && !st_entry(99, name), "deleted");
    /* loud: eight times full scale of a response at its worst (all the same sign) cannot wrap */
    for (i = 0; i < 4096; i++) h24[i] = 8388607;
    upload(3, 4096, 1.0f / 4096.0f / 8.0f, "Worst", 99, 0);
    at = 0; for (i = 0; i < N; i++) in[i] = 0.99f;
    turn(300);
    check(fabsf(out[B * 280] - 0.99f / 8.0f) < 1e-4f, "the largest sums there can be do not wrap");
    check(!outside, "nothing read or written out of its places");
    return bad;
}
