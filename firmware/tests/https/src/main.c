/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The HTTPS binding reads responses itself, so that requests can be pipelined: these feed it responses as a server, or
 * nginx in front of one, may send them, several at once, and check that each comes out whole and the next still lines up. No
 * call waits, so they also stop it at every byte, and check that the next call goes on from there.
 */

#include <errno.h>
#include <string.h>
#include <zephyr/net/socket.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>
#include <tracegale/transport.h>

#include "compat.h"

#if KERNEL_VERSION_NUMBER < ZEPHYR_VERSION(4, 3, 99)
#define TEST_AF_UNIX AF_UNIX
#else
#define TEST_AF_UNIX NET_AF_UNIX
#endif

/* Zephyr v3.7 has these only in its own fcntl.h, which the simulator's C library hides. */
#if !defined(ZVFS_F_SETFL)
#define ZVFS_F_SETFL 4
#define ZVFS_O_NONBLOCK 0x4000
#endif

void tg_https_use_socket(int fd);

static int pair[2];
static const struct tg_link *t;

static void put(const char *s)
{
	size_t len = strlen(s);

	zassert_equal(zsock_send(pair[1], s, len, 0), (ssize_t)len);
}

/* Receives one reply, and checks its result and, for a success, its body. */
static void expect(int want_rc, const char *want_body, int want_detail)
{
	uint8_t rx[64];
	size_t len = 99;
	int detail = 0;
	int rc = t->receive(rx, sizeof(rx), &len, &detail);

	zassert_equal(rc, want_rc, "rc %d, detail %d", rc, detail);
	if (want_rc == 0) {
		zassert_equal(len, strlen(want_body), "length %zu", len);
		zassert_mem_equal(rx, want_body, len);
	}
	if (want_detail != 0) {
		zassert_equal(detail, want_detail, "detail %d", detail);
	}
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	zassert_ok(zsock_socketpair(TEST_AF_UNIX, TG_SOCK_STREAM, 0, pair));
	/* A socket pair doesn't look at ZSOCK_MSG_DONTWAIT, which the binding uses, as TLS sockets do. */
	zassert_ok(zsock_fcntl(pair[0], ZVFS_F_SETFL, ZVFS_O_NONBLOCK));
	zassert_ok(zsock_fcntl(pair[1], ZVFS_F_SETFL, ZVFS_O_NONBLOCK));
	t = tg_link_get();
	tg_https_use_socket(pair[0]);
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);
	t->close();
	zsock_close(pair[1]);
}

/* A server that sends more than fits, or never stops, can't hold the caller up: one call reads what a reply takes, and the next goes on
 * from there. The stream stays in step.
 */
