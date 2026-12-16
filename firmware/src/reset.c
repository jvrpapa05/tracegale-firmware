/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>

#include <tracegale/tracegale.h>

#include "reset.h"

/* The most specific cause comes first, because hardware can set several bits at once. */
uint32_t tg_reset_reason_from_cause(uint32_t cause, bool shared_flag)
{
	static const struct {
		uint32_t bit;
		uint32_t reason;
	} table[] = {
		{RESET_WATCHDOG, 4}, {RESET_CPU_LOCKUP, 7}, {RESET_BROWNOUT, 5},  {RESET_SOFTWARE, 3}, {RESET_DEBUG, 6},
		{RESET_PIN, 2},      {RESET_POR, 1},        {RESET_LOW_POWER_WAKE, 8},
	};

	/* With one flag for both, a planned restart can't be told from a lockup. Nearly all are planned, and a fault that led to
	 * a lockup usually leaves a crash report of its own.
	 */
	if (shared_flag && (cause & RESET_SOFTWARE) != 0U) {
		cause &= ~RESET_CPU_LOCKUP;
	}
	for (size_t i = 0; i < ARRAY_SIZE(table); i++) {
		if (cause & table[i].bit) {
			return table[i].reason;
		}
	}
	return 0;
}

/* The hardware's cause bits, read once at boot. Kept so the application can have them too, after Tracegale has cleared them. */
static uint32_t cause;
static bool known;

/*
 * Read early, before the application's main(), so the order no longer matters. Before, the thread read and cleared the cause
 * when it first checked in, so an application reading it too got nothing, or cleared it first (found 2026-11-23).
 */
static int read_at_boot(void)
{
	uint32_t bits = 0;

	/* Boards without support report this as an error, and the reason stays 0, meaning unknown. */
	if (hwinfo_get_reset_cause(&bits) != 0) {
		return 0;
	}
	/* Nordic's chips flag no source after a power-on reset, or a brownout, so nothing set there means power on. */
	if (bits == 0 && IS_ENABLED(CONFIG_SOC_FAMILY_NORDIC_NRF)) {
		bits = RESET_POR;
	}
	cause = bits;
	known = true;
	if (IS_ENABLED(CONFIG_TRACEGALE_RESET_REASON_CLEAR)) {
		(void)hwinfo_clear_reset_cause();
	}
	return 0;
}

SYS_INIT(read_at_boot, POST_KERNEL, 0);

uint32_t tg_reset_reason(void)
{
	/* NXP's i.MX RT chips with the older reset controller have one flag for a lockup and a software reset, and Zephyr's
	 * driver sets both bits for it.
	 */
	return known ? tg_reset_reason_from_cause(cause, IS_ENABLED(CONFIG_HAS_MCUX_SRC)) : 0;
}

int tracegale_reset_cause(uint32_t *bits)
{
	if (!known) {
		return -ENOTSUP;
	}
	*bits = cause;
	return 0;
}

void tracegale_set_reset_cause(uint32_t bits)
{
	cause = bits;
	known = true;
}
