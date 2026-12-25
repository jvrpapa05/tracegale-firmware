/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The engine on a tg_link, whose calls never wait. The link here takes its time over everything, so an attempt is spread over
 * many calls of tracegale_run_engine(), and what matters is what happens between them.
 */

#include <errno.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "ack.h"
#include "fake_creds.h"
#include "service.h"
#include "transport.h"
#include "wire.h"

/* The messages of this test's own services, by types that the real ones here don't use. */
#define REPORT TG_XFER_START
#define UPDATE TG_IMG_CHECK

/* How the link behaves, and what it has seen. */
static struct {
	/* How long it takes to connect, to send a message and for the reply to come, in milliseconds; -1 for never. */
	int open_ms;
	int send_ms;
	int reply_ms;
	int open_rc;
	int reply_rc;

	/* Messages of these types: one is lost, with all that comes after it on the connection, and the other is refused. */
	int lose;
	int refuse;
	/* How long a refusal asks the device to wait, in seconds, or 0. */
	uint32_t refuse_wait_s;
	bool dead;
	/* What the server got, such as "1H 1M 2U": the number of the connection, and what it was. */
	char got[80];

	int64_t since;
	bool waiting;
	bool open;
	uint8_t message[CONFIG_TRACEGALE_MAX_MESSAGE];
	size_t len;
	int opens;
	int closes;
	int erases;
	int waits;
	int sent[64];
	/* The thread that made every call so far, but for erase(). */
	k_tid_t thread;
} link;

/* Whether something that began at the first call since the last was done takes longer still. */
static bool still(int ms)
{
	if (!link.waiting) {
		link.waiting = true;
		link.since = k_uptime_get();
	}
	if (ms < 0 || k_uptime_get() < link.since + ms) {
		return true;
	}
	link.waiting = false;
	return false;
}

static int slow_open(int *detail)
{
	link.thread = k_current_get();
	zassert_false(link.open, "already open");
	if (!link.waiting) {
		link.opens++;
	}
	if (still(link.open_ms)) {
		return TG_LINK_BUSY;
	}
	*detail = link.open_rc != 0 ? 77 : 0;
	link.open = link.open_rc == 0;
	link.dead = false;
	return link.open_rc;
}

static int slow_send(const uint8_t *tx, size_t tx_len, int *detail)
{
	struct tg_message msg;

	ARG_UNUSED(detail);
	zassert_true(link.open);
	if (!link.waiting) {
		memcpy(link.message, tx, tx_len);
		link.len = tx_len;
	}
	zassert_equal(tx_len, link.len, "the same message until it has gone");
	zassert_mem_equal(tx, link.message, tx_len);
	if (still(link.send_ms)) {
		return TG_LINK_BUSY;
	}
	zassert_ok(tg_read_message(tx, tx_len, &msg));
	link.sent[msg.type]++;
	link.dead = link.dead || msg.type == link.lose;
	if (!link.dead) {
		char kind = msg.type == TG_HELLO ? 'H' : msg.type == TG_METRICS ? 'M' : msg.type == REPORT ? 'R' : msg.type == UPDATE ? 'U' : 0;
		size_t at = strlen(link.got);

		/* Logs come when there are some, which these tests don't look at. */
		if (kind != 0) {
			snprintf(&link.got[at], sizeof(link.got) - at, "%s%d%c", at > 0 ? " " : "", link.opens, kind);
		}
	}
	return 0;
}

static int slow_receive(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	struct tg_message msg;
	struct tg_writer w;

	zassert_true(link.open);
	if (still(link.dead ? -1 : link.reply_ms)) {
		return TG_LINK_BUSY;
	}
	if (link.reply_rc != 0) {
		*detail = 78;
		return link.reply_rc;
	}
	zassert_ok(tg_read_message(link.message, link.len, &msg));
	if (msg.type == link.refuse) {
		tg_write_begin(&w, rx, rx_cap, TG_ERROR, msg.id, link.refuse_wait_s != 0 ? 2 : 1);
		tg_write_uint(&w, 0, TG_WIRE_ERR_SERVER_BUSY);
		if (link.refuse_wait_s != 0) {
			tg_write_uint(&w, 1, link.refuse_wait_s);
		}
	} else {
		tg_write_begin(&w, rx, rx_cap, TG_ACK, msg.id, 0);
	}
	*rx_len = w.len;
	return 0;
}

