/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tracegale needs no code in the application: its own thread does everything. Provision the device through the shell, or call the
 * tracegale_provision functions.
 *
 * With overlay-own-loop.conf there's no such thread, and the application's own loop calls Tracegale, below. No call waits for the
 * network, so the loop is free for the application's work, and what Tracegale does can be followed in a debugger from here.
 */

#if defined(CONFIG_TRACEGALE_AUTOSTART) || !defined(CONFIG_TRACEGALE)
int main(void)
{
	return 0;
}
#else
#include <zephyr/kernel.h>

#include <tracegale/tracegale.h>

static K_SEM_DEFINE(wake, 0, 1);

/* Tracegale calls this when it should run sooner than it said, from any thread or an interrupt. */
static void on_wake(void *context)
{
	ARG_UNUSED(context);
	k_sem_give(&wake);
}

int main(void)
{
	tracegale_set_wake_handler(on_wake, NULL);
	for (;;) {
		uint32_t wait = tracegale_run_engine();

		/* The application's own work goes here. */
		(void)k_sem_take(&wake, wait == TRACEGALE_ENGINE_IDLE ? K_FOREVER : K_MSEC(wait));
	}
}
#endif
