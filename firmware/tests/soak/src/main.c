/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A device of the soak test's fleet. It behaves like a product: a thread of its own logs numbered lines and counts them, so that
 * the test can tell whether any went missing, and now and then it fills the settings storage to the brim for a while, which
 * Tracegale shares. Its own loop runs Tracegale, or with CONFIG_TRACEGALE_AUTOSTART, Tracegale's thread does.
 */

#include <stdio.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/pm/device.h>
#include <zephyr/random/random.h>
#include <zephyr/settings/settings.h>

#include <tracegale/tracegale.h>

LOG_MODULE_REGISTER(soak);

/* About one line every ten seconds. */
#define LINE_MS 10000
/* How often the storage is filled, and for how long, in lines: about every hour, for about two minutes. A build can give another number. */
#ifndef FILL_EVERY
#define FILL_EVERY 360
#endif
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

#if DT_NODE_EXISTS(DT_ALIAS(modem))
/*
 * With a cellular modem: server/test/bad_networks.py. Zephyr's driver finds the network again by itself, but a modem that hangs says
 * nothing, so only the application can tell, by check-ins that keep failing. It then switches the modem off and on.
 */
#define FAILURES_BEFORE_A_NEW_START 3

static void keep_modem(void *a, void *b, void *c)
{
	const struct device *modem = DEVICE_DT_GET(DT_ALIAS(modem));
	struct tracegale_event event;
	uint32_t failures = 0;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	(void)net_if_up(net_if_get_first_by_type(&NET_L2_GET_NAME(PPP)));
	for (;;) {
		k_sleep(K_SECONDS(1));
		while (tracegale_get_event(&event)) {
			if (event.kind == TRACEGALE_EVENT_CHECKED_IN || event.kind == TRACEGALE_EVENT_ENROLLED) {
				failures = 0;
			} else if (event.kind == TRACEGALE_EVENT_FAILED) {
				failures += 1 + event.missed;
			}
		}
		if (failures >= FAILURES_BEFORE_A_NEW_START) {
			LOG_WRN("switching the modem off and on, after %u failures", failures);
			failures = 0;
			(void)pm_device_action_run(modem, PM_DEVICE_ACTION_SUSPEND);
			(void)pm_device_action_run(modem, PM_DEVICE_ACTION_RESUME);
		}
	}
}

K_THREAD_DEFINE(modem_keeper, 2048, keep_modem, NULL, NULL, NULL, 6, 0, 0);
#endif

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
