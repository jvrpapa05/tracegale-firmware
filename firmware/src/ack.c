/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#include <tracegale/tracegale.h>

#include "ack.h"
#include "wire.h"

int tg_read_ack(struct tg_session *session, uint32_t id)
{
	struct tg_message reply;
	uint32_t code = 0;

	session->detail = 0;
	if (tg_read_message(session->buf, session->len, &reply) != 0 || reply.id != id) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	if (reply.type == TG_ERROR) {
		(void)tg_read_uint(&reply, 0, &code);
		session->detail = code;
		return -TRACEGALE_ERR_SERVER;
	}
	return reply.type == TG_ACK ? 0 : -TRACEGALE_ERR_BAD_REPLY;
}

bool tg_refusal_is_temporary(int detail)
{
	return detail == TG_WIRE_ERR_RATE_LIMITED || detail == TG_WIRE_ERR_SERVER_BUSY;
}
