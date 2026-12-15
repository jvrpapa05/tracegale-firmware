/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN: a download spread over several check-ins, for an application whose check-in
 * mustn't last as long as a whole image takes.
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "fake.h"
#include "store.h"

#define LEN_BASE 9001
#define LEN_NEXT 10003
#define BUDGET CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN
/* Pieces in one check-in: the first that reaches the budget is the last. */
#define GETS_PER_CHECK_IN DIV_ROUND_UP(BUDGET, BLOCK)

static uint8_t base[LEN_BASE];
static uint8_t next[LEN_NEXT];

static void *setup(void)
{
	make_image(base, sizeof(base), 2, 1);
	make_image(next, sizeof(next), 3, 2);
	tg_store_load();
	return NULL;
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	fake_server_reset();
	device_reset(base, sizeof(base));
}

ZTEST(ota_budget, test_download_over_several_check_ins)
{
	int check_ins = 0;

	offer(next, sizeof(next), 5);
	while (update_state() != TRACEGALE_UPDATE_RESTART_PENDING) {
		int gets = srv.gets;

		zassert_ok(checkin(), "stopping at the budget isn't a failure");
		check_ins++;
		zassert_true(srv.gets - gets <= GETS_PER_CHECK_IN, "check-in %d asked for %d pieces", check_ins,
			     srv.gets - gets);
		zassert_true(check_ins < 20);
	}
	zassert_equal(check_ins, DIV_ROUND_UP(LEN_NEXT, GETS_PER_CHECK_IN * BLOCK));
	zassert_equal(srv.bytes_sent, sizeof(next), "each byte is sent once");
	device_restart();
	zassert_true(in_slot(SLOT0, 0, next, sizeof(next)));
}

ZTEST_SUITE(ota_budget, NULL, setup, before, NULL, NULL);
