/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr's side of the logs: a log backend, which gives every record of the application, and of Zephyr itself, to logs.c.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/logging/log_msg.h>
#include <zephyr/sys/cbprintf.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "logs.h"

struct line {
	char text[CONFIG_TRACEGALE_LOGS_LINE_MAX];
	size_t len;
};

static int out(int c, void *ctx)
{
	struct line *line = ctx;

	if (line->len < sizeof(line->text)) {
		line->text[line->len++] = (char)c;
	}
	return 0;
}

/* Whether a module is one of CONFIG_TRACEGALE_LOGS_EXCLUDE's names, which are separated by spaces or commas. */
static bool excluded(const char *module)
{
	const char *list = CONFIG_TRACEGALE_LOGS_EXCLUDE;

	if (module == NULL || list[0] == '\0') {
		return false;
	}
	size_t len = strlen(module);

	while (*list != '\0') {
		while (*list == ' ' || *list == ',') {
			list++;
		}
		const char *end = list;

		while (*end != '\0' && *end != ' ' && *end != ',') {
			end++;
		}
		if ((size_t)(end - list) == len && len > 0 && memcmp(list, module, len) == 0) {
			return true;
		}
		list = end;
	}
	return false;
}

static void process(const struct log_backend *const backend, union log_msg_generic *generic)
{
	struct log_msg *msg = &generic->log;
	uint8_t level = log_msg_get_level(msg);
	int16_t source = log_msg_get_source_id(msg);
	const char *module = NULL;
	struct line line = {.len = 0};
	size_t package_len, data_len;
	uint8_t *package = log_msg_get_package(msg, &package_len);

	ARG_UNUSED(backend);
	/* 0 is printk and raw output, which has no level. */
	if (level == LOG_LEVEL_NONE || level > CONFIG_TRACEGALE_LOGS_LEVEL) {
		return;
	}
	if (source >= 0) {
		module = log_source_name_get(log_msg_get_domain(msg), source);
	}
	if (excluded(module)) {
		return;
	}
	if (package_len > 0) {
		(void)cbpprintf((cbprintf_cb)out, &line, package);
	}
	(void)log_msg_get_data(msg, &data_len);
	if (data_len > 0) {
		/* A hex dump's bytes could hold anything, so only their number is kept. */
		char note[24];
		int n = snprintk(note, sizeof(note), " (%u bytes of data)", (unsigned int)data_len);

		for (int i = 0; i < n && i < (int)sizeof(note); i++) {
			(void)out(note[i], &line);
		}
	}
	tg_logs_add(level, module, line.text, line.len);
}

static void dropped_by_zephyr(const struct log_backend *const backend, uint32_t cnt)
{
	ARG_UNUSED(backend);
	tg_logs_dropped(cnt);
}

static void panic(const struct log_backend *const backend)
{
	ARG_UNUSED(backend);
	/* Records are kept in RAM, and nothing is written anywhere at a panic. */
}

static const struct log_backend_api api = {
	.process = process,
	.dropped = dropped_by_zephyr,
	.panic = panic,
};

LOG_BACKEND_DEFINE(tracegale_logs, api, true);
