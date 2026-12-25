/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The HTTPS binding from docs/protocol/README.md. Nothing else in Tracegale depends on this file.
 *
 * A request is a POST of one message, and its reply the response's body. Requests may be pipelined: send() writes one, and
 * receive() reads the next response, which HTTP/1.1 returns in the order asked. A download keeps several in flight this way
 * (CONFIG_TRACEGALE_OTA_WINDOW), so it isn't held to one round trip per piece. Zephyr's HTTP client sends and then waits, so
 * this has its own small writer and reader. Neither waits: a call takes what has come, and the next goes on from there. What it
 * reads past one response stays in the buffer for the next.
 */

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "connect.h"
#include "store.h"
#include "tls_socket.h"
#include "transport.h"

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

#define CONTENT_TYPE "application/vnd.tracegale+cbor"

static int sock = -1;

/* What has been read and not used yet: the rest of a response's head, or the start of the next response. A line of the head
 * must fit, and nginx's are well under 100 bytes.
 */
static uint8_t in[512];
static size_t in_start;
static size_t in_end;

/* How much of the request under way has gone. */
static size_t sent;

/* What this call may still read: see TG_TLS_BESIDE_REPLY. */
static size_t budget;

/* Which part of the response comes next. */
enum part {
	PART_STATUS,
	PART_HEADER,
	PART_BODY,
	PART_CHUNK_SIZE,
	PART_CHUNK,
	PART_CHUNK_END,
	PART_TRAILER,
};

/* The response being read. */
static struct {
	uint8_t part;
	bool has_length;
	bool chunked;
	/* The body is larger than the reply's buffer, so it's read and thrown away. */
	bool overflow;
	int status;
	/* What's left of the body, or of the chunk. */
	size_t left;
	/* How much of the body is in the reply's buffer. */
	size_t len;
} response;

static void forget_input(void)
{
	in_start = 0;
	in_end = 0;
	sent = 0;
	memset(&response, 0, sizeof(response));
}

static ssize_t take(uint8_t *data, size_t cap)
{
	ssize_t got = budget > 0 ? tg_tls_receive(sock, data, MIN(cap, budget)) : -EAGAIN;

	budget -= MAX(got, 0);
	return got;
}

/*
 * The next line of a response's head, without its CRLF, as a string in the buffer, valid until the next read.
 *
 * @return its length, or a negative errno: -EAGAIN if all of it hasn't come yet, -E2BIG for a line too long for the buffer.
 */
static int read_line(char **line)
{
	for (;;) {
		for (size_t i = in_start; i + 1 < in_end; i++) {
			if (in[i] == '\r' && in[i + 1] == '\n') {
				int len = (int)(i - in_start);

				in[i] = '\0';
				*line = (char *)&in[in_start];
				in_start = i + 2;
				return len;
			}
		}
		if (in_start > 0) {
			memmove(in, &in[in_start], in_end - in_start);
			in_end -= in_start;
			in_start = 0;
		}
		if (in_end == sizeof(in)) {
			return -E2BIG;
		}
		ssize_t got = take(&in[in_end], sizeof(in) - in_end);

		if (got < 0) {
			return (int)got;
		}
		in_end += got;
	}
}

/* The body, or a chunk of it, of this many bytes comes next. */
static void expect_body(enum part part, size_t len, size_t rx_cap)
{
	response.part = part;
	response.left = len;
	response.overflow = response.overflow || len > rx_cap - response.len;
}

/* Reads what has come of the body: what's already in the buffer first, the rest straight into the reply.
 * @return 0 once all of it has, or a negative errno.
 */
static int read_body(uint8_t *rx)
{
	uint8_t sink[32];

	while (response.left > 0) {
		uint8_t *to = response.overflow ? sink : &rx[response.len];
		size_t want = response.overflow ? MIN(response.left, sizeof(sink)) : response.left;
		ssize_t got = MIN(want, in_end - in_start);

		if (got > 0) {
			memcpy(to, &in[in_start], got);
			in_start += got;
		} else {
			got = take(to, want);
			if (got < 0) {
				return (int)got;
			}
		}
		response.left -= got;
		response.len += response.overflow ? 0 : got;
	}
	return 0;
}

/* Whether a header line names this header, case ignored, and if so, its value. */
static const char *header_value(const char *line, const char *name)
{
	size_t i;

	for (i = 0; name[i] != '\0'; i++) {
		char c = line[i];

		if (c >= 'A' && c <= 'Z') {
			c += 'a' - 'A';
		}
		if (c != name[i]) {
			return NULL;
		}
	}
	if (line[i] != ':') {
		return NULL;
	}
	for (i++; line[i] == ' ' || line[i] == '\t'; i++) {
	}
	return &line[i];
}

/* A number in a header, decimal, or hexadecimal for a chunk's size. @return 0, or -EBADMSG. */
static int parse_size(const char *s, unsigned int base, size_t *out)
{
	size_t n = 0;
	int digits = 0;

	for (;; s++, digits++) {
		unsigned int d;

		if (*s >= '0' && *s <= '9') {
			d = *s - '0';
		} else if (base == 16 && ((*s | 0x20) >= 'a' && (*s | 0x20) <= 'f')) {
			d = (*s | 0x20) - 'a' + 10;
		} else {
			break;
		}
		if (n > (SIZE_MAX - d) / base) {
			return -EBADMSG;
		}
		n = n * base + d;
	}
	/* A chunk's size may be followed by extensions, after a semicolon. */
	if (digits == 0 || (*s != '\0' && *s != ';' && *s != ' ' && *s != '\t')) {
		return -EBADMSG;
	}
	*out = n;
	return 0;
}

