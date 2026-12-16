/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TG_RESET_H_
#define TG_RESET_H_

#include <stdbool.h>
#include <stdint.h>

/** Maps Zephyr's reset cause bits to the values in docs/protocol/README.md. With shared_flag, the chip can't tell a CPU lockup
 * from a software reset, so both bits together mean a software reset.
 */
uint32_t tg_reset_reason_from_cause(uint32_t cause, bool shared_flag);

/** Returns why the device last reset, which is read once per boot. */
uint32_t tg_reset_reason(void);

#endif /* TG_RESET_H_ */
