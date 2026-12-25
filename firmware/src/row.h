/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A row of crashes: runs that each ended in a crash, or by a watchdog, soon after their start.
 */

#ifndef TG_ROW_H_
#define TG_ROW_H_

#include <stdbool.h>
#include <stdint.h>

/* The device is in a row: the last run ended in a crash, and this one hasn't lasted ten minutes yet. It may be as short, so what matters
 * most comes first. @return the milliseconds until it has lasted, or 0 when the device isn't in a row.
 */
uint32_t tg_row_left_ms(void);

/* A crash report got through in this run, and whether one did in the last run. */
void tg_row_report_sent(void);
bool tg_row_reported(void);

#if defined(CONFIG_ZTEST)
/* Starts the next run: the RAM that a restart keeps is as the last run left it, or not, after a power cut. */
void tg_row_test_restart(bool power_cut);
/* The same, but the last run was another build's. */
void tg_row_test_other_build(void);
#endif

#endif /* TG_ROW_H_ */
