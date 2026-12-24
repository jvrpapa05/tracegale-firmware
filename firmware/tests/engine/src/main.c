/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * tracegale_run_engine() called from the application's own loop, with no thread of Tracegale's own: it keeps the same schedule
 * the thread keeps, takes one step of an attempt per call, says how long to wait, and calls the wake handler when it should run
 * sooner.
 */

#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "fake_creds.h"
#include "transport.h"
#include "wire.h"

static atomic_t opened;
static atomic_t open_rc;
static atomic_t open_delay_ms;
/* Asks for another check-in while an attempt is under way. */
static atomic_t ask_during_open;

static int fake_open(int *detail)
{
	atomic_inc(&opened);
	*detail = 0;
	k_msleep(atomic_get(&open_delay_ms));
	if (atomic_get(&ask_during_open)) {
		tracegale_connect_now();
	}
	return atomic_get(&open_rc);
}

static int fake_exchange(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	struct tg_message msg;
	struct tg_writer w;

	ARG_UNUSED(detail);
	zassert_ok(tg_read_message(tx, tx_len, &msg));
	tg_write_begin(&w, rx, rx_cap, TG_ACK, msg.id, 0);
	*rx_len = w.len;
	return 0;
}

static void fake_close(void)
{
}

const struct tg_transport *tg_transport_get(void)
{
	static const struct tg_transport transport = {.open = fake_open, .exchange = fake_exchange, .close = fake_close};

	return &transport;
}

static atomic_t woken;

static void on_wake(void *context)
{
	zassert_equal_ptr(context, &woken);
	atomic_inc(&woken);
}

static struct tracegale_status now(void)
{
	struct tracegale_status s;

	tracegale_get_status(&s);
	return s;
}

#define INTERVAL_MS (CONFIG_TRACEGALE_CHECKIN_INTERVAL_S * 1000U)

/* What an application's loop does while an attempt is under way: calls the engine again after each wait. @return the first wait
 * once none is.
 */
static uint32_t run_engine(void)
{
	uint32_t wait = tracegale_run_engine();

	while (now().state == TRACEGALE_STATE_CONNECTING) {
		zassert_true(wait <= 20, "%u ms between two steps", wait);
		k_msleep(wait);
		wait = tracegale_run_engine();
	}
	return wait;
}

/* Ztest runs a suite's tests in the order of their names. */
ZTEST(engine, test_a_device_not_provisioned_waits_to_be_woken)
{
	tracegale_set_wake_handler(on_wake, &woken);
	zassert_equal(run_engine(), TRACEGALE_ENGINE_IDLE);
	zassert_equal(atomic_get(&opened), 0);
	zassert_equal(now().state, TRACEGALE_STATE_UNPROVISIONED);
}

ZTEST(engine, test_b_provisioning_wakes_it_and_it_checks_in_at_once)
{
	atomic_clear(&woken);
	FAKE_PROVISION();
	zassert_true(atomic_get(&woken) >= 1, "provisioning should call the wake handler");

	uint32_t wait = run_engine();

	zassert_equal(atomic_get(&opened), 1);
	zassert_equal(now().successes, 1);
	zassert_equal(now().state, TRACEGALE_STATE_IDLE);
	zassert_true(wait > INTERVAL_MS - 1000 && wait <= INTERVAL_MS, "wait %u ms", wait);
	zassert_true(now().next_attempt_s >= CONFIG_TRACEGALE_CHECKIN_INTERVAL_S - 1, "next %u s", now().next_attempt_s);
}

ZTEST(engine, test_c_nothing_happens_before_it_is_due)
{
	int before = atomic_get(&opened);
	uint32_t wait = run_engine();

	zassert_equal(atomic_get(&opened), before);
	zassert_true(wait > 0 && wait <= INTERVAL_MS, "wait %u ms", wait);
}

ZTEST(engine, test_d_it_checks_in_again_once_due)
{
	int before = atomic_get(&opened);
	uint32_t wait = run_engine();

	k_msleep(wait);
	wait = run_engine();
	zassert_equal(atomic_get(&opened), before + 1);
	zassert_true(wait > INTERVAL_MS - 1000, "wait %u ms", wait);
}

ZTEST(engine, test_e_connect_now_wakes_it_for_an_attempt)
{
	int before = atomic_get(&opened);

	atomic_clear(&woken);
	tracegale_connect_now();
	zassert_equal(atomic_get(&woken), 1);
	(void)run_engine();
	zassert_equal(atomic_get(&opened), before + 1);
}

