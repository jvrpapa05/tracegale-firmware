/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * For the harnesses here, which run the links on the build machine as a port does: firmware/port. Without a log, since every
 * bad input would write to it.
 */

#include "../../port/tracegale_config.example.h"

#undef CONFIG_TRACEGALE_LOG_LEVEL
#define CONFIG_TRACEGALE_LOG_LEVEL 0
