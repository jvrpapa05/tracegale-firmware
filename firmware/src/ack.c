/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#include <tracegale/tracegale.h>

#include "ack.h"

int tg_read_refusal(struct tg_session *session, const struct tg_message *reply)
{
	uint32_t code = 0;

	(void)tg_read_uint(reply, 0, &code);
	(void)tg_read_uint(reply, 1, &session->wait_s);
	session->detail = (int)code;
	return -TRACEGALE_ERR_SERVER;
}

int tg_read_ack(struct tg_session *session, uint32_t id)
{
	struct tg_message reply;

	session->detail = 0;
	if (tg_read_message(session->buf, session->len, &reply) != 0 || reply.id != id) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	if (reply.type == TG_ERROR) {
		return tg_read_refusal(session, &reply);
	}
	return reply.type == TG_ACK ? 0 : -TRACEGALE_ERR_BAD_REPLY;
}

bool tg_refusal_is_temporary(int detail)
{
	return detail == TG_WIRE_ERR_RATE_LIMITED || detail == TG_WIRE_ERR_SERVER_BUSY;
}
