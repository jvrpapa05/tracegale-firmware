/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Events: one place for each kind, which holds the newest and counts the ones it replaced. So nothing overflows, however long the
 * application takes, and what it reads last is what happened last.
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include "core.h"
#include "event.h"
#if defined(CONFIG_TRACEGALE_OTA)
#include "ota.h"
#endif

#define KINDS TRACEGALE_EVENT_WAITING_FOR_APPROVAL

static struct {
	/* When it happened, among the others. */
	uint32_t order;
	/* How many haven't been read, of which this is the newest. */
	uint32_t count;
	int value;
	int detail;
} events[KINDS];
static uint32_t last_order;
static struct k_spinlock lock;

static void keep(enum tracegale_event_kind kind, int value, int detail)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	events[kind - 1].order = ++last_order;
	events[kind - 1].count++;
	events[kind - 1].value = value;
	events[kind - 1].detail = detail;
	k_spin_unlock(&lock, key);
	tg_core_tell();
}

bool tracegale_get_event(struct tracegale_event *event)
{
	int oldest = -1;

	if (tg_event_keep == NULL) {
		tg_event_keep = keep;
#if defined(CONFIG_TRACEGALE_OTA)
		/* How an update ended is often found at boot, before anyone asks. */
		if (tg_ota_ended() != TRACEGALE_UPDATE_NO_RESULT) {
			keep(TRACEGALE_EVENT_UPDATE_ENDED, tg_ota_ended(), 0);
		}
#endif
	}

	k_spinlock_key_t key = k_spin_lock(&lock);

	for (int i = 0; i < KINDS; i++) {
		if (events[i].count > 0 && (oldest < 0 || events[i].order < events[oldest].order)) {
			oldest = i;
		}
	}
	if (oldest >= 0) {
		*event = (struct tracegale_event){.kind = (enum tracegale_event_kind)(oldest + 1),
						  .value = events[oldest].value,
						  .detail = events[oldest].detail,
						  .missed = events[oldest].count - 1};
		events[oldest].count = 0;
	}
	k_spin_unlock(&lock, key);
	return oldest >= 0;
}
