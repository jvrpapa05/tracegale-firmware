/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Services: each feature that talks to the server on the check-in's connection (crashes, metrics, logs, updates) is one
 * tg_service, defined in its own file with TG_SERVICE_DEFINE(). The core sends HELLO, then runs the services in order, so a
 * new feature needs no change to the core.
 */

#ifndef TG_SERVICE_H_
#define TG_SERVICE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/sys/iterable_sections.h>
#include <zephyr/sys/util.h>

#include "transport.h"

/* The check-in's connection, lent to each service in turn. */
struct tg_session {
	const struct tg_transport *transport;
	uint8_t *buf;
	size_t cap;
	/* Gives the next message ID. */
	uint32_t (*new_id)(void);
	/* What the server has waiting, from the check-in's ACK. */
	uint32_t pending;
	/* Cleared by a service that tried to reopen the connection and failed: nothing more is sent, and close() isn't called. */
	bool open;
};

enum tg_service_flag {
	/* A refusal by the server, an ERROR reply, doesn't fail the check-in. Metrics and logs: a report the server refuses must
	 * never hold back an update, which may be what repairs the device.
	 */
	TG_SERVICE_REFUSAL_OK = BIT(0),
	/* A report: when its connection is lost, the check-in fails, later services are skipped, but those with
	 * TG_SERVICE_AFTER_LOST_REPORT still run. On a link that connects for each message, the next one may get through.
	 */
	TG_SERVICE_REPORT = BIT(1),
	TG_SERVICE_AFTER_LOST_REPORT = BIT(2),
	/* The status shows this service's last message ID, when it sent one. */
	TG_SERVICE_SHOWS_ID = BIT(3),
};

struct tg_service {
	/* For the log, as in "crash not sent: error 6". */
	const char *name;
	/* Its tracegale_priority: tracegale_mute() holds back services below a level. */
	uint8_t priority;
	/* tg_service_flag bits. */
	uint8_t flags;
	/* Runs its messages on the open connection. Returns 0 or a negative tracegale_error, with the transport's or server's
	 * code in *detail; the core records and logs a failure. Optional: NULL for a service with hooks only.
	 */
	int (*run)(struct tg_session *session, int *detail);
	/* Optional. Called when the server has answered the check-in, ms after the attempt started, even while muted. */
	void (*checked_in)(uint32_t ms);
	/* Optional. Called after every attempt that connected, once the connection is closed, even while muted. */
	void (*closed)(void);
};

/*
 * Defines a service. Services run in the order of `order`, a two-digit number, which is the order of their messages on the
 * wire, documented in docs/protocol/README.md: crashes 10, metrics 20, logs 30, updates 90.
 */
#define TG_SERVICE_DEFINE(order, id, ...)                                                                                     \
	BUILD_ASSERT((order) >= 10 && (order) <= 99, "a service's order has two digits");                                       \
	const STRUCT_SECTION_ITERABLE(tg_service, _CONCAT(_CONCAT(tg_service_, order), _CONCAT(_, id))) = {__VA_ARGS__}

/* For services: records a failure in the status, as the core does. */
void tg_core_note_error(int error, int detail);

/* For services: records the code of the server's ERROR reply. */
void tg_core_server_error(uint32_t code);

/* For services: logs a failure to open the connection, with hints. */
void tg_core_log_open_failure(int rc, int detail);

#endif /* TG_SERVICE_H_ */
