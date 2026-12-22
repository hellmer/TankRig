/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Presets and NAM models kept in the pedal's flash (main loop, integers only).
 *
 * Where: 0x86000..0xB5FFF, 192 KiB that the Tank-G's stock firmware leaves erased and that tools/gx_flash.py
 * install does not write (it stops at 0x7BFFF; OTP is at 0xBE000). Nothing outside that range is ever erased or
 * written (the RAM driver in main.c checks it again). Restoring the stock backup erases all of it.
 *   0x86000 + k * 0x2000   model k (16): a 32-byte header (magic, CRC-32 of the weights, 48 kHz flag, NAM input and
 *                          output, name) and the 1871 weights in the engine's layout, as one stream over two sectors
 *   0xA6000                the log: 8-byte entries, the last one names the preset to load at power-up
 *   0xA7000 + p * 0x1000   preset p (15): name, chain, every block's parameters and its model
 * And 0x81000 / 0x82000 (also erased in the stock firmware, above what install writes): the footswitch settings,
 * 64-byte records with a sequence number, appended to one sector and moving to the other (erased first) when it fills.
 * Each sector's last 256 bytes stay erased (the update loader looks there for an update record).
 *
 * Writing: erase and page-program steps of a few hundred microseconds right after an audio block, suspending the
 * flash in between (main.c), so saving does not cut the sound. Loading a model reads 64 bytes per audio block. One
 * job at a time, a few queued; while one runs the NAM upload is refused. */
#pragma once
#include <stdint.h>

#define ST_MODELS 16u
#define ST_PRESETS 15u
#define ST_NAME 16u                             /* name bytes (ASCII, no terminator when full) */
#define ST_NONE 127u                            /* no preset / no model */
#define ST_LO 0x86000u
#define ST_HI 0xB6000u
#define ST_CFG_LO 0x81000u                      /* the footswitch settings: two sectors */
#define ST_CFG_HI 0x83000u
#define ST_CFG_MAX 48u                          /* bytes of settings */
extern uint8_t st_cfg_flags;                    /* saved with them, in a byte older versions write as 0: bit 0 the
                                                 * idle-noise remover is off */

/* the flash, from main.c: one erase (op 0, a 4 KiB sector) or page-program (op 1) step, 0 done, 1 call again
 * (suspended), < 0 failed; a read (0 ok); and a wait for the end of the next audio block */
int st_hw_step(uint32_t op, uint32_t off, const uint8_t *src, uint32_t n, uint32_t start);
int st_hw_read(uint32_t off, uint8_t *dst, uint32_t n);
void st_hw_sync(void);

void st_boot(void);                             /* at app_init: the directory, and the preset to start with */
void st_poll(void);                             /* main loop: one step of the running job */
int st_busy(void);

/* from the editor: 1 queued (or done), 0 refused (busy, or nothing there) */
void st_name_clear(void);
void st_name_char(uint32_t c);                  /* the name for the next save */
int st_preset_save(uint32_t p);
int st_preset_load(uint32_t p);
int st_preset_delete(uint32_t p);
int st_preset_step(int dir);                    /* the next (1) / previous (-1) saved preset, wrapping */
/* the footswitch settings: saved in the background (the latest wins); st_cfg_boot gives the saved ones back */
void st_cfg_save(const void *src, uint32_t n);
int st_cfg_boot(void *dst, uint32_t n);        /* 1: found (n bytes), 0: none saved */
int st_model_use(uint32_t k);                   /* load model k, with its input, output and 48 kHz settings */
int st_model_delete(uint32_t k);
void st_model_target(uint32_t k);               /* where the next upload is saved (ST_NONE: nowhere) */
void st_model_uploaded(int ok);                 /* an upload ended (ok: in the engine): save it to the target */

/* for the editor: the directory (id 0..14 preset, 64..79 model), what is in use, how the last job went */
extern uint32_t st_dir_dirty;                   /* bit id (presets) or 16 + k (models): send that entry */
int st_entry(uint32_t id, char *name);          /* 1 used (name: ST_NAME bytes, zero-padded), 0 empty */
extern uint8_t st_cur_preset, st_cur_model, st_cur_dirty;
extern uint8_t st_result;                       /* 0 nothing new, 1 saved / loaded, 2 failed, 3 busy */
extern uint8_t st_applied;                      /* a preset's parameters were applied: send them all */
