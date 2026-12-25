/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * For fuzzing a link: a connection whose other end is the fuzzer's input. Each input is read twice, once as if all of it were
 * there at once, and once in pieces of varying sizes, with calls in between that find nothing yet. A link may stop anywhere,
 * so both must give the same replies.
 */

#ifndef TG_FUZZ_STREAM_H_
#define TG_FUZZ_STREAM_H_

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <tg_names.h>

#include "connect.h"
#include "store.h"
#include "tls_socket.h"
#include "transport.h"

static const uint8_t *input;
static size_t input_left;
static bool in_pieces;
/* The last call found nothing, so this one does: the link always gets on. */
static bool found_nothing;

ssize_t tg_tls_receive(int sock, uint8_t *data, size_t cap)
{
	size_t n = MIN(cap, input_left);

	(void)sock;
	if (n == 0) {
		return -ECONNRESET;
	}
	if (in_pieces) {
		/* Steered by the input itself. */
		found_nothing = !found_nothing && (input[0] + input_left) % 3 == 0;
		if (found_nothing) {
			return -EAGAIN;
		}
		n = MIN(n, (size_t)(1 + input[0] % 64));
	}
	memcpy(data, input, n);
	input += n;
	input_left -= n;
	return (ssize_t)n;
}

int tg_tls_send(int sock, const void *head, size_t head_len, const void *body, size_t body_len, size_t *sent)
{
	static unsigned int calls;

	(void)sock;
	(void)head;
	(void)body;
	if (in_pieces && *sent < head_len + body_len && ++calls % 4 == 0) {
		*sent += 1;
		return -EAGAIN;
	}
	*sent = 0;
	return 0;
}

int tg_tls_failed(int err, int *detail)
{
	*detail = err;
	return -TRACEGALE_ERR_SEND;
}

int tg_tls_open(int *out, int *detail)
{
	(void)detail;
	*out = 3;
	return 0;
}

int tg_connect(const struct tg_connector *connector, int *detail)
{
	return connector->connect(detail);
}

void tg_tls_close(int sock)
{
	(void)sock;
}

/* No time passes: a link gives up only when there's nothing more to read. */
int64_t tg_port_uptime_ms(void)
{
	return 0;
}

void tg_port_sleep_ms(uint32_t ms)
{
	(void)ms;
}

void tg_port_log(int level, const char *format, ...)
{
	(void)level;
	(void)format;
}

bool tg_connect_stop(void)
{
	return false;
}

/* One session: three messages, and what came of each. */
#define EXCHANGES 3

struct outcome {
	int opened;
	int rc[EXCHANGES];
	size_t len[EXCHANGES];
	uint8_t rx[EXCHANGES][256];
};

/* One call of receive(), which must give the turn back once it has read what a reply takes, however much more there is. */
static int receive(const struct tg_link *link, uint8_t *rx, size_t cap, size_t *len, int *detail)
{
	size_t before = input_left;
	int rc = link->receive(rx, cap, len, detail);

	if (before - input_left > cap + TG_TLS_BESIDE_REPLY) {
		__builtin_trap();
	}
	return rc;
}

static void session(const uint8_t *data, size_t len, bool pieces, struct outcome *out)
{
	static const uint8_t hello[] = {0x84, 0x01, 0x01, 0x01, 0xa0};
	const struct tg_link *link = tg_link_get();
	int detail = 0;

	memset(out, 0, sizeof(*out));
	input = data;
	input_left = len;
	in_pieces = pieces;
	found_nothing = false;
	out->opened = link->open(&detail);
	if (out->opened != 0) {
		return;
	}
	for (int i = 0; i < EXCHANGES; i++) {
		size_t got = SIZE_MAX;
		int rc;

		while ((rc = link->send(hello, sizeof(hello), &detail)) == TG_LINK_BUSY) {
		}
		if (rc == 0) {
			while ((rc = receive(link, out->rx[i], sizeof(out->rx[i]), &got, &detail)) == TG_LINK_BUSY) {
			}
		}
		out->rc[i] = rc;
		if (rc == 0) {
			if (got > sizeof(out->rx[i])) {
				__builtin_trap();
			}
			out->len[i] = got;
			continue;
		}
		/* What's in the buffer after an error is nobody's business. */
		memset(out->rx[i], 0, sizeof(out->rx[i]));
		if (rc != -TRACEGALE_ERR_TOO_LARGE && rc != -TRACEGALE_ERR_HTTP_STATUS) {
			/* The connection is of no more use. */
			break;
		}
	}
	link->close();
}

static void both_ways(const uint8_t *data, size_t len)
{
	static struct outcome whole, pieces;

	session(data, len, false, &whole);
	session(data, len, true, &pieces);
	if (whole.opened != pieces.opened) {
		__builtin_trap();
	}
	for (int i = 0; i < EXCHANGES; i++) {
		if (whole.rc[i] != pieces.rc[i] || whole.len[i] != pieces.len[i] ||
		    memcmp(whole.rx[i], pieces.rx[i], whole.len[i]) != 0) {
			__builtin_trap();
		}
	}
}

#endif /* TG_FUZZ_STREAM_H_ */
