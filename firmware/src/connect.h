/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TG_CONNECT_H_
#define TG_CONNECT_H_

#include <stdbool.h>

/* The connect thread is in the build: see CONFIG_TRACEGALE_CONNECT_BLOCKING. */
#if defined(CONFIG_TRACEGALE_CONNECT_STACK_SIZE)
#define TG_CONNECT_THREAD 1
#endif

/* How a binding opens and closes its connection. connect() waits as long as it takes, on whichever thread it's called. */
struct tg_connector {
	int (*connect)(int *detail);
	void (*disconnect)(void);
};

/** For a link's open(): connects here where waiting is fine, otherwise on a thread of its own. @return as tg_link's open(). */
int tg_connect(const struct tg_connector *connector, int *detail);

#if defined(TG_CONNECT_THREAD)
/** For a link's close(): the connection being opened isn't wanted any more. @return false if none was: it's open, or closed. */
bool tg_connect_stop(void);

/** Waits until nothing is connecting, after tg_connect_stop(): the credentials are then free to change. */
void tg_connect_settle(void);

/** Set by tracegale_run_engine(), to tg_connect_on_thread(), so that only an application which calls it has the thread. */
extern int (*tg_connect_elsewhere)(const struct tg_connector *connector, int *detail);
int tg_connect_on_thread(const struct tg_connector *connector, int *detail);
#else
static inline bool tg_connect_stop(void)
{
	return false;
}

static inline void tg_connect_settle(void)
{
}
#endif

#endif /* TG_CONNECT_H_ */
