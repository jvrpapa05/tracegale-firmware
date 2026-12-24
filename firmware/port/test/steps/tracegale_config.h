/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * As tests/steps/prj.conf has it, on top of the example.
 */

#include "../../tracegale_config.example.h"

#define CONFIG_ZTEST 1
#undef CONFIG_TRACEGALE_TRANSPORT_HTTPS
#define CONFIG_TRACEGALE_TRANSPORT_CUSTOM 1
#undef CONFIG_TRACEGALE_CHECKIN_INTERVAL_S
#define CONFIG_TRACEGALE_CHECKIN_INTERVAL_S 10
#undef CONFIG_TRACEGALE_BACKOFF_MIN_S
#define CONFIG_TRACEGALE_BACKOFF_MIN_S 4
#undef CONFIG_TRACEGALE_BACKOFF_MAX_S
#define CONFIG_TRACEGALE_BACKOFF_MAX_S 16
#undef CONFIG_TRACEGALE_TIMEOUT_MS
#define CONFIG_TRACEGALE_TIMEOUT_MS 2000
#define CONFIG_ARCH_POSIX 1
