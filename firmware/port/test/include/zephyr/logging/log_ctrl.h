/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * For tests/logs, which logs as an application on Zephyr does: here each line goes to tracegale_log(), as a port's own logging
 * would have it.
 */

#ifndef TG_TEST_LOG_CTRL_H_
#define TG_TEST_LOG_CTRL_H_

#include <tg_names.h>

#undef LOG_ERR
#undef LOG_WRN
#undef LOG_INF
#undef LOG_DBG
#define TG_APP_LOG(level, ...)                                                                                                  \
	do {                                                                                                                    \
		char text[512];                                                                                                 \
		int len = snprintf(text, sizeof(text), __VA_ARGS__);                                                            \
                                                                                                                                \
		tracegale_log(level, "test", text, MIN((size_t)len, sizeof(text) - 1));                                         \
	} while (0)
#define LOG_ERR(...) TG_APP_LOG(1, __VA_ARGS__)
#define LOG_WRN(...) TG_APP_LOG(2, __VA_ARGS__)
#define LOG_INF(...) TG_APP_LOG(3, __VA_ARGS__)
#define LOG_DBG(...) TG_APP_LOG(4, __VA_ARGS__)

#endif /* TG_TEST_LOG_CTRL_H_ */