static void slow_close(void)
{
	zassert_equal(link.thread, k_current_get(), "closed by another thread than opened it");
	link.closes++;
	link.open = false;
	link.waiting = false;
}

static int slow_erase(void)
{
	zassert_false(link.open, "nothing uses the credentials while they go");
	zassert_false(link.waiting);
	link.erases++;
	return 0;
}

static void slow_wait(uint32_t ms)
{
	zassert_true(ms > 0 && ms <= 500, "%u ms at a time", ms);
	link.waits++;
	k_msleep(MIN(ms, 10));
}

const struct tg_link *tg_link_get(void)
{
	static const struct tg_link slow = {.open = slow_open,
					    .send = slow_send,
					    .receive = slow_receive,
					    .close = slow_close,
					    .erase = slow_erase,
					    .wait = slow_wait};

	return &slow;
}

/* A report that goes first, and an update that goes last, with metrics between them. Each sends a message when it's due. */
static struct {
	bool report;
	bool update;
	uint32_t id;
	/* How often the update was told that its message is lost. */
	int update_lost;
} due;

static int send_one(struct tg_session *session, uint8_t type)
{
	struct tg_writer w;

	due.id = session->new_id();
	tg_write_begin(&w, session->buf, session->cap, type, due.id, 0);
	session->len = w.len;
	return TG_STEP_SEND;
}

static int report_step(struct tg_session *session, enum tg_event event)
{
	if (event == TG_EVENT_START) {
		return due.report ? send_one(session, REPORT) : TG_STEP_DONE;
	}
	return event == TG_EVENT_REPLY ? tg_read_ack(session, due.id) : session->rc;
}

static int update_step(struct tg_session *session, enum tg_event event)
{
	if (event == TG_EVENT_START) {
		return due.update ? send_one(session, UPDATE) : TG_STEP_DONE;
	}
	if (event == TG_EVENT_LOST) {
		due.update_lost++;
		return session->rc;
	}
	return tg_read_ack(session, due.id);
}

/* The numbers aren't the real services', which are in this build too: crashes on some boards, metrics and logs. */
TG_SERVICE_DEFINE(15, test_report, .name = "Report", .priority = TRACEGALE_PRIORITY_HIGH, .flags = TG_SERVICE_REPORT, .step = report_step);
TG_SERVICE_DEFINE(95, test_update, .name = "Update", .priority = TRACEGALE_PRIORITY_HIGH, .flags = TG_SERVICE_AFTER_LOST_REPORT,
		  .step = update_step);

static atomic_t woken;

static void on_wake(void *context)
{
	ARG_UNUSED(context);
	atomic_inc(&woken);
}

static struct tracegale_status now(void)
{
	struct tracegale_status s;

	tracegale_get_status(&s);
	return s;
}

/* The application's loop, until nothing is under way. Every call must return at once: the simulator's clock moves only while
 * something waits. @return how many calls it took.
 */
static int run_engine(void)
{
	int calls = 0;

	do {
		int64_t started = k_uptime_get();
		uint32_t wait = tracegale_run_engine();

		zassert_true(k_uptime_get() - started <= (IS_ENABLED(CONFIG_ARCH_POSIX) ? 0 : 50), "a call waited");
		calls++;
		if (now().state == TRACEGALE_STATE_CONNECTING) {
			zassert_true(wait <= 20, "%u ms between two steps", wait);
			k_msleep(wait);
		}
	} while (now().state == TRACEGALE_STATE_CONNECTING);
	return calls;
}

/* One call of the engine, and the wait after it, but no longer than this. */
static void step_engine(uint32_t most_ms)
{
	uint32_t wait = tracegale_run_engine();

	k_msleep(MIN(wait, most_ms));
}

/* Steps the engine until this is true, which it must become. */
#define RUN_UNTIL(condition)                                                                                                   \
	for (int steps = 0; !(condition); steps++) {                                                                            \
		zassert_true(steps < 5000, "never: " #condition);                                                               \
		step_engine(20);                                                                                                \
	}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	memset(&link, 0, sizeof(link));
	memset(&due, 0, sizeof(due));
	link.open_ms = 1500;
	link.send_ms = 30;
	link.reply_ms = 200;
	tracegale_set_wake_handler(on_wake, NULL);
	FAKE_PROVISION();
	atomic_clear(&woken);
}

