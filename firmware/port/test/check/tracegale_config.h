/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The example, with everything that has a function of the port.
 */

#include "../../tracegale_config.example.h"

#define CONFIG_ZTEST 1
#undef CONFIG_TRACEGALE_TRANSPORT_HTTPS
#define CONFIG_TRACEGALE_TRANSPORT_CUSTOM 1
#define CONFIG_TRACEGALE_OTA 1
#define TG_SIM_SLOT_PAGES 105
#define CONFIG_FLASH_SIMULATOR_MIN_ERASE_TIME_US 85000
#define CONFIG_FLASH_SIMULATOR_MIN_WRITE_TIME_US 82