/* "HTTP/1.1 200 OK" */
static bool read_status(const char *line, int len)
{
	if (len < 12 || strncmp(line, "HTTP/1.", 7) != 0 || line[8] != ' ' || line[9] < '1' || line[9] > '5' || line[10] < '0' ||
	    line[10] > '9' || line[11] < '0' || line[11] > '9') {
		return false;
	}
	response.status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
	return true;
}

static bool read_header(const char *line)
{
	const char *value = header_value(line, "content-length");

	if (value != NULL) {
		if (parse_size(value, 10, &response.left) != 0) {
			return false;
		}
		response.has_length = true;
	}
	value = header_value(line, "transfer-encoding");
	if (value != NULL && strstr(value, "chunked") != NULL) {
		response.chunked = true;
	}
	return true;
}

/* Takes the line that was just read, or the end of a body, and finds what comes next. @return 1 once the response is whole, 0 if
 * more of it follows, or -EBADMSG.
 */
static int read_part(const char *line, int len, size_t rx_cap)
{
	size_t size;

	switch (response.part) {
	case PART_STATUS:
		response.part = PART_HEADER;
		return read_status(line, len) ? 0 : -EBADMSG;
	case PART_HEADER:
		if (len > 0) {
			return read_header(line) ? 0 : -EBADMSG;
		}
		if (response.chunked) {
			response.part = PART_CHUNK_SIZE;
			return 0;
		}
		if (!response.has_length) {
			/* The body would end only with the connection, and the next response couldn't be read. */
			return -EBADMSG;
		}
		expect_body(PART_BODY, response.left, rx_cap);
		return 0;
	case PART_CHUNK_SIZE:
		if (parse_size(line, 16, &size) != 0) {
			return -EBADMSG;
		}
		if (size == 0) {
			/* Trailers, if any, then the empty line that ends the response. */
			response.part = PART_TRAILER;
		} else {
			expect_body(PART_CHUNK, size, rx_cap);
		}
		return 0;
	case PART_CHUNK:
		response.part = PART_CHUNK_END;
		return 0;
	case PART_CHUNK_END:
		response.part = PART_CHUNK_SIZE;
		return len == 0 ? 0 : -EBADMSG;
	case PART_TRAILER:
		return len == 0 ? 1 : 0;
	default:
		return 1;
	}
}

static int https_receive(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	char *line = NULL;
	int rc;

	budget = rx_cap + TG_TLS_BESIDE_REPLY;
	do {
		rc = response.part == PART_BODY || response.part == PART_CHUNK ? read_body(rx) : read_line(&line);
		if (rc == -EAGAIN) {
			return TG_LINK_BUSY;
		}
		if (rc < 0) {
			return rc == -E2BIG ? -TRACEGALE_ERR_BAD_REPLY : tg_tls_failed(rc, detail);
		}
		rc = read_part(line, rc, rx_cap);
	} while (rc == 0);
	if (rc < 0) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}

	int status = response.status;
	bool overflow = response.overflow;

	*rx_len = response.len;
	/* The next response starts from here. */
	memset(&response, 0, sizeof(response));
	if (status != 200) {
		*detail = status;
		return -TRACEGALE_ERR_HTTP_STATUS;
	}
	return overflow ? -TRACEGALE_ERR_TOO_LARGE : 0;
}

static int https_send(const uint8_t *tx, size_t tx_len, int *detail)
{
	/* Written again for each call while a message goes out in parts: it's the same each time. */
	char head[sizeof("POST /v1/m HTTP/1.1\r\nHost: \r\nContent-Type: " CONTENT_TYPE "\r\nContent-Length: 4294967295\r\n\r\n") +
		  CONFIG_TRACEGALE_HOST_MAX_LEN];
	int len = snprintk(head, sizeof(head), "POST /v1/m HTTP/1.1\r\nHost: %s\r\nContent-Type: " CONTENT_TYPE
			   "\r\nContent-Length: %u\r\n\r\n", tg_store_host(), (unsigned int)tx_len);
	int rc;

	if (len < 0 || len >= (int)sizeof(head)) {
		return -TRACEGALE_ERR_BAD_ARGUMENT;
	}
	rc = tg_tls_send(sock, head, len, tx, tx_len, &sent);
	if (rc == -EAGAIN) {
		return TG_LINK_BUSY;
	}
	return rc != 0 ? tg_tls_failed(rc, detail) : 0;
}

static int https_connect(int *detail)
{
	return tg_tls_open(&sock, detail);
}

static void https_disconnect(void)
{
	if (sock >= 0) {
		tg_tls_close(sock);
		sock = -1;
	}
}

static int https_open(int *detail)
{
	static const struct tg_connector connector = {.connect = https_connect, .disconnect = https_disconnect};

	forget_input();
	return tg_connect(&connector, detail);
}

static void https_close(void)
{
	if (!tg_connect_stop()) {
		https_disconnect();
	}
	forget_input();
}

#if defined(CONFIG_ZTEST)
/* For tests: read and write this socket, such as one end of a socket pair, instead of a TLS connection. */
void tg_https_use_socket(int fd)
{
	sock = fd;
	forget_input();
}
#endif

const struct tg_link *tg_link_get(void)
{
	static const struct tg_link https = {.open = https_open,
					     .send = https_send,
					     .receive = https_receive,
					     .close = https_close,
					     .pipeline = true};

	return &https;
}
