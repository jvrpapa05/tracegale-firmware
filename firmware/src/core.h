/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TG_CORE_H_
#define TG_CORE_H_

#include <stdbool.h>
#include <stdint.h>

/** Makes one check-in, whether it's due or not, and waits for it: for tests. @return 0, or a negative tracegale_error. */
int tg_core_attempt(void);

/** The same, one step at a time as tracegale_run_engine() takes them, for tests: gives how long the longest step took, and calls
 *  between(), if there's one, after each. If that returns false, the attempt stops there as if the power was cut. */
int tg_core_attempt_in_steps(uint32_t *longest_us, bool (*between)(void));

/** Whether anything runs the engine, so that a check-in asked for is made: Tracegale's thread, or an application that has called
 *  tracegale_run_engine(). */
bool tg_core_engine_runs(void);

/** Whether the context that runs the engine now may wait for the network inside a link's call: Tracegale's own thread and
 *  tracegale_check_in(), but not tracegale_run_engine(). */
bool tg_core_may_wait(void);

/** Bracket a change to what a connection uses: the credentials or the server. An attempt under way ends first, and none starts
 *  before the end. */
void tg_core_exclusive_begin(void);
void tg_core_exclusive_end(void);

/** What tracegale_check_link() does, on a thread that has the stack for a connection: link_check.c. Each finding goes to say(). */
int tg_link_check(void (*say)(bool wrong, const char *text));
/** The same, on whichever thread has that stack. */
int tg_core_check_link(void (*say)(bool wrong, const char *text));
/** For link_check.c, between tg_core_exclusive_begin() and _end(): the message buffer, and a HELLO written there. @return its length. */
uint8_t *tg_core_buffer(size_t *size);
size_t tg_core_write_hello(uint32_t id);

/** Keeps several messages on their way at once, or one again: only a tg_transport used as a link needs to be told. And whether the link that
 *  tg_link_get() gave is one, so that its calls wait. */
#if defined(TG_LINK_V1)
void tg_link_pipeline(bool on);
bool tg_link_waits(void);
#else
static inline void tg_link_pipeline(bool on)
{
	(void)on;
}

static inline bool tg_link_waits(void)
{
	return false;
}
#endif

/** Wakes Tracegale's thread after provisioning: it attempts at once if the link is up. Unlike tracegale_connect_now(), it
 *  never attempts while the application says the link is down. */
void tg_core_wake(void);

/** Asks whoever runs the engine to run it now: Tracegale's thread, and the application's wake handler. From any context. */
void tg_core_notify(void);

/** Calls only the application's wake handler, if it has set one. From any context. */
void tg_core_tell(void);

/** tracegale_error's name, as docs/firmware/errors.md lists them, for a positive or negative code. */
const char *tg_error_name(int error);

/** Whether the application says its link is up, from tracegale_link_set(). */
bool tg_core_link_up(void);

/** The application's firmware version, from its VERSION file, as sent to the server, or "unknown". */
const char *tg_core_fw_version(void);

/** Seconds to wait after a number of failures in a row, with jitter between 75% and 125%. */
uint32_t tg_core_backoff_s(uint32_t failures, uint32_t random);

/** A wait of 75% to 125% of this many seconds, and at least one, so that a fleet doesn't come back in step after an outage (threat T11). */
uint32_t tg_core_jitter_s(uint32_t wait, uint32_t random);

#endif /* TG_CORE_H_ */
