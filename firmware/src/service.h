/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Services: each feature that talks to the server on the check-in's connection (crashes, metrics, logs, updates) is one
 * tg_service, defined in its own file with TG_SERVICE_DEFINE(). The core sends HELLO, then runs the services in order, so a
 * new feature needs no change to the core.
 *
 * A service runs in steps, so that tracegale_run_engine() can give the application its turn between them. A step never waits: it
 * writes a message and has the core send it, and is called again with the reply. What a service must remember between its
 * steps, it keeps in variables of its own.
 */

#ifndef TG_SERVICE_H_
#define TG_SERVICE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/sys/iterable_sections.h>
#include <zephyr/sys/util.h>

#include "sha256.h"
#include "transport.h"

/* Why a service's step() is called. */
enum tg_event {
	/* Its turn begins, on an open connection. */
	TG_EVENT_START,
	/* It returned TG_STEP_AGAIN, or TG_STEP_PUSH and the message has gone, or TG_STEP_REOPEN and the connection is open. */
	TG_EVENT_NEXT,
	/* The reply is in session->buf, session->len bytes of it. */
	TG_EVENT_REPLY,
	/* There won't be one: session->rc and session->detail say why. Or the attempt ends early, which can happen in the middle of
	 * a service's own work too, with -ECANCELED in detail. The connection is of no more use, except to a service that returns
	 * TG_STEP_REOPEN. The step puts the service's own state in order, and returns the error.
	 */
	TG_EVENT_LOST,
};

/* What a step returns: one of these, or a negative tracegale_error, which ends the service, with the server's or link's code in
 * session->detail. The core records and logs it.
 */
enum tg_step {
	/* The service has nothing more to do. */
	TG_STEP_DONE = 0,
	/* Send the message, session->len bytes at session->tx, and call step() with its reply. */
	TG_STEP_SEND,
	/* Send the message, and call step() again without waiting for the reply. Only where session->pipeline is true. */
	TG_STEP_PUSH,
	/* Call step() with the next reply to anything sent with TG_STEP_PUSH. */
	TG_STEP_RECEIVE,
	/* More to do that needs no message, such as hashing: call step() again, after the application's turn. */
	TG_STEP_AGAIN,
	/* Connect again, and then call step(). */
	TG_STEP_REOPEN,
};

/* The check-in's connection, lent to each service in turn. */
struct tg_session {
	/* For the message and its reply, which replaces it. */
	uint8_t *buf;
	size_t cap;
	/* The message to send, in buf unless a step says otherwise, and its length. After a reply, len is the reply's. */
	const uint8_t *tx;
	size_t len;
	/* How a message ended, for TG_EVENT_LOST, and the code that goes with an error a step returns. */
	int rc;
	int detail;
	/* Gives the next message ID. */
	uint32_t (*new_id)(void);
	/* What the server has waiting, from the check-in's ACK. */
	uint32_t pending;
	/* How long the server asked this device to wait before it tries again, in seconds, or 0. */
	uint32_t wait_s;
	/* Whether several messages can be on their way at once: TG_STEP_PUSH. */
	bool pipeline;
};

/*
 * A hash of more than one step can take has its state at the end of the message buffer, which nobody else uses while the
 * service returns TG_STEP_AGAIN. The rest of the buffer is scratch space, *scratch bytes of it, for what's being hashed.
 */
static inline struct tg_sha256 *tg_session_hash(struct tg_session *session, size_t *scratch)
{
	uintptr_t at = (uintptr_t)session->buf + session->cap - sizeof(struct tg_sha256);

	at = ROUND_DOWN(at, __alignof__(struct tg_sha256));
	*scratch = at - (uintptr_t)session->buf;
	return (struct tg_sha256 *)at;
}

enum tg_service_flag {
	/* A report that the server refuses, with an ERROR reply, doesn't fail the check-in: it won't be sent again. */
	TG_SERVICE_REFUSAL_OK = BIT(0),
	/* A report. Nothing that a device has to report may keep an update from it: the update may be what repairs the reason.
	 * After a refusal, all others go on. When the connection is lost, the later services are skipped, but those with
	 * TG_SERVICE_AFTER_LOST_REPORT run on a new connection, if they have something to say. Either way the check-in fails at its
	 * end, so that the report is sent again soon. If it was lost, it then goes after the others, at TG_SERVICE_LATE, so it
	 * can't keep them from the server either.
	 */
	TG_SERVICE_REPORT = BIT(1),
	TG_SERVICE_AFTER_LOST_REPORT = BIT(2),
	/* The status shows this service's last message ID, when it sent one. */
	TG_SERVICE_SHOWS_ID = BIT(3),
	/* Updates: what this brings can be what mends a device that keeps crashing. In a row of crashes (row.h), when the server has an
	 * update waiting, it comes before the reports, since such a device may not live long enough for both. Only a crash report, which is
	 * short, goes before it, and not in two runs after each other: if the update itself is what crashes, the server still hears of it.
	 */
	TG_SERVICE_MENDS = BIT(4),
};

struct tg_service {
	/* For the log, as in "crash not sent: error 6". */
	const char *name;
	/* Its place among the others: see TG_SERVICE_DEFINE(). */
	uint8_t order;
	/* Its tracegale_priority: tracegale_mute() holds back services below a level. */
	uint8_t priority;
	/* tg_service_flag bits. */
	uint8_t flags;
	/* Does the next part of the service's work, without waiting for anything. Returns a tg_step or a negative
	 * tracegale_error. Optional: NULL for a service with hooks only.
	 */
	int (*step)(struct tg_session *session, enum tg_event event);
	/* Optional. Called when the server has answered the check-in, ms after the attempt started, even while muted. */
	void (*checked_in)(uint32_t ms);
	/* Optional. Called after every attempt that connected, once the connection is closed, even while muted. Not after one that
	 * was ended early, because the device was erased or provisioned again.
	 */
	void (*closed)(void);
};

/* The place of a report that was lost the last time: after the others, and before updates. */
#define TG_SERVICE_LATE 89
/* Those of an update in a row of crashes: before all others, or after the crash report. */
#define TG_SERVICE_FIRST 1
#define TG_SERVICE_AFTER_CRASH 11

/*
 * Defines a service. Services run in the order of `number`, which each has for itself: crashes 10, metrics 20, logs 30, updates 90.
 */
#define TG_SERVICE_DEFINE(number, id, ...)                                                                                    \
	BUILD_ASSERT((number) > TG_SERVICE_FIRST && (number) <= 99 && (number) != TG_SERVICE_AFTER_CRASH && (number) != TG_SERVICE_LATE, \
		     "from 2 to 99, but not 11 or 89");                                                                       \
	const STRUCT_SECTION_ITERABLE(tg_service, _CONCAT(tg_service_, id)) = {.order = (number), __VA_ARGS__}

/* For services: records a failure in the status, as the core does. */
void tg_core_note_error(int error, int detail);

/* For services: records the code of the server's ERROR reply. */
void tg_core_server_error(uint32_t code);

#endif /* TG_SERVICE_H_ */
