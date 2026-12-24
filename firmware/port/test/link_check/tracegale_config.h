/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * As tests/link_check has it on Zephyr, on top of the example.
 */

#include "../../tracegale_config.example.h"

#define CONFIG_ZTEST 1
#undef CONFIG_TRACEGALE_TRANSPORT_HTTPS
#define CONFIG_TRACEGALE_TRANSPORT_CUSTOM 1
#define CONFIG_TRACEGALE_LINK_CHECK 1
#undef CONFIG_TRACEGALE_TIMEOUT_MS
#define CONFIG_TRACEGALE_TIMEOUT_MS 2000
#undef CONFIG_TRACEGALE_METRICS
#undef CONFIG_TRACEGALE_LOGS
