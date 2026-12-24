/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * For tests: runs one service by itself, on a transport that waits, as the core runs it in a check-in.
 */

#ifndef TG_TEST_RUN_SERVICE_H_
#define TG_TEST_RUN_SERVICE_H_

#include <string.h>
#include <zephyr/ztest.h>

#include "service.h"

static inline int run_service(const char *name, const struct tg_transport *transport, uint8_t *buf, size_t cap,
			      uint32_t (*new_id)(void), int *detail)
{
	struct tg_session session = {.buf = buf, .cap = cap, .new_id = new_id};
	const struct tg_service *service = NULL;
	int next;

	STRUCT_SECTION_FOREACH(tg_service, svc) {
		if (strcmp(svc->name, name) == 0) {
			service = svc;
		}
	}
	zassert_not_null(service, "no service %s", name);
	session.tx = buf;
	next = service->step(&session, TG_EVENT_START);
	while (next > 0) {
		if (next == TG_STEP_AGAIN) {
			next = service->step(&session, TG_EVENT_NEXT);
			continue;
		}
		zassert_equal(next, TG_STEP_SEND, "only one message at a time here");
		session.rc = transport->exchange(session.tx, session.len, buf, cap, &session.len, &session.detail);
		next = service->step(&session, session.rc == 0 ? TG_EVENT_REPLY : TG_EVENT_LOST);
	}
	*detail = session.detail;
	return next;
}

#endif /* TG_TEST_RUN_SERVICE_H_ */
