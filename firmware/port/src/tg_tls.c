/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * What the HTTPS and MQTT bindings need, src/tls_socket.h, on the port's TLS connection.
 */

#include <tg_names.h>
#include <tracegale/transport.h>

#include "../../src/connect.h"
#include "../../src/tls_socket.h"

#if defined(CONFIG_TRACEGALE_TRANSPORT_HTTPS) || defined(CONFIG_TRACEGALE_TRANSPORT_MQTT)

/* There's one connection, so the number says only that it's open. */
#define OPEN 0

static bool opening;

int tg_tls_open(int *out, int *detail)
{
	int rc = tg_port_tls_open(tg_store_host(), tg_store_port(), detail);

	*out = rc == 0 ? OPEN : -1;
	opening = rc == TG_LINK_BUSY;
	return rc;
}

int tg_tls_send(int sock, const void *head, size_t head_len, const void *body, size_t body_len, size_t *sent)
{
	ARG_UNUSED(sock);
	while (*sent < head_len + body_len) {
		bool in_head = *sent < head_len;
		const uint8_t *from = in_head ? (const uint8_t *)head + *sent : (const uint8_t *)body + (*sent - head_len);
		int n = tg_port_tls_send(from, in_head ? head_len - *sent : head_len + body_len - *sent);

		if (n < 0) {
			if (n != -EAGAIN) {
				*sent = 0;
			}
			return n;
		}
		*sent += (size_t)n;
	}
	*sent = 0;
	return 0;
}

ssize_t tg_tls_receive(int sock, uint8_t *data, size_t cap)
{
	ARG_UNUSED(sock);
	return tg_port_tls_receive(data, cap);
}

void tg_tls_close(int sock)
{
	ARG_UNUSED(sock);
	tg_port_tls_close();
}

int tg_tls_failed(int err, int *detail)
{
	*detail = err;
	return err == -ETIMEDOUT ? -TRACEGALE_ERR_TIMEOUT : -TRACEGALE_ERR_SEND;
}

/* The port's own connecting doesn't wait, so no thread is needed for it. */
int tg_connect(const struct tg_connector *connector, int *detail)
{
	return connector->connect(detail);
}

bool tg_connect_stop(void)
{
	bool was = opening;

	if (opening) {
		opening = false;
		tg_port_tls_close();
	}
	return was;
}

#endif
