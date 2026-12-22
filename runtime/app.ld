/* SPDX-License-Identifier: MPL-2.0
 * After felucca-bsp examples/hwtest/app.ld (Leo Kuroshita, Hügelton Instruments), with the RAM
 * region opened up to the stacks' guard band: 452 KiB for .data and .bss (the effect's buffers). The main loop's stack
 * has 3.75 KiB: tools/stack_use.py adds up the deepest it can go (tankg_fx: 1.1 KiB); interrupts have their own. */
MEMORY
{
    XIP    (rx)  : ORIGIN = 0x02000120, LENGTH = 0x57000    /* to 0x5B120 of the flash: tankg_fx keeps its IRs from 0x5C000 */
    RAMTEXT (rwx): ORIGIN = 0x01C00000, LENGTH = 0x6000
    RAM    (rwx) : ORIGIN = 0x01C08000, LENGTH = 0x71000
    NOINIT (rw)  : ORIGIN = 0x01C7C000, LENGTH = 0x1000    /* then GX_DBG's words at 0x01C7D000 (gx_runtime.c) */
    RAM3   (rw)  : ORIGIN = 0x01C7D040, LENGTH = 0x2D10    /* to 0x01C7FD50, the boot info */
}
SECTIONS
{
    .text : { KEEP(*(.text.crt0)) *(.text*) *(.rodata*) . = ALIGN(4); _etext = .; } > XIP
    .ram_text : { _rt_start = .; KEEP(*(.ram_text*))
                  . = ALIGN(4); _c1_start = .; KEEP(*(.c1_text*)) . = ALIGN(4); _c1_end = .;
                  _rt_end = .; } > RAMTEXT AT > XIP
    _rt_load = LOADADDR(.ram_text);
    .data : { . = ALIGN(4); _data_start = .; *(.data*) *(.sdata*) . = ALIGN(4); _data_end = .; } > RAM AT > XIP
    _data_load = LOADADDR(.data);
    /* zeroed data outside the main RAM: what the RAM code leaves of its window, and what .noinit leaves of its own */
    .ram2 (NOLOAD) : { . = ALIGN(8); _ram2_start = .; *(.bss.ram2*) . = ALIGN(4); _ram2_end = .; } > RAMTEXT
    .ram3 (NOLOAD) : { . = ALIGN(8); _ram3_start = .; *(.bss.ram3*) . = ALIGN(4); _ram3_end = .; } > RAM3
    .bss (NOLOAD) : { _bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(4); _bss_end = .; } > RAM
    .noinit (NOLOAD) : { *(.noinit*) } > NOINIT
    _guard0 = 0x01C79000; _ustack_lo = 0x01C79100; _ustack_top = 0x01C7A000;
    _guard1 = 0x01C7A000; _sstack_lo = 0x01C7A100; _sstack_top = 0x01C7C000;
    /DISCARD/ : { *(.comment) *(.note*) }
}
