/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Everything in flash, as a first firmware would be. With -DPROBE_RAM, main copies the voice to RAM, as Melodee does with its audio code. */
MEMORY
{
    XIP (rx)  : ORIGIN = 0x02000120, LENGTH = 0x80000
    RAM (rwx) : ORIGIN = 0x01C08000, LENGTH = 0x60000
}
SECTIONS
{
    .text : { KEEP(*(.text.crt0)) *(EXCLUDE_FILE(*dem_voice*) .text*) *(EXCLUDE_FILE(*dem_voice*) .rodata*) . = ALIGN(4); } > XIP
    .voice : { __voice_start = .; *dem_voice*(.text*) *dem_voice*(.rodata*) . = ALIGN(4); __voice_end = .; } > RAM_OR_XIP
    __voice_load = LOADADDR(.voice);
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    /DISCARD/ : { *(.comment) *(.note*) }
}
