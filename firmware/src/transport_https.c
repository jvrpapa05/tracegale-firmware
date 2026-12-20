/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The HTTPS binding from docs/protocol/README.md. Nothing else in Tracegale depends on this file.
 *
 * A request is a POST of one message, and its reply the response's body. Requests may be pipelined: send() writes one, and
 * receive() reads the next response, which HTTP/1.1 returns in the order asked. A download keeps several in flight this way
 * (CONFIG_TRACEGALE_OTA_WINDOW), so it isn't held to one round trip per piece. Zephyr's HTTP client sends and then waits, so
 * this has its own small writer and reader: what it reads past one response stays in the buffer for the next.
 */

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "compat.h"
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

/* A failure, as a negative tracegale_error, with the socket error or HTTP status in *detail. */
static int failed(int err, int *detail)
{
	*detail = err;
	return err == -ETIMEDOUT || err == -EAGAIN ? -TRACEGALE_ERR_TIMEOUT : -TRACEGALE_ERR_SEND;
}

static int send_all(const void *data, size_t len)
{
	const uint8_t *p = data;

	while (len > 0) {
		ssize_t sent = zsock_send(sock, p, len, 0);

		if (sent < 0) {
			return -errno;
		}
		p += sent;
		len -= sent;
	}
	return 0;
}

/* Waits for data until the deadline, and reads what there is, up to cap bytes. */
static ssize_t recv_some(uint8_t *data, size_t cap, k_timepoint_t deadline)
{
	struct zsock_pollfd fd = {.fd = sock, .events = ZSOCK_POLLIN};
	int64_t left = k_ticks_to_ms_ceil64(sys_timepoint_timeout(deadline).ticks);
	ssize_t got;

	if (sys_timepoint_expired(deadline) || zsock_poll(&fd, 1, (int)MIN(left, INT32_MAX)) <= 0) {
		return -ETIMEDOUT;
	}
	got = zsock_recv(sock, data, cap, 0);
	if (got <= 0) {
		return got == 0 ? -ECONNRESET : -errno;
	}
	return got;
}

/*
 * The next line of a response's head, without its CRLF, as a string in the buffer, valid until the next read.
 *
 * @return its length, or a negative errno: -E2BIG for a line too long for the buffer.
 */
static int read_line(char **line, k_timepoint_t deadline)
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
		ssize_t got = recv_some(&in[in_end], sizeof(in) - in_end, deadline);

		if (got < 0) {
			return (int)got;
		}
		in_end += got;
	}
}