/* A whole check-in, with its reports, over a slow link, and no call of the engine waits for any of it. */
ZTEST(steps, test_a_check_in)
{
	struct tracegale_status was = now();
	int64_t started = k_uptime_get();
	int calls = run_engine();

	zassert_equal(now().successes, was.successes + 1);
	zassert_equal(link.opens, 1);
	zassert_equal(link.closes, 1);
	zassert_equal(link.sent[TG_HELLO], 1);
	zassert_equal(link.sent[TG_METRICS], 1);
	zassert_equal(link.waits, 0, "only a context that may wait does");
	zassert_true(calls > 50, "%d calls", calls);
	zassert_true(k_uptime_get() - started >= 1500 + 2 * 230, "%lld ms", k_uptime_get() - started);
	zassert_equal(now().longest_step_ms, 0);
}

/* tracegale_check_in() runs the same steps, and waits on the link between them rather than looking again and again. */
ZTEST(steps, test_a_check_in_that_waits)
{
	struct tracegale_status was = now();

	zassert_ok(tracegale_check_in(K_FOREVER));
	zassert_equal(now().successes, was.successes + 1);
	zassert_equal(link.closes, 1);
	zassert_true(link.waits > 0);
}

/* A reply that never comes: given up after CONFIG_TRACEGALE_TIMEOUT_MS, and the link closed. */
ZTEST(steps, test_no_reply)
{
	struct tracegale_status was = now();
	int64_t started;

	link.reply_ms = -1;
	RUN_UNTIL(link.sent[TG_HELLO] == 1);
	started = k_uptime_get();
	(void)run_engine();
	zassert_within(k_uptime_get() - started, CONFIG_TRACEGALE_TIMEOUT_MS, 50);
	zassert_equal(now().successes, was.successes);
	zassert_equal(now().last_error, TRACEGALE_ERR_TIMEOUT);
	zassert_equal(now().state, TRACEGALE_STATE_BACKING_OFF);
	zassert_equal(link.closes, 1);
	zassert_equal(link.sent[TG_METRICS], 0, "nothing more is sent on it");
}

/* A message that never goes out is the same. */
ZTEST(steps, test_no_room_to_send)
{
	link.send_ms = -1;
	(void)run_engine();
	zassert_equal(now().last_error, TRACEGALE_ERR_TIMEOUT);
	zassert_equal(link.closes, 1);
}

/* A link that never finishes connecting is told to stop. */
ZTEST(steps, test_never_connects)
{
	int64_t started = k_uptime_get();

	link.open_ms = -1;
	(void)run_engine();
	zassert_within(k_uptime_get() - started, 120000, 200);
	zassert_equal(now().last_error, TRACEGALE_ERR_TIMEOUT);
	zassert_equal(link.closes, 1, "closed while it was connecting");
}

/* One that fails isn't closed: it has cleaned up after itself. */
ZTEST(steps, test_a_failed_connection)
{
	link.open_rc = -TRACEGALE_ERR_TLS;
	(void)run_engine();
	zassert_equal(now().last_error, TRACEGALE_ERR_TLS);
	zassert_equal(now().last_error_detail, 77);
	zassert_equal(link.closes, 0);
}

/* The application erases the device from its own loop, with an attempt half way. That ends the attempt first, whatever it was
 * doing, and doesn't wait for it.
 */
static void erase_at(int64_t ms)
{
	int64_t started;
	uint32_t wait;

	before(NULL);
	(void)tracegale_run_engine();
	started = k_uptime_get();
	while (k_uptime_get() - started < ms) {
		step_engine(5);
	}
	zassert_equal(now().state, TRACEGALE_STATE_CONNECTING, "after %lld ms", ms);
	started = k_uptime_get();
	zassert_ok(tracegale_provision_erase());
	zassert_true(k_uptime_get() - started < 50, "it waited");
	zassert_equal(link.erases, 1);
	zassert_equal(link.closes, link.opens, "after %lld ms", ms);
	wait = tracegale_run_engine();
	zassert_equal(wait, TRACEGALE_ENGINE_IDLE);
	zassert_equal(now().state, TRACEGALE_STATE_UNPROVISIONED);
	zassert_equal(link.opens, 1, "nothing more is attempted");
}

