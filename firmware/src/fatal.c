/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Restarts after a fatal error. Zephyr has already written the coredump by the time this runs, and a restart doesn't clear
 * Tracegale's RAM store, so the crash is sent once the device is back.
 */

#include <zephyr/devicetree.h>
#include <zephyr/fatal.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/sys/reboot.h>

#include <tracegale/tracegale.h>

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

/* Writing the log out now waits for the hardware. On a USB serial port that nobody has open, that wait may never end, and the
 * device would hang instead of restart. The crash report doesn't need the log.
 */
#if DT_HAS_CHOSEN(zephyr_console)
#define CONSOLE_IS_USB DT_NODE_HAS_COMPAT(DT_CHOSEN(zephyr_console), zephyr_cdc_acm_uart)
#else
#define CONSOLE_IS_USB 0
#endif

void k_sys_fatal_error_handler(unsigned int reason, const struct arch_esf *esf)
{
	ARG_UNUSED(esf);
	tracegale_crashed();
	if (!CONSOLE_IS_USB) {
		LOG_PANIC();
	}
	LOG_ERR("Fatal error %u: restarting, and the crash will be sent to the server", reason);
	sys_reboot(SYS_REBOOT_WARM);
	CODE_UNREACHABLE;
}
