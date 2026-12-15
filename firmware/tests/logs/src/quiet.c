/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Two modules for CONFIG_TRACEGALE_LOGS_EXCLUDE: prj.conf names "quiet_two", and "quiet", a part of that name, isn't left out.
 */

#include <zephyr/logging/log.h>

#include "quiet.h"

LOG_MODULE_REGISTER(quiet_two, LOG_LEVEL_INF);

void log_excluded(void)
{
	LOG_INF("Not for the server");
}