ZTEST(steps, test_erased_at_any_moment)
{
	/* While connecting, while HELLO is on its way, while waiting for its reply, and in the metrics after it. */
	for (int64_t ms = 50; ms < 1500 + 400; ms += 90) {
		erase_at(ms);
	}
}

/* New credentials end the attempt too, and the next one starts at once with them. */
ZTEST(steps, test_provisioned_again_meanwhile)
{
	struct tracegale_status was;

	RUN_UNTIL(link.sent[TG_HELLO] == 1);
	was = now();
	FAKE_PROVISION();
	zassert_equal(link.closes, 1);
	zassert_true(atomic_get(&woken) > 0);
	(void)run_engine();
	zassert_equal(link.opens, 2);
	zassert_equal(now().successes, was.successes + 1);
	zassert_equal(now().last_error, was.last_error, "that was no failure");
}

/* Another attempt, at once. */
static void check_in_again(void)
{
	link.got[0] = '\0';
	tracegale_connect_now();
	(void)run_engine();
}

#define EXPECT_GOT(expected) zassert_str_equal(link.got, expected, "the server got %s, not %s", link.got, expected)

/* A report that never gets through, such as a message that some network on the way always loses. It costs an update nothing but a new
 * connection, and the other reports one check-in.
 */
ZTEST(steps, test_a_report_that_is_always_lost)
{
	struct tracegale_status was = now();

	due.report = true;
	due.update = true;
	link.lose = REPORT;
	(void)run_engine();
	EXPECT_GOT("1H 2U");
	zassert_equal(link.opens, 2);
	zassert_equal(link.closes, 2);
	zassert_equal(now().last_error, TRACEGALE_ERR_TIMEOUT);
	zassert_equal(now().state, TRACEGALE_STATE_BACKING_OFF, "so what was lost is sent again soon");

	/* From now on it goes after the others. */
	check_in_again();
	EXPECT_GOT("3H 3M 4U");
	check_in_again();
	EXPECT_GOT("5H 5M 6U");
	zassert_equal(now().successes, was.successes);

	/* Once it gets through, all is as before. */
	link.lose = 0;
	check_in_again();
	EXPECT_GOT("7H 7M 7R 7U");
	zassert_equal(now().successes, was.successes + 1);
	check_in_again();
	EXPECT_GOT("8H 8R 8M 8U");
}

/* With two that are always lost, each goes first in turn, so the third still gets through every other time. */
ZTEST(steps, test_two_reports_that_are_always_lost)
{
	due.report = true;
	due.update = true;
	link.lose = REPORT;
	(void)run_engine();
	EXPECT_GOT("1H 2U");
	link.lose = TG_METRICS;
	check_in_again();
	EXPECT_GOT("3H 4U");
	check_in_again();
	EXPECT_GOT("5H 5R 6U");
	link.lose = 0;
	check_in_again();
	EXPECT_GOT("7H 7R 7M 7U");
}

/* An update with nothing to say needs no new connection. */
ZTEST(steps, test_no_new_connection_for_nothing)
{
	due.report = true;
	link.lose = REPORT;
	(void)run_engine();
	EXPECT_GOT("1H");
	zassert_equal(link.opens, 1);
	zassert_equal(link.closes, 1);
	link.lose = 0;
	check_in_again();
}

/* The server's refusal of one report leaves the connection as it was, so all the others go on. The check-in fails at its end. */
ZTEST(steps, test_a_refused_report)
{
	struct tracegale_status was = now();

	due.report = true;
	due.update = true;
	link.refuse = REPORT;
	(void)run_engine();
	EXPECT_GOT("1H 1R 1M 1U");
	zassert_equal(link.opens, 1);
	zassert_equal(now().last_error, TRACEGALE_ERR_SERVER);
	zassert_equal(now().last_server_error, TG_WIRE_ERR_SERVER_BUSY);
	zassert_equal(now().successes, was.successes);
	zassert_equal(now().state, TRACEGALE_STATE_BACKING_OFF);
	/* The metrics' refusal doesn't fail it: there's nothing to send again. */
	link.refuse = TG_METRICS;
	check_in_again();
	EXPECT_GOT("2H 2R 2M 2U");
	zassert_equal(now().successes, was.successes + 1);
}

