/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A device of the soak test's fleet. It behaves like a product: a thread of its own logs numbered lines and counts them, so that
 * the test can tell whether any went missing, and now and then it fills the settings storage to the brim for a while, which
 * Tracegale shares. Its own loop runs Tracegale, or with CONFIG_TRACEGALE_AUTOSTART, Tracegale's thread does.
 */

#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/settings/settings.h>

#include <tracegale/tracegale.h>

LOG_MODULE_REGISTER(soak);

/* About one line every ten seconds. */
#define LINE_MS 10000
/* How often the storage is filled, and for how long, in lines: about every hour, for about two minutes. */
#define FILL_EVERY 360
#define FILL_FOR 12
#define FILL_NAMES 400

TRACEGALE_METRIC_COUNTER_DEFINE(lines);
TRACEGALE_METRIC_COUNTER_DEFINE(storage_filled);
/* The longest that one call of the engine has held this loop up. */
TRACEGALE_METRIC_GAUGE_DEFINE(held_up_ms);
/* The longest that anything has held up the thread below, over what it asked to sleep. */
TRACEGALE_METRIC_GAUGE_DEFINE(late_ms);

static void fill_storage(void)
{
	static const uint8_t junk[128] = {1};
	int i;

	for (i = 0; i < FILL_NAMES; i++) {
		char name[24];

		snprintf(name, sizeof(name), "soak/%d", i);
		if (settings_save_one(name, junk, sizeof(junk)) != 0) {
			break;
		}
	}
	LOG_WRN("storage full after %d values", i);
	TRACEGALE_METRIC_ADD(storage_filled, 1);
}

static void empty_storage(void)
{
	for (int i = 0; i < FILL_NAMES; i++) {
		char name[24];

		snprintf(name, sizeof(name), "soak/%d", i);
		(void)settings_delete(name);
	}
	LOG_INF("storage free again");
}

static void work(void *a, void *b, void *c)
{
	/* Devices started together do this at different times. */
	uint32_t fill_at = sys_rand32_get() % FILL_EVERY + 5;
	int64_t late = 0;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	/* What a power cut left behind. */
	(void)settings_subsys_init();
	empty_storage();
	for (uint32_t n = 0;; n++) {
		uint32_t pause = LINE_MS / 2 + sys_rand32_get() % LINE_MS;
		int64_t before = k_uptime_get();

		LOG_INF("line %u", n);
		TRACEGALE_METRIC_ADD(lines, 1);
		if (n == fill_at) {
			fill_storage();
		} else if (n == fill_at + FILL_FOR) {
			empty_storage();
			fill_at += FILL_EVERY;
		}
		before = k_uptime_get();
		k_msleep(pause);
		late = MAX(late, k_uptime_get() - before - pause);
		TRACEGALE_METRIC_SET(late_ms, (int32_t)late);
	}
}

K_THREAD_DEFINE(worker, 2048, work, NULL, NULL, NULL, 5, 0, 0);

#if defined(CONFIG_TRACEGALE_AUTOSTART)
int main(void)
{
	return 0;
}
#else
static K_SEM_DEFINE(wake, 0, 1);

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

		if (wait > 1000) {
			struct tracegale_status status;

			tracegale_get_status(&status);
			TRACEGALE_METRIC_SET(held_up_ms, (int32_t)status.longest_step_ms);
		}
		(void)k_sem_take(&wake, wait == TRACEGALE_ENGINE_IDLE ? K_FOREVER : K_MSEC(wait));
	}
}
#endif
