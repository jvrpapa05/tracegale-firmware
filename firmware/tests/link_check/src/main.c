/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests tracegale_check_link(): it finds nothing wrong with a good connection, and finds each mistake that a connection here makes,
 * most of them ones that modems and their drivers do make.
 */

#include <string.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "fake_creds.h"
#include "transport.h"
#include "wire.h"

#define CONNECT_MS 30
#define REPLY_MS   10

static const char *const mistakes[] = {
	"never verifies the server",
	"drops zeros",
	"sends 7 bits",
	"ends a message at Ctrl-Z",
	"cuts a message at 200 bytes",
	"runs out of connections",
	"can't connect after it was refused",
	"replies with another message's ID",
	"never replies",
	"loses all but the last of several messages",
#if !defined(TEST_TRANSPORT_THAT_WAITS)
	"has something to receive before anything was sent",
	"can't connect after it was stopped",
	"waits two seconds in a call",
#endif
};
static const char *mistake;

static bool link_does(const char *what)
{
	return mistake != NULL && strcmp(mistake, what) == 0;
}

/* The connection, and the replies on their way, in the order in which they were asked for. */
static struct {
	bool open;
	bool connecting;
	int64_t since;
	int opened;
	int refused;
	int stopped;
	/* How long a closed connection's memory stays in use, of two connections' worth, and how often there was none. */
	int held_for_ms;
	int64_t closed_at[2];
	int held;
	struct {
		uint8_t data[CONFIG_TRACEGALE_MAX_MESSAGE];
		size_t len;
		int64_t at;
	} replies[8];
	int count;
} link;

static bool server_is_verified(void)
{
	size_t len;
	const uint8_t *ca = tg_store_credential(TRACEGALE_CREDENTIAL_CA, &len);

	return link_does("never verifies the server") || (len == sizeof(fake_cert) && memcmp(ca, fake_cert, len) == 0);
}

/* What the link does to a message on its way, in either direction. @return its length. */
static size_t carry(uint8_t *to, const uint8_t *from, size_t len)
{
	size_t n = 0;

	for (size_t i = 0; i < len; i++) {
		if ((link_does("drops zeros") && from[i] == 0) || (link_does("cuts a message at 200 bytes") && i >= 200)) {
			continue;
		}
		if (link_does("ends a message at Ctrl-Z") && from[i] == 0x1a) {
			break;
		}
		to[n++] = link_does("sends 7 bits") ? from[i] & 0x7f : from[i];
	}
	return n;
}

/* The server, which answers as a real one does. */
static void answer(const uint8_t *tx, size_t len)
{
	static uint8_t came[CONFIG_TRACEGALE_MAX_MESSAGE], reply[CONFIG_TRACEGALE_MAX_MESSAGE];
	size_t got = carry(came, tx, len);
	struct tg_message msg = {0};
	struct tg_writer w;

	if (link_does("never replies")) {
		return;
	}
	if (tg_read_message(came, got, &msg) != 0) {
		tg_write_begin(&w, reply, sizeof(reply), TG_ERROR, 0, 1);
		tg_write_uint(&w, 0, 1);
	} else if (msg.type == TG_HELLO) {
		tg_write_begin(&w, reply, sizeof(reply), TG_ACK, msg.id, 0);
	} else {
		tg_write_begin(&w, reply, sizeof(reply), TG_ERROR, msg.id + (link_does("replies with another message's ID") ? 1 : 0), 1);
		tg_write_uint(&w, 0, 3);
	}
	if (link_does("loses all but the last of several messages")) {
		link.count = 0;
	}
	zassert_true(link.count < (int)ARRAY_SIZE(link.replies));
	link.replies[link.count].len = carry(link.replies[link.count].data, reply, w.len);
	link.replies[link.count].at = k_uptime_get() + REPLY_MS;
	link.count++;
}

/* The last of them first, since a server may answer in any order. */
static int take_reply(uint8_t *rx, size_t cap, size_t *len)
{
	int last = link.count - 1;

	if (last < 0 || k_uptime_get() < link.replies[last].at) {
		return TG_LINK_BUSY;
	}
	zassert_true(link.replies[last].len <= cap);
	*len = link.replies[last].len;
	memcpy(rx, link.replies[last].data, *len);
	link.count--;
	return 0;
}

static int connected(int *detail)
{
	if (!server_is_verified()) {
		link.refused++;
		*detail = 42;
		return -TRACEGALE_ERR_TLS;
	}
	if ((link_does("runs out of connections") && link.opened >= 5) || (link_does("can't connect after it was refused") && link.refused > 0) ||
	    (link_does("can't connect after it was stopped") && link.stopped > 0)) {
		*detail = 23;
		return -TRACEGALE_ERR_CONNECT;
	}
	if (link.held_for_ms > 0 && k_uptime_get() < MIN(link.closed_at[0], link.closed_at[1]) + link.held_for_ms) {
		link.held++;
		*detail = 2;
		return -TRACEGALE_ERR_CONNECT;
	}
	link.opened++;
	link.open = true;
	link.count = 0;
	return 0;
}