/* A server that's too busy says when to come back. The device comes no sooner, whatever was refused, and no later than its longest backoff,
 * whatever the server says.
 */
ZTEST(steps, test_the_server_says_when_to_come_back)
{
	static const int refused[] = {TG_HELLO, REPORT};

	for (size_t i = 0; i < ARRAY_SIZE(refused); i++) {
		due.report = true;
		link.refuse = refused[i];
		link.refuse_wait_s = 12;
		check_in_again();
		zassert_equal(now().state, TRACEGALE_STATE_BACKING_OFF);
		zassert_within(now().next_attempt_s, 12, 4, "asked to wait 12 s, it waits %u s", now().next_attempt_s);
		link.refuse_wait_s = UINT32_MAX;
		check_in_again();
		zassert_within(now().next_attempt_s, CONFIG_TRACEGALE_BACKOFF_MAX_S, 5, "asked to wait for ever, it waits %u s", now().next_attempt_s);
		link.refuse = 0;
		check_in_again();
		zassert_equal(now().state, TRACEGALE_STATE_IDLE);
	}
}

/* The new connection doesn't open: the update hears that its message is lost, once, and that's the end. */
ZTEST(steps, test_the_new_connection_fails)
{
	due.report = true;
	due.update = true;
	link.lose = REPORT;
	RUN_UNTIL(link.dead);
	link.open_rc = -TRACEGALE_ERR_CONNECT;
	(void)run_engine();
	EXPECT_GOT("1H");
	zassert_equal(link.opens, 2);
	zassert_equal(link.closes, 1);
	zassert_equal(due.update_lost, 1);
	zassert_equal(now().last_error, TRACEGALE_ERR_CONNECT);
	link.open_rc = 0;
	link.lose = 0;
	check_in_again();
	EXPECT_GOT("3H 3M 3R 3U");
}

/* The device is erased while the update waits for its new connection. */
ZTEST(steps, test_erased_while_an_update_waits_to_connect)
{
	due.report = true;
	due.update = true;
	link.lose = REPORT;
	RUN_UNTIL(link.opens == 2);
	zassert_ok(tracegale_provision_erase());
	zassert_equal(link.closes, 2);
	zassert_equal(due.update_lost, 1);
	zassert_equal(tracegale_run_engine(), TRACEGALE_ENGINE_IDLE);
	zassert_equal(link.opens, 2, "nothing more is attempted");
	link.lose = 0;
	FAKE_PROVISION();
	(void)run_engine();
	EXPECT_GOT("1H 3H 3M 3R 3U");
}

/* Between the connection closing and the attempt's last step, there's nothing left to end: how it went counts. */
ZTEST(steps, test_provisioned_just_after_it_closed)
{
	struct tracegale_status was = now();

	RUN_UNTIL(link.closes == 1);
	zassert_equal(now().state, TRACEGALE_STATE_CONNECTING);
	FAKE_PROVISION();
	zassert_equal(link.closes, 1);
	zassert_equal(now().successes, was.successes + 1);
	zassert_equal(now().state, TRACEGALE_STATE_IDLE);
	(void)run_engine();
	zassert_equal(now().successes, was.successes + 2, "and the new credentials are tried at once");
}

/* What a report held when its attempt was ended is sent by the next one. */
TRACEGALE_METRIC_COUNTER_DEFINE(doors);

static bool message_holds_three_doors(void)
{
	static const uint8_t item[] = {0x65, 'd', 'o', 'o', 'r', 's', 3};

	for (size_t i = 0; i + sizeof(item) <= link.len; i++) {
		if (memcmp(&link.message[i], item, sizeof(item)) == 0) {
			return true;
		}
	}
	return false;
}

