/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Between any two steps of an update, the application's own loop has its turn, and anything can happen: the power is cut, the
 * application pauses updates, or it gives this one up and takes the slot. So each of these is tried after the first step of a
 * check-in that downloads an image, then after the second, and so on until its last.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include "fake.h"
#include "store.h"

#define LEN_BASE 9001
#define LEN_NEXT 6003

static uint8_t base[LEN_BASE];
static uint8_t next[LEN_NEXT];

/* What happens, after which step, and how many there have been. */
static bool (*happens)(void);
static int happens_after;
static int steps;
static bool happened;

static bool between(void)
{
	if (++steps != happens_after) {
		return true;
	}
	happened = true;
	return happens();
}

static void *setup(void)
{
	make_image(base, sizeof(base), 2, 1);
	make_image(next, sizeof(next), 3, 2);
	tg_store_load();
	return NULL;
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);
	between_steps = NULL;
	tracegale_update_pause(false);
}

/* A new device, offered the image, checks in, and it happens after this step. @return false if the check-in was over before. */
static bool check_in_until(int step, bool window)
{
	fake_server_reset();
	device_reset(base, sizeof(base));
	offer(next, sizeof(next), 5);
	srv.window = window;
	steps = 0;
	happened = false;
	happens_after = step;
	between_steps = between;
	(void)checkin();
	between_steps = NULL;
	return happened;
}

/* The device then gets the image in the end, whatever happened, and reports nothing but that it did. */
static void expect_installed_in_the_end(int step)
{
	for (int i = 0; i < 4 && !in_slot(SLOT0, 0, next, sizeof(next)); i++) {
		zassert_ok(checkin(), "after step %d", step);
		device_restart();
	}
	zassert_true(in_slot(SLOT0, 0, next, sizeof(next)), "after step %d", step);
	zassert_ok(checkin());
	zassert_equal(srv.results, 1, "after step %d: %d results, the first %u", step, srv.results, srv.result_outcome[0]);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED, "after step %d", step);
	/* It stays. */
	device_restart();
	zassert_true(in_slot(SLOT0, 0, next, sizeof(next)));
}

static void after_every_step(bool (*what)(void), void (*then)(int step))
{
	for (int window = 0; window < 2; window++) {
		int step = 1;

		happens = what;
		for (; check_in_until(step, window != 0); step++) {
			then(step);
		}
		TC_PRINT("%d steps%s\n", step - 1, window != 0 ? ", with several requests on their way" : "");
		zassert_true(step > 40, "only %d steps", step - 1);
	}
}

static bool power_cut(void)
{
	return false;
}

static void restart_and_go_on(int step)
{
	device_restart();
	expect_installed_in_the_end(step);
}

ZTEST(ota_steps, test_power_cut_after_every_step)
{
	after_every_step(power_cut, restart_and_go_on);
}

/* A hash of the whole slot, with its end where MCUboot's request goes, to tell whether anything wrote to it. */
static uint8_t slot_then[TG_SHA256_SIZE];

static void slot_hash(uint8_t digest[TG_SHA256_SIZE])
{
	static uint8_t chunk[PAGE];
	const struct flash_area *fa;
	struct tg_sha256 ctx;

	zassert_ok(flash_area_open(SLOT1, &fa));
	tg_sha256_init(&ctx);
	for (size_t at = 0; at < fa->fa_size; at += sizeof(chunk)) {
		zassert_ok(flash_area_read(fa, at, chunk, sizeof(chunk)));
		tg_sha256_update(&ctx, chunk, sizeof(chunk));
	}
	tg_sha256_final(&ctx, digest);
	flash_area_close(fa);
}

static bool pause_updates(void)
{
	tracegale_update_pause(true);
	slot_hash(slot_then);
	return true;
}

static void expect_untouched_then_go_on(int step)
{
	uint8_t slot_now[TG_SHA256_SIZE];

	slot_hash(slot_now);
	zassert_mem_equal(slot_now, slot_then, sizeof(slot_now), "paused after step %d, and the slot was written", step);
	zassert_equal(srv.results, 0, "a pause is no result");
	tracegale_update_pause(false);
	expect_installed_in_the_end(step);
}

ZTEST(ota_steps, test_paused_after_every_step)
{
	after_every_step(pause_updates, expect_untouched_then_go_on);
}

/* What another updater writes, all over the slot, where MCUboot's request goes too. */
static uint8_t theirs[64];

static bool take_the_slot(void)
{
	tracegale_update_pause(true);
	zassert_ok(tracegale_update_abandon());
	slot_erase(SLOT1);
	memset(theirs, 0x5a, sizeof(theirs));
	for (size_t at = 0; at < image_start() + slot_room(); at += sizeof(theirs)) {
		scribble(SLOT1, at, theirs, sizeof(theirs));
	}
	return true;
}

static void expect_it_left_alone(int step)
{
	for (size_t at = 0; at < image_start() + slot_room(); at += sizeof(theirs)) {
		zassert_true(in_slot(SLOT1, at, theirs, sizeof(theirs)), "taken after step %d, and written at %zu since", step, at);
	}
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE, "after step %d", step);
	zassert_equal(srv.results, 0, "after step %d the server was told %u", step, srv.result_outcome[0]);
	/* Once updates are allowed again, the image is offered again, and taken from its start. */
	tracegale_update_pause(false);
	expect_installed_in_the_end(step);
}

ZTEST(ota_steps, test_given_up_after_every_step)
{
	after_every_step(take_the_slot, expect_it_left_alone);
}

ZTEST_SUITE(ota_steps, NULL, setup, NULL, after, NULL);
