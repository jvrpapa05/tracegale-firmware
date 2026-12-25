/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * An update beside reports. On a link that connects for each message and often drops one, a lost report doesn't hold back the update. On
 * a device that keeps crashing, the update comes before the reports.
 */

#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "fake.h"
#include "fake_creds.h"
#include "reset.h"
#include "row.h"
#include "service.h"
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

/* A crash report, in place of the real one: it's sent when a crash waits, at once. */
static bool crash_waits;

static int crash_step(struct tg_session *session, enum tg_event event)
{
	ARG_UNUSED(session);
	ARG_UNUSED(event);
	if (crash_waits) {
		crash_waits = false;
		note_order('c');
		tg_row_report_sent();
	}
	return TG_STEP_DONE;
}

TG_SERVICE_DEFINE(10, test_crash, .name = "Crash", .priority = TRACEGALE_PRIORITY_HIGH, .flags = TG_SERVICE_REPORT, .step = crash_step);

/* One run of a device that crashes again and again, in which the link is lost at this IMG_GET. @return the order things came in. */
static const char *run_until_crash(int drop_get_at)
{
	device_crashes();
	crash_waits = true;
	memset(srv.order, 0, sizeof(srv.order));
	srv.gets = 0;
	srv.drop_get_at = drop_get_at;
	zassert_equal(checkin(), drop_get_at != 0 ? -TRACEGALE_ERR_TIMEOUT : 0);
	return srv.order;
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

ZTEST(ota_reports, test_a_device_that_keeps_crashing_asks_for_its_update_first)
{
	/* A run like any other: the reports are short, and go first. */
	offer(next, sizeof(next), 5);
	crash_waits = true;
	srv.drop_get_at = 3;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_str_equal(srv.order, "cmlu");

	/* After a crash, the update comes before all but the crash report, which it takes turns with. */
	device_restart();
	zassert_str_equal(run_until_crash(3), "cu");
	zassert_str_equal(run_until_crash(3), "u", "the last run's crash report got through");
	zassert_str_equal(run_until_crash(3), "cu", "the last run had none");
	zassert_equal(tracegale_crashes_in_a_row(), 3);
	/* Then the reports, if there's time. */
	zassert_str_equal(run_until_crash(0), "ucml");
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
}

ZTEST(ota_reports, test_without_an_update_the_order_stays)
{
	srv.pending = false;
	zassert_str_equal(run_until_crash(0), "cml");
	zassert_str_equal(run_until_crash(0), "cml");
}

ZTEST(ota_reports, test_a_run_that_lasts_ends_the_row)
{
	offer(next, sizeof(next), 5);
	zassert_str_equal(run_until_crash(3), "cu");
	k_sleep(K_SECONDS(tg_row_left_ms() / MSEC_PER_SEC + 1));
	zassert_equal(tg_row_left_ms(), 0);
	zassert_equal(tracegale_crashes_in_a_row(), 1, "what it was when this run started");
	memset(srv.order, 0, sizeof(srv.order));
	crash_waits = true;
	(void)checkin();
	zassert_str_equal(srv.order, "cmlu");
	/* A crash now is the first of a new row. */
	device_crashes();
	zassert_equal(tracegale_crashes_in_a_row(), 1);
}

/* How long it waits, in milliseconds, after this many attempts with no network. */
static uint32_t wait_after(int failures)
{
	uint32_t wait = 0;

	srv.offline = true;
	for (int i = 0; i < failures; i++) {
		tracegale_connect_now();
		do {
			wait = tracegale_run_engine();
			k_msleep(MIN(wait, 1));
		} while (wait < 1000);
	}
	srv.offline = false;
	zassert_ok(checkin());
	return wait;
}

ZTEST(ota_reports, test_waits_do_not_grow_in_a_row_of_crashes)
{
	const uint32_t first = CONFIG_TRACEGALE_BACKOFF_MIN_S * MSEC_PER_SEC;
	uint32_t wait;

	/* The engine only has a schedule once it can connect. */
	FAKE_PROVISION();
	wait = wait_after(4);
	zassert_true(wait > 5 * first && wait != TRACEGALE_ENGINE_IDLE, "%u ms: the usual wait is twice as long each time", wait);
	device_crashes();
	wait = wait_after(4);
	zassert_true(wait <= 5 * first / 4 + 1000, "%u ms: the network may come up at any moment, and this run may end at any", wait);
	device_restart();
	zassert_ok(tracegale_provision_erase());
}

ZTEST(ota_reports, test_what_counts_as_a_crash_in_a_row)
{
	uint32_t cause;

	zassert_equal(tracegale_crashes_in_a_row(), 0);
	device_crashes();
	device_crashes();
	zassert_equal(tracegale_crashes_in_a_row(), 2);
	/* A restart by the application ends the row, and so does a power cut. */
	tg_row_test_restart(false);
	zassert_equal(tracegale_crashes_in_a_row(), 0);
	device_crashes();
	device_restart();
	zassert_equal(tracegale_crashes_in_a_row(), 0);
	/* The update that mends it hasn't crashed yet, also when the last run's crash is what installed it. */
	device_crashes();
	device_crashes();
	tracegale_crashed();
	tg_row_test_other_build();
	zassert_equal(tracegale_crashes_in_a_row(), 0);
	zassert_equal(tg_row_left_ms(), 0);
	/* A watchdog's reset runs no fault handler, but the hardware tells. */
	cause = 0;
	(void)tracegale_reset_cause(&cause);
	tracegale_set_reset_cause(RESET_WATCHDOG);
	tg_row_test_restart(false);
	tg_row_test_restart(false);
	zassert_equal(tracegale_crashes_in_a_row(), 2);
	/* Also where it clears the RAM that a restart should keep: then it's one at the least. */
	tg_row_test_restart(true);
	zassert_equal(tracegale_crashes_in_a_row(), 1);
	tracegale_set_reset_cause(cause);
	/* It can crash before anything has counted it. */
	device_restart();
	tracegale_crashed();
	tracegale_crashed();
	tg_row_test_restart(false);
	zassert_equal(tracegale_crashes_in_a_row(), 1);
	device_restart();
}

ZTEST_SUITE(ota_reports, NULL, setup, before, NULL, NULL);