ZTEST(https, test_more_than_a_reply)
{
	static char body[901];
	uint8_t rx[64];
	size_t len = 0;
	int detail = 0;

	memset(body, 'x', sizeof(body) - 1);
	put("HTTP/1.1 200 OK\r\nContent-Length: 900\r\n\r\n");
	put(body);
	zassert_equal(t->receive(rx, sizeof(rx), &len, &detail), TG_LINK_BUSY, "it read everything in one call");
	zassert_equal(t->receive(rx, sizeof(rx), &len, &detail), -TRACEGALE_ERR_TOO_LARGE);
	put("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
	expect(0, "ok", 0);
}

/* A response that comes a byte at a time, with a call after each: only the last finds it whole. */
static void expect_bytewise(const char *response, int want_rc, const char *want_body)
{
	uint8_t rx[64];
	size_t len = 99;
	int detail = 0;

	for (size_t i = 0; response[i] != '\0'; i++) {
		int rc;

		zassert_equal(t->receive(rx, sizeof(rx), &len, &detail), TG_LINK_BUSY, "before byte %zu", i);
		zassert_equal(zsock_send(pair[1], &response[i], 1, 0), 1);
		rc = t->receive(rx, sizeof(rx), &len, &detail);
		zassert_equal(rc, response[i + 1] == '\0' ? want_rc : TG_LINK_BUSY, "after byte %zu: %d", i, rc);
	}
	if (want_rc == 0) {
		zassert_equal(len, strlen(want_body), "length %zu", len);
		zassert_mem_equal(rx, want_body, len);
	}
}

/* What send() writes: one POST, with the body after the head. */
ZTEST(https, test_a_request)
{
	static const uint8_t body[] = {0xa1, 0x00, 0x01};
	char got[256] = {0};
	int detail = 0;
	ssize_t n;

	zassert_ok(t->send(body, sizeof(body), &detail));
	n = zsock_recv(pair[1], got, sizeof(got) - 1, 0);
	zassert_true(n > 0);
	zassert_not_null(strstr(got, "POST /v1/m HTTP/1.1\r\n"), "%s", got);
	zassert_not_null(strstr(got, "\r\nHost: "), "%s", got);
	zassert_not_null(strstr(got, "Content-Type: application/vnd.tracegale+cbor\r\n"), "%s", got);
	zassert_not_null(strstr(got, "Content-Length: 3\r\n\r\n"), "%s", got);
	zassert_mem_equal(&got[n - 3], body, 3);
}

/* Several responses arriving together, as they do when requests are pipelined: each is read whole, in order. */
ZTEST(https, test_pipelined_responses)
{
	put("HTTP/1.1 200 OK\r\nServer: nginx\r\nContent-Type: application/vnd.tracegale+cbor\r\nContent-Length: 5\r\n"
	    "Connection: keep-alive\r\n\r\nfirstHTTP/1.1 200 OK\r\ncontent-length:6\r\n\r\nsecond"
	    "HTTP/1.1 200 OK\r\nCONTENT-LENGTH: 0\r\n\r\n");
	expect(0, "first", 0);
	expect(0, "second", 0);
	expect(0, "", 0);
}

/* A chunked body, with an extension and a trailer, which a proxy may send. */
ZTEST(https, test_chunked)
{
	put("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3;x=y\r\nabc\r\nA\r\n0123456789\r\n0\r\nX-T: 1\r\n\r\n"
	    "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nnext");
	expect(0, "abc0123456789", 0);
	expect(0, "next", 0);
}

/* An error status is reported with its code, and its body is read past, so the next response still lines up. So is a body
 * too large for the buffer.
 */
ZTEST(https, test_errors_keep_the_stream_in_step)
{
	put("HTTP/1.1 403 Forbidden\r\nContent-Length: 9\r\n\r\nforbidden");
	put("HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n");
	for (int i = 0; i < 10; i++) {
		put("0123456789");
	}
	put("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
	expect(-TRACEGALE_ERR_HTTP_STATUS, NULL, 403);
	expect(-TRACEGALE_ERR_TOO_LARGE, NULL, 0);
	expect(0, "ok", 0);
}

/* A response that arrives a byte at a time is the same response, wherever a call finds that no more has come. */
ZTEST(https, test_slow_arrival)
{
	expect_bytewise("HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabc", 0, "abc");
	expect_bytewise("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3;x=y\r\nabc\r\nA\r\n0123456789\r\n0\r\nX-T: 1\r\n\r\n", 0,
			"abc0123456789");
	expect_bytewise("HTTP/1.1 403 Forbidden\r\nContent-Length: 9\r\n\r\nforbidden", -TRACEGALE_ERR_HTTP_STATUS, NULL);
	expect_bytewise("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", 0, "");
	/* The one after them still lines up. */
	put("HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nnext");
	expect(0, "next", 0);
}

/* A request that the connection takes only part of at a time is the same request. */
ZTEST(https, test_a_request_in_parts)
{
	static uint8_t body[CONFIG_NET_SOCKETPAIR_BUFFER_SIZE];
	static char got[CONFIG_NET_SOCKETPAIR_BUFFER_SIZE + 400];
	size_t n = 0;
	int detail = 0;
	int parts = 0;
	int rc;

	for (size_t i = 0; i < sizeof(body); i++) {
		body[i] = (uint8_t)i;
	}
	do {
		ssize_t more;

		rc = t->send(body, sizeof(body), &detail);
		zassert_true(rc == 0 || rc == TG_LINK_BUSY, "rc %d", rc);
		parts++;
		/* A little at a time, so that the pair stays nearly full. */
		more = zsock_recv(pair[1], &got[n], 50, 0);
		n += MAX(more, 0);
	} while (rc == TG_LINK_BUSY);
	zassert_true(parts > 2, "%d parts", parts);
	while (zsock_recv(pair[1], &got[n], 1, 0) == 1) {
		n++;
	}
	zassert_not_null(strstr(got, "Content-Length: 1024\r\n\r\n"), "%s", got);
	zassert_mem_equal(&got[n - sizeof(body)], body, sizeof(body));
	zassert_is_null(strstr(&got[4], "POST"), "the head goes once");
}

ZTEST(https, test_bad_responses)
{
	put("HTTP/1.1 200 OK\r\n\r\n");
	expect(-TRACEGALE_ERR_BAD_REPLY, NULL, 0);
}

ZTEST(https, test_not_http)
{
	put("SSH-2.0-OpenSSH\r\n\r\n");
	expect(-TRACEGALE_ERR_BAD_REPLY, NULL, 0);
}

ZTEST(https, test_a_line_too_long)
{
	char line[600];

	memset(line, 'a', sizeof(line));
	put("HTTP/1.1 200 OK\r\nX-Long: ");
	zassert_equal(zsock_send(pair[1], line, sizeof(line), 0), (ssize_t)sizeof(line));
	expect(-TRACEGALE_ERR_BAD_REPLY, NULL, 0);
}

ZTEST(https, test_bad_length)
{
	put("HTTP/1.1 200 OK\r\nContent-Length: 12x\r\n\r\n");
	expect(-TRACEGALE_ERR_BAD_REPLY, NULL, 0);
}

/* Nothing, or half a response: the call returns at once, and leaves it to the core how long to go on. */
ZTEST(https, test_nothing_yet)
{
	int64_t started = k_uptime_get();

	expect(TG_LINK_BUSY, NULL, 0);
	put("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
	expect(TG_LINK_BUSY, NULL, 0);
	expect(TG_LINK_BUSY, NULL, 0);
	zassert_equal(k_uptime_get(), started, "it waited");

	/* Zephyr's poll() could tell when more comes, but on a TLS socket it can go round and round: see tls_socket.h. */
	zassert_is_null(t->wait);
}

/* The server closing the connection mid-response. */
ZTEST(https, test_closed)
{
	put("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
	zsock_close(pair[1]);
	pair[1] = zsock_socket(TG_AF_INET, TG_SOCK_STREAM, TG_PROTO_TCP);
	expect(-TRACEGALE_ERR_SEND, NULL, -ECONNRESET);
}

ZTEST_SUITE(https, NULL, NULL, before, after, NULL);
