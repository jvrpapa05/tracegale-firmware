/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * An update on a link that connects for each message and often drops one: a lost report doesn't hold back the update.
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "fake.h"
#include "store.h"

static uint8_t base[9001];
static uint8_t next[10003];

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

static uint32_t answered(void)
{
	struct tracegale_status status;

	tracegale_get_status(&status);
	return status.checkins_answered;
}

ZTEST(ota_reports, test_a_lost_report_does_not_hold_back_an_update)
{
	uint32_t count = answered();

	offer(next, sizeof(next), 5);
	srv.drop_reports = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT, "the check-in still fails, so what was lost is sent again soon");
	zassert_equal(srv.reports, 1, "after one lost report, the other isn't tried on the same link");
	zassert_equal(answered(), count + 1, "the server did answer it");
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	zassert_equal(restarts.install, 1);

	/* With nothing lost, both go first, and the check-in succeeds. */
	device_restart();
	srv.drop_reports = false;
	zassert_ok(checkin());
	zassert_true(srv.reports >= 2);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);
}

ZTEST(ota_reports, test_an_unanswered_check_in_is_not_counted)
{
	uint32_t count = answered();

	srv.offline = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_CONNECT);
	zassert_equal(answered(), count);
}

ZTEST_SUITE(ota_reports, NULL, setup, before, NULL, NULL);
