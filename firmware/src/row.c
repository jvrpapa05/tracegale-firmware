/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Counts runs in a row that crashed, in RAM that a restart doesn't clear. One that has lasted ten minutes ends the row. A device in such a
 * loop may never live long enough for all that a check-in does, and the update that waits for it is usually what ends the loop. So core.c
 * then asks for the update early, and an application can leave out what the update doesn't need: tracegale_crashes_in_a_row().
 */

#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/linker/section_tags.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <tracegale/tracegale.h>

#include "build_id.h"
#include "reset.h"
#include "row.h"

#define ROW_MAGIC 0x5447524fu /* "TGRO" */
/* A run that lasts this long isn't part of a loop. */
#define LASTED_MS (10 * 60 * (int64_t)MSEC_PER_SEC)

/* Volatile, since a crash or a watchdog can end this run between any two writes. */
static TG_KEPT volatile struct {
	uint32_t magic;
	/* The build that ran, by the start of its build ID. Another one, such as an update that mends it, starts a row of its own. */
	uint32_t build;
	/* The runs in a row before this one, or 0 once this one has lasted. */
	uint16_t runs;
	/* This run is ending in a crash. */
	uint8_t crashed;
	/* A crash report got through in this run. */
	uint8_t reported;
	uint32_t check;
} kept;

static bool started;
#if defined(CONFIG_ZTEST)
/* A test plays many runs one after another, and its uptime doesn't start over. */
static int64_t begun;
#else
#define begun 0
#endif
/* As they were when this run started. */
static uint32_t runs_before;
static bool reported_before;

static uint32_t this_build(void)
{
	const uint8_t *id;

	return tg_build_id(&id) >= sizeof(uint32_t) ? sys_get_le32(id) : 0U;
}

static uint32_t check_of(void)
{
	return ~(kept.build ^ ((uint32_t)kept.runs << 16 | (uint32_t)kept.crashed << 8 | kept.reported));
}

/* Whether this RAM tells of an earlier run of this build. After a power cut, it holds anything. */
static bool sound(void)
{
	return kept.magic == ROW_MAGIC && kept.check == check_of() && kept.build == this_build();
}

static void keep(uint32_t runs, bool crashed, bool reported)
{
	kept.magic = 0;
	kept.build = this_build();
	kept.runs = (uint16_t)MIN(runs, UINT16_MAX);
	kept.crashed = crashed;
	kept.reported = reported;
	kept.check = check_of();
	kept.magic = ROW_MAGIC;
}

static bool ended_by_watchdog(void)
{
#if defined(CONFIG_TRACEGALE_RESET_REASON)
	uint32_t reason = tg_reset_reason();

	/* A watchdog, or a lockup: see reset_reason in the protocol. */
	return reason == 4U || reason == 7U;
#else
	return false;
#endif
}

static int start(void)
{
	if (!started) {
		bool known = sound();

		started = true;
		runs_before = known ? kept.runs : 0U;
		runs_before = (known && kept.crashed != 0U) || ended_by_watchdog() ? runs_before + 1U : 0U;
		reported_before = known && kept.reported != 0U;
		keep(runs_before, false, false);
	}
	return 0;
}

#if defined(__ZEPHYR__)
/* Before the application's main(), and after the reset cause is read. Without Zephyr, whoever asks first starts it. */
SYS_INIT(start, POST_KERNEL, 1);
#endif

uint32_t tg_row_left_ms(void)
{
	int64_t now = k_uptime_get() - begun;

	(void)start();
	if (kept.runs != 0U && now >= LASTED_MS) {
		keep(0, false, kept.reported != 0U);
	}
	return kept.runs != 0U ? (uint32_t)(LASTED_MS - now) : 0U;
}

void tg_row_report_sent(void)
{
	(void)start();
	keep(kept.runs, false, true);
}

bool tg_row_reported(void)
{
	(void)start();
	return reported_before;
}

uint32_t tracegale_crashes_in_a_row(void)
{
	(void)start();
	return runs_before;
}

void tracegale_crashed(void)
{
	/* The uptime isn't read here: Zephyr takes a lock for it, which the crash may have come from. The engine has noted if this run
	 * had lasted.
	 */
	bool known = sound();

	keep(known ? kept.runs : 0U, true, known && kept.reported != 0U);
}

#if defined(CONFIG_ZTEST)
void tg_row_test_restart(bool power_cut)
{
	started = false;
	begun = k_uptime_get();
	if (power_cut) {
		kept.magic = 0x5a5a5a5aU;
	}
	(void)start();
}

void tg_row_test_other_build(void)
{
	kept.build ^= 1U;
	kept.check = check_of();
	tg_row_test_restart(false);
}
#endif
