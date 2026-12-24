/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Connecting waits: for a name to be looked up, for TCP, and for the TLS handshake, which on a small chip is also seconds of
 * arithmetic. Tracegale's own thread and tracegale_check_in() may wait, and connect by themselves. tracegale_run_engine() may
 * not, so there a small thread connects, and the engine looks now and then whether it's done. The thread touches nothing but
 * its connection, and once that's open, only the engine does.
 *
 * Only tracegale_run_engine() refers to the thread, so the linker leaves it and its stack out of an application that never calls
 * it.
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <tracegale/tracegale.h>

#include "connect.h"
#include "core.h"
#include "transport.h"

#if defined(TG_CONNECT_THREAD)
int (*tg_connect_elsewhere)(const struct tg_connector *connector, int *detail);

enum {
	IDLE,
	CONNECTING,
	/* It has a result that nobody has asked for yet. */
	CONNECTED,
};

static K_MUTEX_DEFINE(lock);
static uint8_t state;
/* The engine gave up on the connection under way, so it's closed as soon as it opens. */
static bool unwanted;
static const struct tg_connector *work;
static int result;
static int result_detail;

static K_SEM_DEFINE(wanted, 0, 1);
static K_THREAD_STACK_DEFINE(stack, CONFIG_TRACEGALE_CONNECT_STACK_SIZE);
static struct k_thread thread;
static bool running;

static void run(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		int detail = 0;

		(void)k_sem_take(&wanted, K_FOREVER);

		int rc = work->connect(&detail);

		k_mutex_lock(&lock, K_FOREVER);
		if (unwanted) {
			if (rc == 0) {
				work->disconnect();
			}
			state = IDLE;
		} else {
			result = rc;
			result_detail = detail;
			state = CONNECTED;
		}
		k_mutex_unlock(&lock);
		tg_core_notify();
	}
}

int tg_connect_on_thread(const struct tg_connector *connector, int *detail)
{
	int rc = TG_LINK_BUSY;

	k_mutex_lock(&lock, K_FOREVER);
	if (state == CONNECTED) {
		state = IDLE;
		*detail = result_detail;
		rc = result;
	} else if (state == IDLE) {
		state = CONNECTING;
		unwanted = false;
		work = connector;
		if (!running) {
			running = true;
			/* The lowest priority: its arithmetic takes only time that nothing else wants. */
			k_thread_create(&thread, stack, K_THREAD_STACK_SIZEOF(stack), run, NULL, NULL, NULL,
					K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
			(void)k_thread_name_set(&thread, "tracegale_connect");
		}
		k_sem_give(&wanted);
	}
	/* Otherwise it's still connecting, or closing one that isn't wanted any more. */
	k_mutex_unlock(&lock);
	return rc;
}

bool tg_connect_stop(void)
{
	bool was = true;

	k_mutex_lock(&lock, K_FOREVER);
	if (state == CONNECTING) {
		unwanted = true;
	} else if (state == CONNECTED) {
		if (result == 0) {
			work->disconnect();
		}
		state = IDLE;
	} else {
		was = false;
	}
	k_mutex_unlock(&lock);
	return was;
}

void tg_connect_settle(void)
{
	/* A connection can't be broken off while Zephyr's sockets are opening it, only waited for: their own timeouts bound it. */
	while (state == CONNECTING) {
		k_msleep(10);
	}
}

int tg_connect(const struct tg_connector *connector, int *detail)
{
	/* What the thread has begun, it finishes, whoever asks. */
	if (state != IDLE || (tg_connect_elsewhere != NULL && !tg_core_may_wait())) {
		return tg_connect_elsewhere(connector, detail);
	}
	return connector->connect(detail);
}
#else
int tg_connect(const struct tg_connector *connector, int *detail)
{
	return connector->connect(detail);
}
#endif
