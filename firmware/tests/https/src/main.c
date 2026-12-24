/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The HTTPS binding reads responses itself, so that requests can be pipelined: these feed it responses as a server, or
 * nginx in front of one, may send them, several at once, and check that each comes out whole and the next still lines up.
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

void tg_https_use_socket(int fd);

static int pair[2];
static const struct tg_transport *t;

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
	t = tg_transport_get();
	tg_https_use_socket(pair[0]);
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);
	t->close();
	zsock_close(pair[1]);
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

/* A response that arrives a byte at a time is the same response. */
ZTEST(https, test_slow_arrival)
{
	static const char response[] = "HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabc";

	for (size_t i = 0; i < sizeof(response) - 1; i++) {
		zassert_equal(zsock_send(pair[1], &response[i], 1, 0), 1);
	}
	expect(0, "abc", 0);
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

/* Nothing, or half a response, before the time is up. */
ZTEST(https, test_timeout)
{
	expect(-TRACEGALE_ERR_TIMEOUT, NULL, -ETIMEDOUT);
	put("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
	expect(-TRACEGALE_ERR_TIMEOUT, NULL, -ETIMEDOUT);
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
