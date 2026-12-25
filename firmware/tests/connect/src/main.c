/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The thread that connects for tracegale_run_engine() (src/connect.c), with a connection that takes a second to open. What matters
 * is that a connection has one owner at every moment: none is left open when the engine gives up on it, and none is closed twice.
 */

#include <errno.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/tls_credentials.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "compat.h"
#include "connect.h"
#include "core.h"
#include "cred.h"
#include "tls_socket.h"
#include "transport.h"

#define CONNECT_MS 1000

static atomic_t begun;
static atomic_t opened;
static atomic_t closed;
static atomic_t connect_rc;
static k_tid_t connected_on;

static int slow_connect(int *detail)
{
	atomic_inc(&begun);
	connected_on = k_current_get();
	k_msleep(CONNECT_MS);
	*detail = 42;
	if (atomic_get(&connect_rc) != 0) {
		return atomic_get(&connect_rc);
	}
	zassert_equal(atomic_inc(&opened), atomic_get(&closed), "one connection at a time");
	return 0;
}

static void slow_disconnect(void)
{
	atomic_inc(&closed);
}

static const struct tg_connector connector = {.connect = slow_connect, .disconnect = slow_disconnect};

static atomic_t woken;

static void on_wake(void *context)
{
	ARG_UNUSED(context);
	atomic_inc(&woken);
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	(void)tg_connect_stop();
	tg_connect_settle();
	atomic_clear(&begun);
	atomic_clear(&opened);
	atomic_clear(&closed);
	atomic_clear(&connect_rc);
	atomic_clear(&woken);
	tracegale_set_wake_handler(on_wake, NULL);
	/* As the first call of tracegale_run_engine() does. */
	tg_connect_elsewhere = tg_connect_on_thread;
}

/* It connects on its own thread, says so once it's done, and hands the connection over. */
ZTEST(connect, test_connects_elsewhere)
{
	int64_t started = k_uptime_get();
	int detail = 0;

	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	zassert_equal(k_uptime_get(), started, "neither call waited");
	k_msleep(CONNECT_MS / 2);
	zassert_equal(atomic_get(&begun), 1);
	zassert_not_equal(connected_on, k_current_get());
	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	zassert_equal(atomic_get(&woken), 0);
	k_msleep(CONNECT_MS);
	zassert_equal(atomic_get(&woken), 1, "the engine should be woken once it's connected");
	zassert_equal(tg_connect(&connector, &detail), 0);
	zassert_equal(detail, 42);
	zassert_equal(atomic_get(&opened), 1);
	zassert_equal(atomic_get(&closed), 0);
	/* It's the engine's now, so stopping isn't the thread's business. */
	zassert_false(tg_connect_stop());
}

ZTEST(connect, test_a_failure)
{
	int detail = 0;

	atomic_set(&connect_rc, -TRACEGALE_ERR_TLS);
	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	k_msleep(CONNECT_MS + 10);
	zassert_equal(tg_connect(&connector, &detail), -TRACEGALE_ERR_TLS);
	zassert_equal(detail, 42);
	/* The next call starts another. */
	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	k_msleep(10);
	zassert_equal(atomic_get(&begun), 2);
}

/* The engine gives up while it's connecting: the connection is closed as soon as it opens. */
ZTEST(connect, test_given_up_while_connecting)
{
	int detail = 0;

	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	k_msleep(CONNECT_MS / 2);
	zassert_true(tg_connect_stop());
	zassert_equal(atomic_get(&closed), 0, "it isn't open yet");
	/* Asked for again meanwhile: once the unwanted one is out of the way. */
	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	zassert_equal(atomic_get(&begun), 1);
	k_msleep(CONNECT_MS);
	zassert_equal(atomic_get(&opened), 1);
	zassert_equal(atomic_get(&closed), 1);
	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	k_msleep(CONNECT_MS + 10);
	zassert_equal(tg_connect(&connector, &detail), 0);
	zassert_equal(atomic_get(&begun), 2);
	zassert_equal(atomic_get(&opened), 2);
	zassert_equal(atomic_get(&closed), 1);
}

/* It gives up between the connection opening and hearing of it. */
ZTEST(connect, test_given_up_once_connected)
{
	int detail = 0;

	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	k_msleep(CONNECT_MS + 10);
	zassert_equal(atomic_get(&opened), 1);
	zassert_true(tg_connect_stop());
	zassert_equal(atomic_get(&closed), 1);
	zassert_false(tg_connect_stop(), "closed once");
	zassert_equal(atomic_get(&closed), 1);
}

/* Before the credentials change, nothing may be using them: that waits for the thread, and only for it. */
ZTEST(connect, test_settles)
{
	int64_t started = k_uptime_get();
	int detail = 0;

	tg_connect_settle();
	zassert_equal(k_uptime_get(), started, "nothing to wait for");
	zassert_equal(tg_connect(&connector, &detail), TG_LINK_BUSY);
	k_msleep(CONNECT_MS / 2);
	zassert_true(tg_connect_stop());
	tg_connect_settle();
	zassert_within(k_uptime_get() - started, CONNECT_MS, 30);
	zassert_equal(atomic_get(&closed), 1);
}

/* Where waiting is fine, no thread is needed: the caller connects. */
ZTEST(connect, test_connects_here)
{
	int64_t started = k_uptime_get();
	int detail = 0;

	tg_connect_elsewhere = NULL;
	zassert_ok(tg_connect(&connector, &detail));
	zassert_true(k_uptime_get() - started >= CONNECT_MS);
	zassert_equal(connected_on, k_current_get());
	zassert_equal(detail, 42);
}

/* The server's address, in place of the store's: a device can only be provisioned with credentials that TLS can load. */
const char *__wrap_tg_store_host(void)
{
	return "10.9.8.7";
}

uint16_t __wrap_tg_store_port(void)
{
	return 8443;
}

/* Without an address, Zephyr's connect() says the same as for credentials that TLS can't load. The device tells the two apart. */
ZTEST(connect, test_no_network_yet)
{
	struct net_if *iface = net_if_get_default();
	struct tg_in_addr loopback;
	int detail = 0;
	int sock;
	int rc;

	/* Zephyr wants something under the tag, and loads everything but this at once. */
	zassert_ok(tls_credential_add(tg_cred_sec_tag(), TLS_CREDENTIAL_PSK_ID, "none", 4));
	zassert_ok(net_addr_pton(TG_AF_INET, "127.0.0.1", &loopback));
	zassert_true(net_if_ipv4_addr_rm(iface, &loopback));
	rc = tg_tls_open(&sock, &detail);
	zassert_equal(rc, -TRACEGALE_ERR_CONNECT, "rc %d, detail %d", rc, detail);
	zassert_equal(detail, ENETUNREACH, "detail %d", detail);

	/* With one, there's a network to try. Nobody answers there. */
	zassert_not_null(net_if_ipv4_addr_add(iface, &loopback, NET_ADDR_MANUAL, 0));
	rc = tg_tls_open(&sock, &detail);
	zassert_equal(rc, -TRACEGALE_ERR_CONNECT, "rc %d, detail %d", rc, detail);
	zassert_not_equal(detail, ENETUNREACH);
	zassert_ok(tls_credential_delete(tg_cred_sec_tag(), TLS_CREDENTIAL_PSK_ID));
}

ZTEST_SUITE(connect, NULL, NULL, before, NULL, NULL);
