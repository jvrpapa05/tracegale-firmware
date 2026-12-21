/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The test's stand-in for the modem library's AT header, declaring only what the backend calls.
 */

#ifndef TG_TEST_NRF_MODEM_AT_H_
#define TG_TEST_NRF_MODEM_AT_H_

#include <stddef.h>

int nrf_modem_at_printf(const char *fmt, ...);
int nrf_modem_at_scanf(const char *cmd, const char *fmt, ...);
int nrf_modem_at_cmd(void *buf, size_t len, const char *fmt, ...);

#endif /* TG_TEST_NRF_MODEM_AT_H_ */
