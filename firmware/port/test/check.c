/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests firmware/port/check itself: it finds nothing wrong with the simulated port, and finds each of the mistakes that
 * tg_sim_mistake() makes it make.
 */

#include <zephyr/ztest.h>

#include <tracegale/port.h>
#include <tracegale/transport.h>

/* Nothing connects here. */
const struct tg_link *tg_link_get(void)
{
	static const struct tg_link none;

	return &none;
}

/* port_sim.c */
extern const char *const tg_sim_mistakes[];
void tg_sim_mistake(const char *what);

/* A device that runs an image it has confirmed, so that its update slot is free. */
static void *setup(void)
{
	zassert_ok(tg_port_slot_erase(TG_PORT_SLOT_RUNNING, 0, tg_port_slot_size(TG_PORT_SLOT_RUNNING)));
	zassert_ok(tg_port_confirm());
	return NULL;
}

ZTEST(check, test_a_good_port_passes)
{
	zassert_equal(tg_port_check(), 0);
	zassert_equal(tg_port_check(), 0, "and again, after what it left behind");
}

ZTEST(check, test_each_mistake_is_found)
{
	for (size_t i = 0; tg_sim_mistakes[i] != NULL; i++) {
		tg_sim_mistake(tg_sim_mistakes[i]);
		int found = tg_port_check();

		tg_sim_mistake(NULL);
		TC_PRINT("  %s: %d\n", tg_sim_mistakes[i], found);
		zassert_true(found > 0, "not found: %s", tg_sim_mistakes[i]);
	}
	zassert_equal(tg_port_check(), 0);
}

/* On a device whose start-up code doesn't run them. */
ZTEST(check, test_missing_constructors_are_found)
{
	struct tg_port_item *services = tg_port_list_tg_service;

	tg_port_list_tg_service = NULL;
	int found = tg_port_check();

	tg_port_list_tg_service = services;
	zassert_equal(found, 1);
}

ZTEST_SUITE(check, NULL, setup, NULL, NULL, NULL);
