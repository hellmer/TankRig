/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The lights' settings in the footswitches' records (fx_store.c), over a simulated flash: both come back at power-up,
 * through many saves (from one sector to the other); a record from a firmware from before the lights gives the
 * footswitches and no lights; and that firmware's check still takes the new records.
 *   gcc -m32 -O2 -fno-strict-aliasing -Iexamples/tankg_fx tests/light_store_test.c $(ls examples/tankg_fx/fx_*.c |
 *      grep -v view) -lm -o /tmp/ls && /tmp/ls */
#include <stdio.h>
#include <string.h>
#include "fx_chain.h"
#include "fx_nam.h"
#include "fx_light.h"
#include "fx_store.h"
#include "fx_switch.h"
#include "fx_view.h"

volatile uint8_t view_block, view_full;
int16_t view_pre[VIEW_N], view_post[VIEW_N];
uint32_t fx_ticks(void) { return 0; }
int nam_hw_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); return 1; }
int nam_hw_wait(void) { return 0; }
void fs_mark(uint32_t block, uint32_t param) { (void)block; (void)param; }
void st_hw_sync(void) {}
static uint8_t flash[0x100000];
int st_hw_step(uint32_t op, uint32_t off, const uint8_t *src, uint32_t n, uint32_t start)
{
    uint32_t i;
    (void)start;
    if (op) for (i = 0; i < n; i++) flash[off + i] &= src[i];
    else memset(flash + off, 0xFF, 4096);
    return 0;
}
int st_hw_read(uint32_t off, uint8_t *dst, uint32_t n) { memcpy(dst, flash + off, n); return 0; }

static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void jobs(void) { int i; for (i = 0; i < 100 && (st_busy() || i < 2); i++) st_poll(); }
static uint32_t crc(const uint8_t *b, uint32_t n)
{
    uint32_t c = ~0u, i;
    while (n--) for (c ^= *b++, i = 0; i < 8u; i++) c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
    return ~c;
}

int main(void)
{
    uint16_t sw[FS_PARAMS] = {0}, back[FS_PARAMS];
    uint8_t l[LT_BYTES], b[LT_BYTES], *r;
    uint32_t i, k, wrong = 0;
    memset(flash, 0xFF, sizeof flash);
    check(!st_cfg_boot(back, sizeof back) && !st_light_boot(b), "an empty flash: nothing saved");
    for (k = 0; k < 200u; k++) {                /* 60 to a sector */
        for (i = 0; i < FS_PARAMS; i++) sw[i] = (uint16_t)(k * 7u + i);
        for (i = 0; i < LT_BYTES; i++) l[i] = (uint8_t)(k + i);
        st_light_save(l);
        st_cfg_save(sw, sizeof sw);
        jobs();
        if (!st_cfg_boot(back, sizeof back) || memcmp(back, sw, sizeof sw) || !st_light_boot(b) || memcmp(b, l, sizeof l)) wrong++;
    }
    check(!wrong, "200 saves, each back after a power-up");
    for (r = 0, i = 0x81000; i < 0x83000u; i += 64u)      /* what the firmware from before looks at: magic, length, CRC */
        if (!memcmp(flash + i, "TGC1", 4) && !memcmp(flash + i + 12, sw, sizeof sw)) r = flash + i;
    check(r && r[7] == sizeof sw && *(uint32_t *)(r + 8) == crc(r + 12, r[7]), "a firmware from before reads the footswitches'");
    memset(r + 40, 0xFF, 24);                   /* and as it writes them */
    check(st_cfg_boot(back, sizeof back) && !memcmp(back, sw, sizeof sw) && !st_light_boot(b), "its records: the footswitches, no lights");
    st_cfg_save(sw, sizeof sw); jobs();
    check(st_cfg_boot(back, sizeof back) && !st_light_boot(b), "and none made up after saving the footswitches again");
    return bad;
}
