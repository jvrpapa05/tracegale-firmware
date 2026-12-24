/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */
/* In the form that chip vendors' scripts commonly have: the start-up code copies from data_start to data_end. */
ENTRY(reset)
MEMORY { FLASH (rx) : ORIGIN = 0, LENGTH = 4M  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 4M }
stack_top = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS
{
	.vectors : { KEEP(*(.vectors)) } > FLASH
	.text : { *(.text*) *(.rodata*) } > FLASH
	.ARM.exidx : { *(.ARM.exidx*) } > FLASH
	data_load = LOADADDR(.data);
	.data : { data_start = .; *(.data*) . = ALIGN(4); data_end = .; } > RAM AT > FLASH
	.bss : { bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); bss_end = .; end = .; } > RAM
}
