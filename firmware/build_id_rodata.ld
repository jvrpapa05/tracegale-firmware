/* SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering */
/* SPDX-License-Identifier: Apache-2.0 */

/*
 * For Espressif's chips: the note inside the read-only data. Their flash is readable only where the MMU maps read-only data,
 * so a section at its flash offset faulted when read (found 2026-11-23 on an ESP32-S2), and a section of its own in the mapped
 * range made the image tool refuse a second segment in one 64 KB mapping (ESP32-C3). The ELF then has no note section, so
 * the server finds the note through these symbols.
 *
 * On the Xtensa chips (ESP32, S2, S3) this is the first thing in the read-only data, and an output section takes its type
 * from its first input: the note made the whole section a NOTE, which Espressif's image tool leaves out, so the image had no
 * read-only data and faulted at its first read (found 2026-12-21 on an ESP32-S3). A word of ordinary data first keeps it
 * PROGBITS. The ESP32-C3 has its descriptors first, so it never showed.
 */
. = ALIGN(4);
KEEP(*(.rodata.tg_build_id_first))
__tg_build_id_start = .;
KEEP(*(.note.gnu.build-id))
__tg_build_id_end = .;