ZTEST(steps, test_nothing_is_lost_with_an_attempt)
{
	uint32_t sent;

	/* What earlier tests left goes first. */
	(void)run_engine();
	sent = now().metrics_sent;
	TRACEGALE_METRIC_ADD(doors, 3);
	tracegale_connect_now();
	memset(link.sent, 0, sizeof(link.sent));
	RUN_UNTIL(link.sent[TG_METRICS] == 1);
	zassert_true(message_holds_three_doors());
	/* Before its acknowledgement: */
	FAKE_PROVISION();
	zassert_equal(now().metrics_sent, sent);
	RUN_UNTIL(link.sent[TG_METRICS] == 2);
	zassert_true(message_holds_three_doors(), "sent again");
	(void)run_engine();
	zassert_equal(now().metrics_sent, sent + 1);
}

/* Reads one event, which must be there and be of this kind. */
static struct tracegale_event expect_event(enum tracegale_event_kind kind)
{
	struct tracegale_event event = {0};

	zassert_true(tracegale_get_event(&event), "no event, but %d expected", kind);
	zassert_equal(event.kind, kind, "event %d, not %d", event.kind, kind);
	return event;
}

static void expect_no_event(void)
{
	struct tracegale_event event = {0};

	zassert_false(tracegale_get_event(&event), "event %d, and none expected", event.kind);
}

/* Reading late loses nothing but the older ones of a kind, which are counted, and what's read last happened last. */
ZTEST(steps, test_events)
{
	struct tracegale_event event;

	while (tracegale_get_event(&event)) {
	}
	(void)run_engine();
	(void)expect_event(TRACEGALE_EVENT_CHECKED_IN);
	expect_no_event();

	link.open_rc = -TRACEGALE_ERR_TLS;
	for (int i = 0; i < 3; i++) {
		tracegale_connect_now();
		(void)run_engine();
	}
	link.open_rc = 0;
	tracegale_connect_now();
	(void)run_engine();
	event = expect_event(TRACEGALE_EVENT_FAILED);
	zassert_equal(event.value, TRACEGALE_ERR_TLS);
	zassert_equal(event.detail, 77);
	zassert_equal(event.missed, 2);
	event = expect_event(TRACEGALE_EVENT_CHECKED_IN);
	zassert_equal(event.missed, 0);
	expect_no_event();

	/* The other way round: a check-in, then a failure. */
	tracegale_connect_now();
	(void)run_engine();
	link.reply_ms = -1;
	tracegale_connect_now();
	(void)run_engine();
	(void)expect_event(TRACEGALE_EVENT_CHECKED_IN);
	event = expect_event(TRACEGALE_EVENT_FAILED);
	zassert_equal(event.value, TRACEGALE_ERR_TIMEOUT);
	expect_no_event();
}

/* Another thread's check-in: the application's loop is woken to read what came of it. */
ZTEST(steps, test_an_event_wakes_the_loop)
{
	struct tracegale_event event;

	(void)run_engine();
	while (tracegale_get_event(&event)) {
	}
	atomic_clear(&woken);
	zassert_ok(tracegale_check_in(K_FOREVER));
	zassert_equal(atomic_get(&woken), 1);
	(void)expect_event(TRACEGALE_EVENT_CHECKED_IN);
}

/* Where there's more than one thread. */
#if defined(__ZEPHYR__)
static K_THREAD_STACK_DEFINE(other_stack, 4096);
static struct k_thread other;
static int other_rc;

static void other_check_in(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	other_rc = tracegale_check_in(K_FOREVER);
}

static void start_other(void)
{
	other_rc = 99;
	k_thread_create(&other, other_stack, K_THREAD_STACK_SIZEOF(other_stack), other_check_in, NULL, NULL, NULL,
			K_PRIO_PREEMPT(1), 0, K_NO_WAIT);
}

/* While another thread's tracegale_check_in() has the attempt, the engine leaves it alone, and is woken when it's over. */
ZTEST(steps, test_the_engine_beside_a_check_in)
{
	uint32_t attempts = now().attempts;
	uint32_t wait;

	start_other();
	k_msleep(100);
	atomic_clear(&woken);
	zassert_equal(tracegale_run_engine(), TRACEGALE_ENGINE_IDLE);
	zassert_ok(k_thread_join(&other, K_SECONDS(10)));
	zassert_ok(other_rc);
	zassert_true(atomic_get(&woken) >= 1, "or the engine would never run again");
	wait = tracegale_run_engine();
	zassert_true(wait > 5000 && wait <= 10000, "the next is due an interval later: %u ms", wait);
	zassert_equal(now().attempts, attempts + 1);
}

