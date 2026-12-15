/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/logging/log.h>

#include "quiet.h"

LOG_MODULE_REGISTER(quiet, LOG_LEVEL_INF);

void log_not_excluded(void)
{
	LOG_INF("For the server");
}
