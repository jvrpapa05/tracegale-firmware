/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A tg_transport, whose calls wait, used as a tg_link. Each of its calls still takes as long as it takes, inside one call
 * here. An application that provides tg_link_get() replaces the one below, and the linker leaves this out.
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include <zephyr/toolchain.h>

#include <tracegale/tracegale.h>

#include "transport.h"

/* The message to send with exchange(), which sends and waits in one call, so it's made when the reply is asked for. */
static const uint8_t *message;
static size_t message_len;
/* A download keeps several messages on their way, with the transport's send() and receive(). */
static bool pipelined;

static int v1_open(int *detail)
{
	message = NULL;
	pipelined = false;
	return tg_transport_get()->open(detail);
}

static int v1_send(const uint8_t *tx, size_t tx_len, int *detail)
{
	if (pipelined) {
		return tg_transport_get()->send(tx, tx_len, detail);
	}
	message = tx;
	message_len = tx_len;
	return 0;
}

static int v1_receive(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	const uint8_t *tx = message;

	if (pipelined) {
		return tg_transport_get()->receive(rx, rx_cap, rx_len, detail);
	}
	message = NULL;
	return tg_transport_get()->exchange(tx, message_len, rx, rx_cap, rx_len, detail);
}

static void v1_close(void)
{
	tg_transport_get()->close();
}

static int v1_erase(void)
{
	const struct tg_transport *transport = tg_transport_get();

	return transport->erase != NULL ? transport->erase() : 0;
}

void tg_link_pipeline(bool on)
{
	pipelined = on;
}

/* Set by the function below, when it's the one in use. Comparing a link with this one would keep all of this file in a build that
 * doesn't need it, and that build may have no tg_transport_get().
 */
static bool in_use;

bool tg_link_waits(void)
{
	return in_use;
}

__weak const struct tg_link *tg_link_get(void)
{
	static struct tg_link link = {.open = v1_open, .send = v1_send, .receive = v1_receive, .close = v1_close, .erase = v1_erase};
	const struct tg_transport *transport = tg_transport_get();

	in_use = true;
	link.pipeline = transport->send != NULL && transport->receive != NULL;
	return &link;
}