/* The device is erased while another thread's check-in is under way: that thread ends it, so its link has calls from one thread
 * only, and the erase doesn't wait for the rest of it.
 */
ZTEST(steps, test_erased_during_another_threads_check_in)
{
	int64_t started;

	for (int ms = 100; ms < 1500 + 400; ms += 300) {
		before(NULL);
		start_other();
		k_msleep(ms);
		zassert_equal(now().state, TRACEGALE_STATE_CONNECTING);
		started = k_uptime_get();
		zassert_ok(tracegale_provision_erase());
		zassert_true(k_uptime_get() - started < 600, "%lld ms", k_uptime_get() - started);
		zassert_equal(link.closes, 1);
		zassert_equal(link.erases, 1);
		zassert_ok(k_thread_join(&other, K_SECONDS(1)));
		zassert_equal(other_rc, -TRACEGALE_ERR_SEND, "%d", other_rc);
	}
}

/* A check-in asked for in the middle of the engine's attempt takes that one to its end. */
ZTEST(steps, test_a_check_in_during_the_engines_attempt)
{
	uint32_t attempts = now().attempts;

	RUN_UNTIL(link.sent[TG_HELLO] == 1);
	zassert_ok(tracegale_check_in(K_FOREVER));
	zassert_equal(now().attempts, attempts + 1, "not a second one");
	zassert_equal(link.opens, 1);
}

/* Two at once share one attempt, and both get its result. The second waits no longer than it was told. */
ZTEST(steps, test_two_check_ins)
{
	uint32_t attempts = now().attempts;

	start_other();
	k_msleep(100);
	zassert_equal(tracegale_check_in(K_MSEC(50)), -TRACEGALE_ERR_TIMEOUT);
	zassert_ok(tracegale_check_in(K_SECONDS(10)));
	zassert_ok(k_thread_join(&other, K_SECONDS(10)));
	zassert_ok(other_rc);
	zassert_equal(now().attempts, attempts + 1);
}
#endif

/* After 49.7 days, a clock that counts milliseconds in 32 bits starts over. The schedule must not notice: each check-in comes when it's due and
 * takes as long as before. The simulator gets there in an instant.
 */
ZTEST(steps, test_the_millisecond_clock_starts_over)
{
	const int64_t turn = (int64_t)UINT32_MAX + 1;
	const int64_t over = (k_uptime_get() / turn + 1) * turn;
	const int64_t before_it = over - 6 * CONFIG_TRACEGALE_CHECKIN_INTERVAL_S * MSEC_PER_SEC;
	uint32_t slowest;

	if (!IS_ENABLED(CONFIG_ARCH_POSIX)) {
		ztest_test_skip();
	}
	/* The application was busy elsewhere for seven weeks, so a check-in is long due. */
	while (k_uptime_get() < before_it) {
		k_msleep((int32_t)MIN(before_it - k_uptime_get(), 24 * 3600 * MSEC_PER_SEC));
	}
	(void)run_engine();
	slowest = now().longest_step_ms;
	for (int i = 0; i < 12; i++) {
		struct tracegale_status was = now();
		int64_t ended = k_uptime_get();
		uint32_t wait = tracegale_run_engine();

		zassert_within(wait, CONFIG_TRACEGALE_CHECKIN_INTERVAL_S * MSEC_PER_SEC, 100, "%u ms until check-in %d", wait, i);
		zassert_within(was.next_attempt_s, CONFIG_TRACEGALE_CHECKIN_INTERVAL_S, 1);
		k_msleep(wait);
		link.sent[TG_METRICS] = 0;
		(void)run_engine();
		zassert_equal(now().successes, was.successes + 1, "check-in %d", i);
		zassert_equal(link.sent[TG_METRICS], 1);
		zassert_within(k_uptime_get() - ended, wait + 1500 + 3 * 230, 300, "check-in %d took %d ms", i, (int)(k_uptime_get() - ended - wait));
	}
	zassert_true(k_uptime_get() > over, "the clock never started over");
	zassert_equal(now().longest_step_ms, slowest);
}

ZTEST_SUITE(steps, NULL, NULL, before, NULL, NULL);
