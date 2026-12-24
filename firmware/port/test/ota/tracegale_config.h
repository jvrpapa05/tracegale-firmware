/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * As tests/ota/prj.conf and its variant in steps have it, on top of the example.
 */

#include "../../tracegale_config.example.h"

#define CONFIG_ZTEST 1
#undef CONFIG_TRACEGALE_TRANSPORT_HTTPS
#define CONFIG_TRACEGALE_TRANSPORT_CUSTOM 1
#define CONFIG_TEST_IN_STEPS 1
#define CONFIG_TRACEGALE_OTA 1
#undef CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S
#define CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S 60
#undef CONFIG_TRACEGALE_OTA_HOLD_S
#define CONFIG_TRACEGALE_OTA_HOLD_S 100
#undef CONFIG_TRACEGALE_MAX_MESSAGE
#define CONFIG_TRACEGALE_MAX_MESSAGE 256
#undef CONFIG_TRACEGALE_METRICS
#undef CONFIG_TRACEGALE_LOGS
/* The simulated flash, in 4 KB pages: as large as the one on Zephyr's simulator, and as slow as a common chip's. */
#define TG_SIM_SLOT_PAGES 105
#define CONFIG_FLASH_SIMULATOR_MIN_ERASE_TIME_US 85000
#define CONFIG_FLASH_SIMULATOR_MIN_WRITE_TIME_US 82