ZTEST(engine, test_f_failures_back_off_with_jitter)
{
	int before = atomic_get(&opened);

	atomic_set(&open_rc, -TRACEGALE_ERR_CONNECT);
	tracegale_connect_now();
	uint32_t wait = run_engine();

	/* The first backoff is CONFIG_TRACEGALE_BACKOFF_MIN_S, give or take a quarter. */
	zassert_true(wait >= 2900 && wait <= 5000, "first backoff %u ms", wait);
	zassert_equal(now().state, TRACEGALE_STATE_BACKING_OFF);
	k_msleep(wait);
	wait = run_engine();
	zassert_equal(atomic_get(&opened), before + 2);
	zassert_true(wait >= 5900 && wait <= 10000, "second backoff %u ms", wait);

	atomic_set(&open_rc, 0);
	k_msleep(wait);
	wait = run_engine();
	zassert_equal(now().state, TRACEGALE_STATE_IDLE);
	zassert_true(wait > INTERVAL_MS - 1000, "after a success, the interval again: %u ms", wait);
}

ZTEST(engine, test_g_a_link_that_is_down_holds_the_schedule)
{
	int before = atomic_get(&opened);

	tracegale_link_set(false);
	zassert_equal(run_engine(), TRACEGALE_ENGINE_IDLE);
	zassert_equal(now().state, TRACEGALE_STATE_WAITING_FOR_LINK);
	k_sleep(K_SECONDS(CONFIG_TRACEGALE_CHECKIN_INTERVAL_S + 1));
	zassert_equal(run_engine(), TRACEGALE_ENGINE_IDLE);
	zassert_equal(atomic_get(&opened), before, "nothing is attempted while the link is down");

	atomic_clear(&woken);
	tracegale_link_set(true);
	zassert_equal(atomic_get(&woken), 1, "the link coming up should wake the engine");
	(void)run_engine();
	zassert_equal(atomic_get(&opened), before + 1, "the check-in that came due is made at once");
}

ZTEST(engine, test_h_asked_again_during_an_attempt_it_makes_another)
{
	int before = atomic_get(&opened);
	uint32_t attempts = now().attempts;

	atomic_set(&ask_during_open, 1);
	tracegale_connect_now();
	while (atomic_get(&opened) == before) {
		(void)tracegale_run_engine();
	}
	atomic_set(&ask_during_open, 0);
	(void)run_engine();
	zassert_equal(atomic_get(&opened), before + 2);
	zassert_equal(now().attempts, attempts + 2);
	zassert_equal(now().successes, now().attempts - 2, "only the two that were made to fail did");
}

ZTEST(engine, test_i_check_in_works_alongside_and_sets_the_schedule)
{
	int before = atomic_get(&opened);

	zassert_ok(tracegale_check_in(K_SECONDS(5)));
	zassert_equal(atomic_get(&opened), before + 1);
	uint32_t wait = run_engine();

	zassert_equal(atomic_get(&opened), before + 1, "a check-in just made isn't repeated");
	zassert_true(wait > INTERVAL_MS - 1000, "wait %u ms", wait);
}

/* Where there's more than one thread. */
#if defined(__ZEPHYR__)
static K_THREAD_STACK_DEFINE(other_stack, 4096);
static struct k_thread other;

static void other_engine(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	(void)run_engine();
}

ZTEST(engine, test_j_one_context_at_a_time)
{
	int before = atomic_get(&opened);

	atomic_set(&open_delay_ms, 500);
	tracegale_connect_now();
	k_thread_create(&other, other_stack, K_THREAD_STACK_SIZEOF(other_stack), other_engine, NULL, NULL, NULL,
			K_PRIO_PREEMPT(1), 0, K_NO_WAIT);
	k_msleep(100);
	uint32_t wait = tracegale_run_engine();

	zassert_true(wait > 0 && wait <= 20, "another context is in the middle of a step, so again soon: %u ms", wait);
	zassert_equal(tracegale_check_in(K_MSEC(100)), -TRACEGALE_ERR_TIMEOUT, "and a check-in waits no longer than asked");
	k_thread_join(&other, K_SECONDS(5));
	atomic_set(&open_delay_ms, 0);
	zassert_equal(atomic_get(&opened), before + 1);
}
#endif

ZTEST_SUITE(engine, NULL, NULL, NULL, NULL, NULL);