static void link_close(void)
{
	if (link.connecting) {
		link.stopped++;
	}
	if (link.open) {
		link.closed_at[link.closed_at[1] < link.closed_at[0]] = k_uptime_get();
	}
	link.open = false;
	link.connecting = false;
	link.count = 0;
}

#if defined(TEST_TRANSPORT_THAT_WAITS)

static int wait_open(int *detail)
{
	k_msleep(CONNECT_MS);
	return connected(detail);
}

static int wait_send(const uint8_t *tx, size_t tx_len, int *detail)
{
	ARG_UNUSED(detail);
	zassert_true(link.open);
	answer(tx, tx_len);
	return 0;
}

static int wait_receive(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	ARG_UNUSED(detail);
	for (int waited = 0; waited < CONFIG_TRACEGALE_TIMEOUT_MS; waited += REPLY_MS) {
		if (take_reply(rx, rx_cap, rx_len) == 0) {
			return 0;
		}
		k_msleep(REPLY_MS);
	}
	return -TRACEGALE_ERR_TIMEOUT;
}

static int wait_exchange(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	(void)wait_send(tx, tx_len, detail);
	return wait_receive(rx, rx_cap, rx_len, detail);
}

const struct tg_transport *tg_transport_get(void)
{
	static const struct tg_transport transport = {.open = wait_open, .exchange = wait_exchange, .close = link_close, .send = wait_send,
						      .receive = wait_receive};

	return &transport;
}

#else

static int slow_open(int *detail)
{
	if (!link.connecting) {
		link.connecting = true;
		link.since = k_uptime_get();
	}
	if (k_uptime_get() < link.since + CONNECT_MS) {
		return TG_LINK_BUSY;
	}
	link.connecting = false;
	return connected(detail);
}

static int slow_send(const uint8_t *tx, size_t tx_len, int *detail)
{
	ARG_UNUSED(detail);
	zassert_true(link.open);
	if (link_does("waits two seconds in a call")) {
		k_msleep(2000);
	}
	answer(tx, tx_len);
	return 0;
}

static int slow_receive(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	ARG_UNUSED(detail);
	zassert_true(link.open);
	if (link_does("has something to receive before anything was sent") && link.count == 0) {
		*rx_len = 1;
		return 0;
	}
	return take_reply(rx, rx_cap, rx_len);
}

const struct tg_link *tg_link_get(void)
{
	static const struct tg_link good = {.open = slow_open, .send = slow_send, .receive = slow_receive, .close = link_close, .pipeline = true};

	return &good;
}

#endif

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	mistake = NULL;
	memset(&link, 0, sizeof(link));
	link.closed_at[0] = link.closed_at[1] = -100000;
	(void)tracegale_provision_server("server.example", 8443);
	(void)tracegale_provision_credential(TRACEGALE_CREDENTIAL_CA, fake_cert, sizeof(fake_cert));
	(void)tracegale_provision_credential(TRACEGALE_CREDENTIAL_DEVICE_CERT, fake_cert, sizeof(fake_cert));
	(void)tracegale_provision_credential(TRACEGALE_CREDENTIAL_DEVICE_KEY, fake_key_pkcs8, sizeof(fake_key_pkcs8));
	zassert_ok(tracegale_provision_commit());
}

ZTEST(link_check, test_a_good_connection_passes)
{
	size_t len;

	zassert_equal(tracegale_check_link(), 0);
	zassert_equal(link.refused, 1, "it was tried with another CA");
	zassert_false(link.open, "and left closed");
	zassert_mem_equal(tg_store_credential(TRACEGALE_CREDENTIAL_CA, &len), fake_cert, sizeof(fake_cert), "with the server's CA back in place");
	zassert_equal(len, sizeof(fake_cert));
	zassert_ok(tracegale_check_in(K_SECONDS(5)), "a check-in works after it");
}

ZTEST(link_check, test_each_mistake_is_found)
{
	for (size_t i = 0; i < ARRAY_SIZE(mistakes); i++) {
		before(NULL);
		mistake = mistakes[i];
		int found = tracegale_check_link();

		TC_PRINT("  %s: %d\n", mistakes[i], found);
		zassert_true(found > 0, "not found: %s", mistakes[i]);
	}
}

/* As with a small network stack, which keeps a closed connection's memory for a while. */
ZTEST(link_check, test_connections_given_back_late_are_not_wrong)
{
	link.held_for_ms = 2000;
	zassert_equal(tracegale_check_link(), 0);
	zassert_true(link.held > 0, "it happened");
}

ZTEST(link_check, test_needs_a_server)
{
	zassert_ok(tracegale_provision_erase());
	zassert_equal(tracegale_check_link(), -TRACEGALE_ERR_NOT_PROVISIONED);
}

ZTEST_SUITE(link_check, NULL, NULL, before, NULL, NULL);
