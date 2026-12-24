/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * What has happened, for tracegale_get_event(). Until the application asks for the first time nothing is kept, and an application
 * that never asks has only the pointer: the linker leaves event.c out.
 */

#ifndef TG_EVENT_H_
#define TG_EVENT_H_

#include <stddef.h>

#include <tracegale/tracegale.h>

extern void (*tg_event_keep)(enum tracegale_event_kind kind, int value, int detail);

/** Something happened. From any thread. */
static inline void tg_event(enum tracegale_event_kind kind, int value, int detail)
{
	if (tg_event_keep != NULL) {
		tg_event_keep(kind, value, detail);
	}
}

#endif /* TG_EVENT_H_ */