/* Reads len bytes of a body: those already in the buffer first, the rest straight into data. NULL throws them away. */
static int read_body(uint8_t *data, size_t len, k_timepoint_t deadline)
{
	size_t have = MIN(len, in_end - in_start);
	uint8_t sink[32];

	if (data != NULL) {
		memcpy(data, &in[in_start], have);
		data += have;
	}
	in_start += have;
	len -= have;
	while (len > 0) {
		ssize_t got = data != NULL ? recv_some(data, len, deadline) : recv_some(sink, MIN(len, sizeof(sink)), deadline);

		if (got < 0) {
			return (int)got;
		}
		if (data != NULL) {
			data += got;
		}
		len -= got;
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

/* Reads a body of len bytes into the reply, or throws away what doesn't fit, which *overflow then says. */
static int take(uint8_t *rx, size_t rx_cap, size_t *rx_len, size_t len, bool *overflow, k_timepoint_t deadline)
{
	if (*overflow || len > rx_cap - *rx_len) {
		*overflow = true;
		return read_body(NULL, len, deadline);
	}
	int rc = read_body(&rx[*rx_len], len, deadline);

	if (rc == 0) {
		*rx_len += len;
	}
	return rc;
}

static int https_receive(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	k_timepoint_t deadline = sys_timepoint_calc(K_MSEC(CONFIG_TRACEGALE_TIMEOUT_MS));
	size_t length = 0;
	bool has_length = false;
	bool chunked = false;
	bool overflow = false;
	int status;
	char *line;
	int rc;

	*rx_len = 0;
	rc = read_line(&line, deadline);
	if (rc < 0) {
		return rc == -E2BIG ? -TRACEGALE_ERR_BAD_REPLY : failed(rc, detail);
	}
	/* "HTTP/1.1 200 OK" */
	if (rc < 12 || strncmp(line, "HTTP/1.", 7) != 0 || line[8] != ' ' || line[9] < '1' || line[9] > '5' ||
	    line[10] < '0' || line[10] > '9' || line[11] < '0' || line[11] > '9') {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
	for (;;) {
		const char *value;

		rc = read_line(&line, deadline);
		if (rc < 0) {
			return rc == -E2BIG ? -TRACEGALE_ERR_BAD_REPLY : failed(rc, detail);
		}
		if (rc == 0) {
			break;
		}
		value = header_value(line, "content-length");
		if (value != NULL) {
			if (parse_size(value, 10, &length) != 0) {
				return -TRACEGALE_ERR_BAD_REPLY;
			}
			has_length = true;
		}
		value = header_value(line, "transfer-encoding");
		if (value != NULL && strstr(value, "chunked") != NULL) {
			chunked = true;
		}
	}
	if (chunked) {
		for (;;) {
			size_t size;

			rc = read_line(&line, deadline);
			if (rc < 0) {
				return rc == -E2BIG ? -TRACEGALE_ERR_BAD_REPLY : failed(rc, detail);
			}
			if (parse_size(line, 16, &size) != 0) {
				return -TRACEGALE_ERR_BAD_REPLY;
			}
			if (size == 0) {
				break;
			}
			rc = take(rx, rx_cap, rx_len, size, &overflow, deadline);
			if (rc == 0) {
				rc = read_line(&line, deadline);
			}
			if (rc != 0) {
				return rc > 0 ? -TRACEGALE_ERR_BAD_REPLY : failed(rc, detail);
			}
		}
		/* Trailers, if any, then the empty line that ends the response. */
		do {
			rc = read_line(&line, deadline);
			if (rc < 0) {
				return rc == -E2BIG ? -TRACEGALE_ERR_BAD_REPLY : failed(rc, detail);
			}
		} while (rc > 0);
	} else if (has_length) {
		rc = take(rx, rx_cap, rx_len, length, &overflow, deadline);
		if (rc != 0) {
			return failed(rc, detail);
		}
	} else {
		/* Without either, the body would end only with the connection, and the next response couldn't be read. */
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	if (status != 200) {
		*detail = status;
		return -TRACEGALE_ERR_HTTP_STATUS;
	}
	if (overflow) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	return 0;
}

static int https_send(const uint8_t *tx, size_t tx_len, int *detail)
{
	char head[sizeof("POST /v1/m HTTP/1.1\r\nHost: \r\nContent-Type: " CONTENT_TYPE "\r\nContent-Length: 4294967295\r\n\r\n") +
		  CONFIG_TRACEGALE_HOST_MAX_LEN];
	int len = snprintk(head, sizeof(head), "POST /v1/m HTTP/1.1\r\nHost: %s\r\nContent-Type: " CONTENT_TYPE
			   "\r\nContent-Length: %u\r\n\r\n", tg_store_host(), (unsigned int)tx_len);
	int rc;

	if (len < 0 || len >= (int)sizeof(head)) {
		return -TRACEGALE_ERR_BAD_ARGUMENT;
	}
	rc = send_all(head, len);
	if (rc == 0) {
		rc = send_all(tx, tx_len);
	}
	return rc != 0 ? failed(rc, detail) : 0;
}

static int https_exchange(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	int rc = https_send(tx, tx_len, detail);

	return rc != 0 ? rc : https_receive(rx, rx_cap, rx_len, detail);
}

static int https_open(int *detail)
{
	in_start = 0;
	in_end = 0;
	return tg_tls_open(&sock, detail);
}

static void https_close(void)
{
	if (sock >= 0) {
		zsock_close(sock);
		sock = -1;
	}
	in_start = 0;
	in_end = 0;
}

#if defined(CONFIG_ZTEST)
/* For tests: read and write this socket, such as one end of a socket pair, instead of a TLS connection. */
void tg_https_use_socket(int fd)
{
	sock = fd;
	in_start = 0;
	in_end = 0;
}
#endif

const struct tg_transport *tg_transport_get(void)
{
	static const struct tg_transport https = {.open = https_open,
						  .exchange = https_exchange,
						  .close = https_close,
						  .send = https_send,
						  .receive = https_receive};

	return &https;
}
