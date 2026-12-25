/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TG_ACK_H_
#define TG_ACK_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "service.h"
#include "wire.h"

/**
 * Reads an ERROR reply. Its code goes to session->detail, and how long the server asks to wait before the next try, if it says, to
 * session->wait_s.
 *
 * @return -TRACEGALE_ERR_SERVER
 */
int tg_read_refusal(struct tg_session *session, const struct tg_message *reply);

/**
 * Reads the reply to a report, for a service's step with TG_EVENT_REPLY.
 *
 * @return 0 if the server acknowledged it, or a negative tracegale_error: with TRACEGALE_ERR_SERVER, session->detail is the
 *         server's error code.
 */
int tg_read_ack(struct tg_session *session, uint32_t id);

/** @return true if a refusal means "later", so what was sent is kept: rate_limited or server_busy. */
bool tg_refusal_is_temporary(int detail);

#endif /* TG_ACK_H_ */
