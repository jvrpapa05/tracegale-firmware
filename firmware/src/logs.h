/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Logs: a Zephyr log backend that keeps records in RAM until a check-in sends them with LOGS.
 */

#ifndef TG_LOGS_H_
#define TG_LOGS_H_

#include <stddef.h>
#include <stdint.h>

/** What the buffer holds. */
struct tg_logs_state {
	uint32_t waiting;
	uint32_t dropped;
	uint32_t sent;
	uint32_t next_seq;
	size_t used;
};

void tg_logs_state_get(struct tg_logs_state *out);

/** One waiting record, for the shell. */
struct tg_logs_record {
	uint32_t seq;
	uint64_t uptime_ms;
	uint8_t level;
	char module[33];
	char text[CONFIG_TRACEGALE_LOGS_LINE_MAX + 1];
};

/** Reads the waiting record at a position from the oldest. @return false past the newest. */
bool tg_logs_peek(uint32_t index, struct tg_logs_record *out);

/** Counts records that were lost before they got here. */
void tg_logs_dropped(uint32_t count);

/** Adds a record, as the backend does. */
void tg_logs_add(uint8_t level, const char *module, const char *text, size_t len);

/** Forgets every waiting record and starts again, for tests. */
void tg_logs_reset(void);

/** Does what start-up does with records a reset left, for tests. */
void tg_logs_restart(void);

/** Spoils the kept buffer's seal, as a reset that cleared RAM would, for tests. */
void tg_logs_corrupt(void);

#endif /* TG_LOGS_H_ */
