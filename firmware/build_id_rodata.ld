/* SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering */
/* SPDX-License-Identifier: Apache-2.0 */

/*
 * For Espressif's chips: the note inside the read-only data. Their flash is readable only where the MMU maps read-only data,
 * so a section at its flash offset faulted when read (found 2026-11-23 on an ESP32-S2), and a section of its own in the mapped
 * range made the image tool refuse a second segment in one 64 KB mapping (ESP32-C3). The ELF then has no note section, so
 * the server finds the note through these symbols.
 */
. = ALIGN(4);
__tg_build_id_start = .;
KEEP(*(.note.gnu.build-id))
__tg_build_id_end = .;
