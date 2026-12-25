/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Over-the-air updates (CONFIG_TRACEGALE_OTA), with whole check-ins run through the core against the fake server in
 * fake.c. Flash is the simulator's, settings storage is real NVS on it, and Zephyr's own MCUboot code marks images. Only
 * the bootloader itself is a stand-in.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include <tracegale/tracegale.h>

#include "fake.h"
#include "fake_creds.h"
#include "store.h"
#include "wire.h"

/* Sizes that are no multiple of a write block, a message or a flash page. */
#define LEN_BASE 9001
#define LEN_NEXT 10003
#define LEN_OTHER 12345
/* Messages that the download of the next image takes. */
#define GETS_NEXT DIV_ROUND_UP(LEN_NEXT, BLOCK)
/* Image data in a small piece: these tests make small pieces 128-byte messages (fake.c), so whole write blocks under 103. */
#define SMALL 96
#define HOLD CONFIG_TRACEGALE_OTA_HOLD_S
#define TRIAL CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S

/* Version 1.2.0 runs. 1.3.0 and 1.4.0 are updates, 1.1.0 is older, and one more is 1.2.0 with other contents. */
static uint8_t base[LEN_BASE];
static uint8_t next[LEN_NEXT];
static uint8_t other[LEN_OTHER];
static uint8_t older[LEN_NEXT];
static uint8_t equal[LEN_NEXT];
static const uint8_t garbage[16] = {0xde, 0xad, 0xbe, 0xef, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

/* The application fills the storage that it shares with Tracegale, until nothing more fits, and makes room again. */
static int filled;

static void fill_storage(void)
{
	static const uint8_t value[48] = {1};
	char name[16];

	/* With large values first, and then the last bytes with small ones. */
	for (size_t len = sizeof(value); len > 0; len /= 4) {
		do {
			snprintf(name, sizeof(name), "app/%d", filled);
		} while (settings_save_one(name, value, len) == 0 && ++filled < 2000);
	}
	zassert_true(filled < 2000, "the storage never fills up");
}

static void free_storage(void)
{
	char name[16];

	for (; filled > 0; filled--) {
		snprintf(name, sizeof(name), "app/%d", filled - 1);
		(void)settings_delete(name);
	}
}

static void *setup(void)
{
	make_image(base, sizeof(base), 2, 1);
	make_image(next, sizeof(next), 3, 2);
	make_image(other, sizeof(other), 4, 3);
	make_image(older, sizeof(older), 1, 4);
	make_image(equal, sizeof(equal), 2, 5);
	/* Starts settings, as Tracegale's thread does at boot. */
	tg_store_load();
	return NULL;
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	fake_server_reset();
	/* If the last test failed with it full. */
	free_storage();
	device_reset(base, sizeof(base));
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_equal(update_result(), TRACEGALE_UPDATE_NO_RESULT);
}

static bool swaps(void)
{
	return !IS_ENABLED(CONFIG_MCUBOOT_BOOTLOADER_MODE_OVERWRITE_ONLY);
}

/* Downloads the next image whole, up to the restart that would install it. */
static void download_next(void)
{
	offer(next, sizeof(next), 5);
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
}

/* After a restart with a downloaded image: it runs, and the next check-in reports it installed. */
static void expect_installed(const uint8_t *image, size_t len, uint32_t image_ref)
{
	int results = srv.results;
	int checks = srv.checks;

	zassert_true(in_slot(SLOT0, 0, image, len), "the new image runs");
	zassert_equal(update_state(), TRACEGALE_UPDATE_TESTING);
	zassert_ok(checkin());
	zassert_equal(srv.results, results + 1);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);
	zassert_equal(srv.result_ref[srv.results - 1], image_ref);
	zassert_equal(srv.checks, checks, "the check-in that reports an update doesn't ask for another");
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_equal(update_result(), TRACEGALE_UPDATE_INSTALLED);
}

ZTEST(ota, test_nothing_announced_nothing_asked)
{
	offer(next, sizeof(next), 5);
	srv.pending = false;
	zassert_ok(checkin());
	zassert_equal(srv.hellos, 1);
	zassert_equal(srv.checks, 0, "a device asks only after the server said there may be an update");
}

ZTEST(ota, test_announced_but_nothing_offered)
{
	srv.pending = true;
	zassert_ok(checkin());
	zassert_equal(srv.checks, 1);
	zassert_equal(srv.gets, 0);
	zassert_equal(srv.results, 0);
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
}

ZTEST(ota, test_update_installed_and_confirmed)
{
	struct record record;

	download_next();
	zassert_equal(srv.checks, 1);
	zassert_equal(srv.gets, GETS_NEXT);
	zassert_equal(srv.bytes_sent, sizeof(next), "no byte is downloaded twice");
	zassert_equal(srv.results, 0, "nothing is reported before the image has run");
	zassert_equal(update_offset(), sizeof(next));
	zassert_equal(restarts.install, 1);
	zassert_true(blank_from(SLOT1, image_start() + ROUND_UP(sizeof(next), 8)) == false, "MCUboot was asked to try it");

	/* What's in settings storage. Devices in the field have this record, so its layout must stay. */
	zassert_true(record_read(&record));
	zassert_equal(record.version, 1);
	zassert_equal(record.phase, TRACEGALE_UPDATE_RESTART_PENDING);
	zassert_equal(record.image_ref, 5);
	zassert_equal(record.total_len, sizeof(next));
	zassert_mem_equal(record.sha256, srv.sha, sizeof(record.sha256));

	/* An application that puts the restart off is asked again after each check-in, and nothing else happens. */
	zassert_ok(checkin());
	zassert_equal(restarts.install, 2);
	zassert_equal(srv.checks, 1);
	zassert_equal(srv.gets, GETS_NEXT);

	device_restart();
	expect_installed(next, sizeof(next), 5);
	zassert_equal(restarts.install, 2);

	/* The server offers it once more. The device knows what it runs, and downloads nothing. */
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2);
	zassert_equal(srv.gets, GETS_NEXT);
	zassert_equal(srv.results, 2);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);

	k_sleep(K_SECONDS(TRIAL + 1));
	zassert_equal(restarts.revert, 0, "a confirmed image is never reverted");
	device_restart();
	zassert_true(in_slot(SLOT0, 0, next, sizeof(next)), "a confirmed image stays through a restart");
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
}

ZTEST(ota, test_continues_after_a_dropped_connection)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 20;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
	zassert_equal(update_offset(), 19 * BLOCK);
	zassert_equal(restarts.install, 0);

	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 19 * BLOCK, "it continues where it stopped");
	zassert_equal(srv.bytes_sent, sizeof(next));
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_continues_after_a_power_loss)
{
	offer(next, sizeof(next), 5);
	/* 29 blocks are in flash: the first page, and part of the second. */
	srv.drop_get_at = 30;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);

	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, PAGE, "the page that was being written is downloaded again, and nothing before it");
	zassert_equal(srv.bytes_sent, 29 * BLOCK + sizeof(next) - PAGE);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

/* A crash leaves the RAM that says where the download is, so nothing is downloaded twice, however large the flash's pages are. */
ZTEST(ota, test_continues_right_there_after_a_crash)
{
	offer(next, sizeof(next), 5);
	for (int life = 1; life <= 4; life++) {
		srv.gets = 0;
		srv.drop_get_at = 8;
		zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
		device_crashes();
		zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
		zassert_equal(srv.bytes_sent, life * 7 * BLOCK, "in run %d", life);
	}
	srv.drop_get_at = 0;
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 4 * 7 * BLOCK);
	zassert_equal(srv.bytes_sent, sizeof(next), "every byte came once");
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
	device_crashes();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_a_crash_in_the_middle_of_a_write)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 30;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	/* It came during the next write, which may have left bits that don't last. So the page is erased, as after a power cut. */
	tg_ota_test_spot(true);
	device_crashes();
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, PAGE);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_ram_that_is_behind_the_flash)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 30;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	/* A watchdog's reset lost the last lines of the data cache, so RAM doesn't know of the last piece. */
	scribble(SLOT1, image_start() + 29 * BLOCK, &next[29 * BLOCK], BLOCK);
	device_crashes();
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, PAGE);
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_ram_that_tells_of_another_image)
{
	static uint8_t other[9 * 1024];

	make_image(other, sizeof(other), 4, 77);
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 12;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	device_crashes();
	/* The server has another one now, which starts at its beginning. */
	srv.gets = 0;
	srv.bytes_sent = 0;
	offer(other, sizeof(other), 6);
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(srv.first_offset, 0);
	device_crashes();
	srv.drop_get_at = 0;
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 11 * BLOCK);
	zassert_equal(srv.bytes_sent, sizeof(other));
	device_restart();
	expect_installed(other, sizeof(other), 6);
}

ZTEST(ota, test_a_crash_at_the_end_of_a_page)
{
	const uint32_t whole = 2 * PAGE;

	zassert_not_equal(whole % BLOCK, 0);
	offer(next, sizeof(next), 5);
	/* A server with smaller pieces, so that one of them ends where a page does. */
	srv.chunk_max = 128;
	srv.drop_get_at = whole / 128 + 1;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(srv.bytes_sent, whole);
	device_crashes();
	srv.drop_get_at = 0;
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, whole);
	zassert_equal(srv.bytes_sent, sizeof(next));
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_a_write_cut_short_is_erased)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 30;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	/* Power was lost during the next write, which left bytes that aren't the image's. */
	scribble(SLOT1, image_start() + 29 * BLOCK, garbage, sizeof(garbage));

	device_restart();
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, PAGE);
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_a_write_cut_short_across_two_pages_is_erased)
{
	offer(next, sizeof(next), 5);
	/* 36 blocks are in flash, and the next block ends in the third page. */
	srv.drop_get_at = 37;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_true(36 * BLOCK < 2 * PAGE && 37 * BLOCK > 2 * PAGE);
	scribble(SLOT1, image_start() + 36 * BLOCK, &next[36 * BLOCK], 2 * PAGE - 36 * BLOCK);
	scribble(SLOT1, image_start() + 2 * PAGE, garbage, sizeof(garbage));
	if (CONFIG_TRACEGALE_OTA_ERASE_STEP > 0) {
		/* Before that write, the device had erased the third page and stored that it had. */
		uint32_t erased = image_start() + 3 * PAGE;

		zassert_ok(settings_save_one("tracegale/ota_erased", &erased, sizeof(erased)));
	}

	device_restart();
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 2 * PAGE);
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_power_loss_after_the_last_byte)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = GETS_NEXT;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	/* The last block reached flash, and power was lost before MCUboot was asked to try the image. */
	scribble(SLOT1, image_start() + (GETS_NEXT - 1) * BLOCK, &next[(GETS_NEXT - 1) * BLOCK],
		 sizeof(next) - (GETS_NEXT - 1) * BLOCK);

	device_restart();
	zassert_true(in_slot(SLOT0, 0, base, sizeof(base)));
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 2 * PAGE);
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_power_loss_before_the_request_is_recorded)
{
	struct record record;

	download_next();
	/* MCUboot was asked, and power was lost before that was recorded. */
	zassert_true(record_read(&record));
	record.phase = TRACEGALE_UPDATE_DOWNLOADING;
	record_write(&record, sizeof(record));

	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_blank_pages_inside_an_image)
{
	/* The second page of this image is what erased flash looks like. */
	static uint8_t holed[LEN_NEXT];

	memcpy(holed, next, sizeof(holed));
	memset(&holed[PAGE], 0xff, PAGE);
	offer(holed, sizeof(holed), 5);
	/* Stopped in the third page. */
	srv.drop_get_at = 40;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	device_restart();
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 2 * PAGE);
	zassert_true(in_slot(SLOT1, image_start(), holed, sizeof(holed)));
	device_restart();
	expect_installed(holed, sizeof(holed), 5);
}

ZTEST(ota, test_stopped_inside_a_blank_page)
{
	static uint8_t holed[LEN_NEXT];

	memcpy(holed, next, sizeof(holed));
	memset(&holed[PAGE], 0xff, PAGE);
	offer(holed, sizeof(holed), 5);
	srv.drop_get_at = 30;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	device_restart();
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 0, "flash can't tell how far it got, so it goes back to the last page with data");
	zassert_true(in_slot(SLOT1, image_start(), holed, sizeof(holed)));
	device_restart();
	expect_installed(holed, sizeof(holed), 5);
}

ZTEST(ota, test_short_replies)
{
	offer(next, sizeof(next), 5);
	/* The device takes the 48 bytes that fill whole write blocks, and asks again for the other 2. */
	srv.chunk_max = 50;
	zassert_ok(checkin());
	zassert_equal(srv.gets, DIV_ROUND_UP(sizeof(next), 48));
	zassert_true(srv.bytes_sent > sizeof(next));
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

/* A network that never delivers a large reply: the first part comes, then nothing (seen on a roaming IoT SIM). */
ZTEST(ota, test_large_pieces_never_arrive)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_above = 100;
	zassert_ok(checkin(), "the check-in goes on with smaller pieces, on a new connection");
	zassert_equal(srv.opens, 2);
	zassert_equal(srv.hellos, 1, "the new connection asks for the update without checking in again");
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
	zassert_equal(srv.bytes_sent, sizeof(next));
	zassert_true(srv.gets > GETS_NEXT + 1, "the pieces are smaller");
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_small_pieces_until_a_restart)
{
	int gets;

	offer(next, sizeof(next), 5);
	srv.drop_get_above = 100;
	srv.drop_get_at = 10;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(srv.opens, 2, "one reconnect, for the large piece");
	zassert_equal(update_offset(), 8 * SMALL, "the piece before the dropped one");

	size_t offset_then = update_offset();

	srv.drop_get_at = 0;
	srv.drop_get_above = 0;
	gets = srv.gets;
	zassert_ok(checkin());
	zassert_equal(srv.opens, 3);
	zassert_equal(srv.gets - gets, (int)DIV_ROUND_UP(sizeof(next) - offset_then, SMALL), "still small pieces");
	device_restart();
	expect_installed(next, sizeof(next), 5);

	/* RAM starts again, so full-size pieces are tried again. */
	offer(other, sizeof(other), 6);
	gets = srv.gets;
	zassert_ok(checkin());
	zassert_equal(srv.gets - gets, (int)DIV_ROUND_UP(sizeof(other), BLOCK));
}

/* A connection lost in the middle of a download that was going well keeps the full size, and doesn't reconnect. */
ZTEST(ota, test_a_drop_after_large_pieces_keeps_them)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 5;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(srv.opens, 1);
	zassert_equal(update_offset(), 4 * BLOCK);
	zassert_ok(checkin());
	zassert_equal(srv.gets, 5 + (int)DIV_ROUND_UP(sizeof(next) - 4 * BLOCK, BLOCK));
}

/* If small pieces don't come either, the check-in gives up after one reconnect, as before. */
ZTEST(ota, test_small_pieces_that_never_arrive_either)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_above = 50;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(srv.opens, 2);
	zassert_equal(srv.gets, 2);
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(srv.opens, 3, "no more reconnects");
	zassert_equal(srv.gets, 3);
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
}

ZTEST(ota, test_a_server_that_sends_nothing)
{
	offer(next, sizeof(next), 5);
	srv.chunk_max = 0;
	zassert_equal(checkin(), -TRACEGALE_ERR_BAD_REPLY);
	zassert_equal(srv.gets, 3, "the device gives up after three empty replies");
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);

	/* Less than an image header at the start is as good as nothing. */
	srv.chunk_max = 24;
	zassert_equal(checkin(), -TRACEGALE_ERR_BAD_REPLY);
	zassert_equal(srv.gets, 6);
	zassert_true(blank_from(SLOT1, 0));

	srv.chunk_max = UINT32_MAX;
	zassert_ok(checkin());
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_data_for_another_image_or_place)
{
	offer(next, sizeof(next), 5);
	srv.wrong_ref = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_BAD_REPLY);
	srv.wrong_ref = false;
	srv.wrong_offset = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_BAD_REPLY);
	zassert_equal(srv.gets, 2);
	zassert_true(blank_from(SLOT1, 0), "nothing of it is written");
	zassert_equal(srv.results, 0);
}

ZTEST(ota, test_damaged_image_attempt_limit_and_wait)
{
	struct record record;

	offer(next, sizeof(next), 5);
	srv.corrupt_at = 5000;
	zassert_ok(checkin());
	zassert_equal(srv.gets, GETS_NEXT);
	zassert_equal(srv.results, 1, "it's reported in the same check-in");
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_DAMAGED);
	zassert_equal(restarts.install, 0, "MCUboot is never asked to try it");
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_equal(update_result(), TRACEGALE_UPDATE_DAMAGED);

	/* The device waits before it takes another update: first this long, then twice as long each time. */
	zassert_ok(checkin());
	k_sleep(K_SECONDS(HOLD - 2));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 1);
	k_sleep(K_SECONDS(3));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2);
	zassert_equal(srv.gets, 2 * GETS_NEXT);
	zassert_equal(srv.results, 2);

	k_sleep(K_SECONDS(2 * HOLD - 2));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2);
	k_sleep(K_SECONDS(3));
	zassert_ok(checkin());
	zassert_equal(srv.gets, 3 * GETS_NEXT);
	zassert_equal(srv.results, 3);
	zassert_true(record_read(&record));
	zassert_equal(record.failures, 3);
	zassert_equal(record.streak, 3);

	/* Three attempts are the limit. From now on this image is declined, even if the server's copy is repaired. */
	srv.corrupt_at = -1;
	k_sleep(K_SECONDS(4 * HOLD + 1));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 4);
	zassert_equal(srv.gets, 3 * GETS_NEXT, "nothing is downloaded");
	zassert_equal(srv.results, 4);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_DAMAGED);

	/* Another image is welcome. */
	offer(other, sizeof(other), 6);
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(other, sizeof(other), 6);
	zassert_true(record_read(&record));
	zassert_equal(record.failures, 0);
	zassert_equal(record.streak, 0, "after an update that worked, the next one doesn't wait");
}

ZTEST(ota, test_the_wait_does_not_stop_an_unfinished_download)
{
	offer(next, sizeof(next), 5);
	srv.corrupt_at = 5000;
	zassert_ok(checkin());
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_DAMAGED);
	k_sleep(K_SECONDS(HOLD + 1));

	/* The wait is over and another image is on its way, when power is lost. */
	offer(other, sizeof(other), 6);
	srv.corrupt_at = -1;
	srv.drop_get_at = srv.gets + 30;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	device_restart();

	/* The wait counts again from this start, but only for an update that would erase the slot. This one continues. */
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, PAGE);
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(other, sizeof(other), 6);
}

ZTEST(ota, test_not_an_image)
{
	static uint8_t junk[LEN_NEXT];

	memcpy(junk, next, sizeof(junk));
	junk[0] ^= 0xff;
	offer(junk, sizeof(junk), 5);
	zassert_ok(checkin());
	zassert_equal(srv.gets, 1, "the first block shows it");
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_NOT_AN_IMAGE);
	zassert_true(blank_from(SLOT1, 0), "nothing of it is written");

	/* It can't end differently, so it isn't downloaded again. */
	k_sleep(K_SECONDS(HOLD + 1));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2);
	zassert_equal(srv.gets, 1);
	zassert_equal(srv.results, 2);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_NOT_AN_IMAGE);
}

ZTEST(ota, test_older_image_refused)
{
	offer(older, sizeof(older), 5);
	zassert_ok(checkin());
	zassert_equal(srv.gets, 1);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_DOWNGRADE);
	zassert_true(blank_from(SLOT1, 0));
	zassert_equal(restarts.install, 0);

	/* The slot was erased for it, so the device waits, as after any update that didn't work. */
	offer(next, sizeof(next), 6);
	zassert_ok(checkin());
	zassert_equal(srv.checks, 1);
	k_sleep(K_SECONDS(HOLD + 1));
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
}

ZTEST(ota, test_same_version_with_other_contents_is_taken)
{
	offer(equal, sizeof(equal), 5);
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(equal, sizeof(equal), 5);
}

ZTEST(ota, test_too_large)
{
	scribble(SLOT1, 0, garbage, sizeof(garbage));
	offer(next, sizeof(next), 5);
	srv.total_len = slot_room() + 1;
	zassert_ok(checkin());
	zassert_equal(srv.gets, 0);
	zassert_equal(srv.results, 1);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_TOO_LARGE);
	zassert_true(in_slot(SLOT1, 0, garbage, sizeof(garbage)), "the slot isn't touched");
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
}

ZTEST(ota, test_too_small)
{
	scribble(SLOT1, 0, garbage, sizeof(garbage));
	offer(next, 31, 5);
	zassert_ok(checkin());
	zassert_equal(srv.gets, 0);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_NOT_AN_IMAGE);
	zassert_true(in_slot(SLOT1, 0, garbage, sizeof(garbage)));
}

ZTEST(ota, test_a_kind_this_firmware_does_not_know)
{
	scribble(SLOT1, 0, garbage, sizeof(garbage));
	offer(next, sizeof(next), 5);
	srv.kind = 1;
	zassert_ok(checkin());
	zassert_equal(srv.gets, 0);
	zassert_equal(srv.results, 1);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_UNSUPPORTED_KIND);
	zassert_equal(srv.result_ref[0], 5);
	zassert_true(in_slot(SLOT1, 0, garbage, sizeof(garbage)));

	/* Nothing was erased for it, so a full image right after it is taken. */
	srv.kind = 0;
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
}

ZTEST(ota, test_the_running_image_is_not_downloaded)
{
	scribble(SLOT1, 0, garbage, sizeof(garbage));
	offer(base, sizeof(base), 5);
	zassert_ok(checkin());
	zassert_equal(srv.gets, 0);
	zassert_equal(srv.results, 1);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);
	zassert_true(in_slot(SLOT1, 0, garbage, sizeof(garbage)));
}

ZTEST(ota, test_what_is_erased_for_an_install)
{
	static const uint8_t blank[16] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
					  0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
	size_t far = slot_room() - 2 * PAGE;

	/* Left by something else: at the start, just after where this image ends, and far behind it. */
	scribble(SLOT1, 0, garbage, sizeof(garbage));
	scribble(SLOT1, image_start() + ROUND_UP(sizeof(next), PAGE), garbage, sizeof(garbage));
	scribble(SLOT1, far, garbage, sizeof(garbage));
	/* And where MCUboot's request goes: writing it over this would fail, as on real flash. */
	scribble(SLOT1, image_start() + slot_room() - sizeof(garbage), garbage, sizeof(garbage));
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 2;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_true(in_slot(SLOT1, image_start(), next, BLOCK));
	if (image_start() > 0) {
		zassert_true(in_slot(SLOT1, 0, blank, sizeof(blank)));
	}
	if (CONFIG_TRACEGALE_OTA_ERASE_STEP == 0) {
		zassert_true(blank_from(SLOT1, image_start() + BLOCK), "the whole slot is erased first");
	} else {
		zassert_true(in_slot(SLOT1, far, garbage, sizeof(garbage)), "far behind, it's erased later");
	}

	/* A power loss, and the download continues. What lies after the image doesn't confuse it. */
	device_restart();
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	zassert_true(in_slot(SLOT1, image_start(), next, sizeof(next)));
	if (CONFIG_TRACEGALE_OTA_ERASE_STEP > 0) {
		zassert_true(in_slot(SLOT1, far, garbage, sizeof(garbage)),
			     "what nothing reads isn't erased, since hundreds of pages in a row hold up the application");
	}
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_the_wait_counts_across_restarts)
{
	offer(next, sizeof(next), 5);
	srv.corrupt_at = 5000;
	zassert_ok(checkin());
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_DAMAGED);
	srv.corrupt_at = -1;

	/* A device that never runs as long as the wait in one go, such as one that browns out often, still gets through it. */
	for (int i = 0; i < 3; i++) {
		k_sleep(K_SECONDS(HOLD / 4));
		device_restart();
		zassert_ok(checkin());
		zassert_equal(srv.checks, 1, "still waiting after %d restarts", i + 1);
	}
	k_sleep(K_SECONDS(HOLD / 4));
	device_restart();
	k_sleep(K_SECONDS(5));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2, "the time before each restart counts");
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_the_trial_waits_for_a_link_that_is_down_at_boot)
{
	if (!swaps()) {
		ztest_test_skip();
	}
	download_next();
	/* The application keeps its link down until it has a use for it, which can be long after a start. */
	tracegale_link_set(false);
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_TESTING);
	k_sleep(K_SECONDS(TRIAL + 1));
	zassert_equal(restarts.revert, 0, "a good image isn't reverted for a link it doesn't have yet");

	tracegale_link_set(true);
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	k_sleep(K_SECONDS(TRIAL + 1));
	zassert_equal(restarts.revert, 0);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);

	/* When the link comes up and the image still can't reach the server, the trial counts from then. */
	offer(other, sizeof(other), 6);
	zassert_ok(checkin());
	tracegale_link_set(false);
	device_restart();
	srv.offline = true;
	k_sleep(K_SECONDS(TRIAL / 2));
	tracegale_link_set(true);
	k_sleep(K_SECONDS(TRIAL - 1));
	zassert_equal(restarts.revert, 0);
	k_sleep(K_SECONDS(2));
	zassert_equal(restarts.revert, 1);
}

/* An image on trial that another updater installed, as the first image with Tracegale is in a product that had one before. */
ZTEST(ota, test_another_updaters_trial)
{
	if (!swaps()) {
		ztest_test_skip();
	}
	other_updater_installs(next, sizeof(next));
	zassert_true(in_slot(SLOT0, 0, next, sizeof(next)));
	zassert_equal(update_state(), TRACEGALE_UPDATE_TESTING);
	offer(other, sizeof(other), 6);
	srv.offline = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_CONNECT);
	zassert_true(in_slot(SLOT1, 0, base, sizeof(base)), "the image to go back to is still there");

	/* The first check-in that works keeps the new one, and only then is the slot free for the update that waits. */
	srv.offline = false;
	zassert_ok(checkin());
	zassert_equal(srv.results, 0, "the server knows nothing of that update");
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(other, sizeof(other), 6);
	k_sleep(K_SECONDS(TRIAL + 1));
	zassert_equal(restarts.revert, 0);
}

ZTEST(ota, test_another_updaters_trial_that_fails)
{
	if (!swaps()) {
		ztest_test_skip();
	}
	/* Not provisioned, so that it can't check in says nothing about the image. */
	other_updater_installs(next, sizeof(next));
	k_sleep(K_SECONDS(TRIAL + 1));
	zassert_equal(restarts.revert, 0);

	FAKE_PROVISION();
	srv.offline = true;
	k_sleep(K_SECONDS(61));
	zassert_equal(restarts.revert, 1, "the previous image comes back at the restart that Tracegale asks for");
	device_restart();
	zassert_true(in_slot(SLOT0, 0, base, sizeof(base)));
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_ok(tracegale_provision_erase());
}

ZTEST(ota, test_abandon_a_partial_download)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 10;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);

	/* The application's other updater takes the slot. */
	tracegale_update_pause(true);
	zassert_ok(tracegale_update_abandon());
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	slot_erase(SLOT1);
	scribble(SLOT1, image_start(), other, sizeof(other));

	/* Later, Tracegale's update starts over, rather than continue on the other image. */
	tracegale_update_pause(false);
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 0);
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_abandon_an_image_waiting_to_be_installed)
{
	download_next();
	tracegale_update_pause(true);
	zassert_ok(tracegale_update_abandon());
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	device_restart();
	zassert_true(in_slot(SLOT0, 0, base, sizeof(base)), "MCUboot isn't asked to install it any more");
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_equal(restarts.install, 1);
}

ZTEST(ota, test_a_slot_another_updater_wrote_is_not_continued)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 30;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);

	/* Something else rewrote the slot, without telling Tracegale, and the device restarted. */
	slot_erase(SLOT1);
	scribble(SLOT1, image_start(), other, sizeof(other));
	device_restart();
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 0, "the download starts over");
	zassert_equal(srv.results, 0, "rather than end as damaged");
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

/* ---- Several requests in flight ---- */

static void pause_at_10(void);

/* The window tests need one larger than a single request. */
static void window_or_skip(void)
{
	if (CONFIG_TRACEGALE_OTA_WINDOW < 2) {
		ztest_test_skip();
	}
	srv.window = true;
}

ZTEST(ota, test_window_download)
{
	window_or_skip();
	download_next();
	zassert_equal(srv.most_in_flight, CONFIG_TRACEGALE_OTA_WINDOW, "the window is used");
	zassert_equal(srv.gets, GETS_NEXT, "each piece asked for once");
	zassert_equal(srv.bytes_sent, sizeof(next));
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_window_replies_out_of_order)
{
	window_or_skip();
	srv.reorder = true;
	download_next();
	zassert_true(srv.gets > GETS_NEXT, "pieces that came out of order are asked for again");
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_window_connection_drops)
{
	window_or_skip();
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 20;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
	/* What arrived before the drop is in the slot, in order, with nothing after it. */
	zassert_equal(update_offset(), 19 * BLOCK);
	zassert_true(in_slot(SLOT1, image_start(), next, 19 * BLOCK));
	zassert_true(blank_from(SLOT1, image_start() + 19 * BLOCK));

	srv.drop_get_at = 0;
	device_restart();
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

static void refuse_at_12(void)
{
	if (srv.gets == 12) {
		srv.error_on_get = TG_WIRE_ERR_RATE_LIMITED;
	}
}

ZTEST(ota, test_window_server_refuses_partway)
{
	window_or_skip();
	srv.on_get = refuse_at_12;
	offer(next, sizeof(next), 5);
	zassert_equal(checkin(), -TRACEGALE_ERR_SERVER, "a refusal fails the attempt, after the rest in flight are read");
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
	zassert_equal(update_offset(), 11 * BLOCK);

	srv.on_get = NULL;
	srv.error_on_get = 0;
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 11 * BLOCK, "it continues where the slot ends");
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_window_pause)
{
	window_or_skip();
	srv.on_get = pause_at_10;
	offer(next, sizeof(next), 5);
	zassert_ok(checkin());
	uint32_t at = update_offset();

	zassert_true(at > 0 && at < 10 * BLOCK);
	zassert_true(blank_from(SLOT1, image_start() + at), "nothing is written after the pause");
	srv.on_get = NULL;
	tracegale_update_pause(false);
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, at);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

/* The application hears of an update's stages, also of an end that came while the device restarted. */
static void expect_event(enum tracegale_event_kind kind, int value)
{
	struct tracegale_event event = {0};

	zassert_true(tracegale_get_event(&event), "no event, but %d expected", kind);
	zassert_equal(event.kind, kind, "event %d, not %d", event.kind, kind);
	zassert_equal(event.value, value, "value %d", event.value);
}

ZTEST(ota, test_events)
{
	extern void (*tg_event_keep)(enum tracegale_event_kind kind, int value, int detail);
	struct tracegale_event event;

	while (tracegale_get_event(&event)) {
	}
	download_next();
	expect_event(TRACEGALE_EVENT_CHECKED_IN, 0);
	expect_event(TRACEGALE_EVENT_UPDATE_READY, 0);
	device_restart();
	zassert_ok(checkin());
	expect_event(TRACEGALE_EVENT_CHECKED_IN, 0);
	expect_event(TRACEGALE_EVENT_UPDATE_ENDED, TRACEGALE_UPDATE_INSTALLED);
	zassert_false(tracegale_get_event(&event));

	/* The next image isn't started, which Tracegale finds at boot, before the application's first call. */
	offer(other, sizeof(other), 6);
	zassert_ok(checkin());
	bootloader_refuses = true;
	while (tracegale_get_event(&event)) {
	}
	tg_event_keep = NULL;
	device_restart();
	expect_event(TRACEGALE_EVENT_UPDATE_ENDED, TRACEGALE_UPDATE_NOT_STARTED);
	zassert_false(tracegale_get_event(&event));
}

static bool progress_watched;
static int progress_calls;
static uint32_t progress_last;

void tracegale_update_progress(uint32_t offset, uint32_t total)
{
	if (!progress_watched) {
		return;
	}
	zassert_equal(total, srv.total_len);
	zassert_true(offset > progress_last);
	progress_last = offset;
	progress_calls++;
}

ZTEST(ota, test_progress)
{
	progress_calls = 0;
	progress_last = 0;
	progress_watched = true;
	download_next();
	progress_watched = false;
	zassert_equal(progress_calls, GETS_NEXT, "once for each piece");
	zassert_equal(progress_last, sizeof(next));
}

ZTEST(ota, test_image_not_confirmed_is_reverted)
{
	if (!swaps()) {
		/* In this mode MCUboot keeps no previous image. */
		ztest_test_skip();
	}
	download_next();
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_TESTING);
	zassert_true(in_slot(SLOT0, 0, next, sizeof(next)));

	/* The new image can't reach the server. */
	srv.offline = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_CONNECT);
	k_sleep(K_SECONDS(TRIAL - 1));
	zassert_equal(restarts.revert, 0);
	k_sleep(K_SECONDS(2));
	zassert_equal(restarts.revert, 1, "Tracegale asks for a restart, so MCUboot brings the previous image back");
	k_sleep(K_SECONDS(180));
	zassert_equal(restarts.revert, 4, "an application that puts it off is asked again every minute");
	zassert_equal(restarts.install, 1);

	device_restart();
	zassert_true(in_slot(SLOT0, 0, base, sizeof(base)));
	zassert_equal(update_state(), TRACEGALE_UPDATE_REPORTING);
	srv.offline = false;
	zassert_ok(checkin());
	zassert_equal(srv.results, 1);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_REVERTED);
	zassert_equal(srv.result_ref[0], 5);
	zassert_equal(srv.checks, 1, "the check-in that reports a failure doesn't ask for the image again");
	zassert_equal(update_result(), TRACEGALE_UPDATE_REVERTED);

	/* It waits, counted from the restart, and then gives the image another try. */
	k_sleep(K_SECONDS(HOLD - 2));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 1);
	k_sleep(K_SECONDS(3));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2);
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_restart_during_the_trial_reverts)
{
	if (!swaps()) {
		ztest_test_skip();
	}
	download_next();
	device_restart();
	/* Any restart before the image is confirmed, such as a crash, ends the trial. */
	device_restart();
	zassert_true(in_slot(SLOT0, 0, base, sizeof(base)));
	zassert_ok(checkin());
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_REVERTED);
	k_sleep(K_SECONDS(TRIAL + 1));
	zassert_equal(restarts.revert, 0, "the previous image isn't on trial");
}

ZTEST(ota, test_image_that_mcuboot_refuses)
{
	download_next();
	/* For example, its signature is wrong. */
	bootloader_refuses = true;
	device_restart();
	zassert_true(in_slot(SLOT0, 0, base, sizeof(base)));
	zassert_equal(update_state(), TRACEGALE_UPDATE_REPORTING);
	zassert_ok(checkin());
	zassert_equal(srv.results, 1);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_NOT_STARTED);
	zassert_equal(srv.checks, 1);
	zassert_equal(restarts.install, 1);

	/* Held, and then tried again. */
	zassert_ok(checkin());
	zassert_equal(srv.checks, 1);
	k_sleep(K_SECONDS(HOLD + 1));
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2);
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
}

ZTEST(ota, test_result_is_kept_until_the_server_has_it)
{
	offer(next, sizeof(next), 5);
	srv.corrupt_at = 9000;
	srv.drop_result_at = 1;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);
	zassert_equal(update_state(), TRACEGALE_UPDATE_REPORTING);

	/* Through a power loss too. */
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_REPORTING);
	zassert_equal(update_result(), TRACEGALE_UPDATE_DAMAGED);
	srv.offline = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_CONNECT);
	srv.offline = false;
	zassert_ok(checkin());
	zassert_equal(srv.results, 2);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_DAMAGED);
	zassert_equal(srv.checks, 1);
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_ok(checkin());
	zassert_equal(srv.results, 2, "it's sent once");
}

ZTEST(ota, test_result_the_server_refuses)
{
	struct record record = {.version = 1, .phase = TRACEGALE_UPDATE_REPORTING, .outcome = TRACEGALE_UPDATE_REVERTED,
				.failures = 1, .image_ref = 77, .total_len = 5000};

	/* A device in the field, with a result to report, whose rollout the server meanwhile deleted. */
	record_write(&record, sizeof(record));
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_REPORTING);

	/* A busy server is asked again. */
	srv.error_on_result = TG_WIRE_ERR_RATE_LIMITED;
	zassert_equal(checkin(), -TRACEGALE_ERR_SERVER);
	zassert_equal(update_state(), TRACEGALE_UPDATE_REPORTING);
	srv.error_on_result = TG_WIRE_ERR_SERVER_BUSY;
	zassert_equal(checkin(), -TRACEGALE_ERR_SERVER);

	/* A server that doesn't know the image any more is not. */
	srv.error_on_result = TG_WIRE_ERR_UNKNOWN_IMAGE;
	zassert_ok(checkin());
	zassert_equal(srv.results, 3);
	zassert_equal(srv.result_ref[2], 77);
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_REVERTED);
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_ok(checkin());
	zassert_equal(srv.results, 3);
}

static void pause_at_10(void)
{
	if (srv.gets == 10) {
		tracegale_update_pause(true);
	}
}

ZTEST(ota, test_pause)
{
	offer(next, sizeof(next), 5);
	tracegale_update_pause(true);
	zassert_ok(checkin());
	zassert_equal(srv.checks, 0, "a paused device doesn't ask");
	zassert_true(in_slot(SLOT1, 0, (const uint8_t[8]){0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}, 8));

	tracegale_update_pause(false);
	srv.on_get = pause_at_10;
	zassert_ok(checkin(), "a paused download isn't a failed check-in");
	zassert_equal(srv.gets, 10, "it stops within one message");
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING);
	zassert_equal(update_offset(), 9 * BLOCK, "the piece on its way when it paused isn't written");
	zassert_true(blank_from(SLOT1, image_start() + 9 * BLOCK));
	zassert_equal(srv.results, 0);

	zassert_ok(checkin());
	zassert_equal(srv.checks, 1);
	zassert_equal(srv.gets, 10);

	srv.on_get = NULL;
	tracegale_update_pause(false);
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 9 * BLOCK);
	zassert_equal(srv.bytes_sent, sizeof(next) + BLOCK);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

static void change_at_10(void)
{
	if (srv.gets == 10) {
		offer(other, sizeof(other), 6);
	}
}

ZTEST(ota, test_rollout_changes_during_a_download)
{
	offer(next, sizeof(next), 5);
	srv.on_get = change_at_10;
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2, "told that the image is gone, the device asks what to do now");
	zassert_equal(srv.gets, 10 + DIV_ROUND_UP(sizeof(other), BLOCK));
	zassert_equal(srv.results, 0, "an image that was withdrawn isn't a failure");
	zassert_true(in_slot(SLOT1, image_start(), other, sizeof(other)));
	zassert_true(blank_from(SLOT1, image_start() + ROUND_UP(sizeof(other), PAGE)) == false);
	device_restart();
	expect_installed(other, sizeof(other), 6);
}

static void withdraw_at_10(void)
{
	if (srv.gets == 10) {
		srv.offer = false;
	}
}

ZTEST(ota, test_rollout_stopped_during_a_download)
{
	offer(next, sizeof(next), 5);
	srv.on_get = withdraw_at_10;
	zassert_ok(checkin());
	zassert_equal(srv.checks, 2);
	zassert_equal(srv.gets, 10);
	zassert_equal(srv.results, 0);
	zassert_equal(update_state(), TRACEGALE_UPDATE_DOWNLOADING, "what's in the slot stays, in case it's offered again");

	/* It is, and the download continues. */
	srv.on_get = NULL;
	srv.offer = true;
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 9 * BLOCK);
	zassert_equal(srv.bytes_sent, sizeof(next));
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
}

ZTEST(ota, test_server_keeps_refusing_the_download)
{
	offer(next, sizeof(next), 5);
	srv.error_on_get = TG_WIRE_ERR_BAD_OFFSET;
	zassert_equal(checkin(), -TRACEGALE_ERR_SERVER);
	zassert_equal(srv.checks, 2, "it asks once more, not forever");
	zassert_equal(srv.gets, 2);
	zassert_equal(srv.results, 0);

	srv.error_on_get = TG_WIRE_ERR_RATE_LIMITED;
	zassert_equal(checkin(), -TRACEGALE_ERR_SERVER);
	zassert_equal(srv.checks, 3);
	zassert_equal(srv.gets, 3);
}

ZTEST(ota, test_same_image_under_a_new_reference)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 20;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);

	/* A new rollout of the same image. */
	srv.image_ref = 9;
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 19 * BLOCK, "the download continues");
	zassert_equal(srv.bytes_sent, sizeof(next));
	device_restart();
	expect_installed(next, sizeof(next), 9);
}

ZTEST(ota, test_another_image_replaces_an_unfinished_one)
{
	offer(next, sizeof(next), 5);
	srv.drop_get_at = 20;
	zassert_equal(checkin(), -TRACEGALE_ERR_TIMEOUT);

	offer(other, sizeof(other), 6);
	zassert_ok(checkin());
	zassert_equal(srv.first_offset, 0);
	zassert_true(in_slot(SLOT1, image_start(), other, sizeof(other)));
	zassert_equal(srv.results, 0);
	device_restart();
	expect_installed(other, sizeof(other), 6);
}

ZTEST(ota, test_server_errors_when_asked)
{
	offer(next, sizeof(next), 5);
	/* A refusal that asking again can't change doesn't fail the check-in. */
	srv.error_on_check = TG_WIRE_ERR_NOT_AUTHORIZED;
	zassert_ok(checkin());
	zassert_equal(srv.checks, 1);
	zassert_equal(srv.gets, 0);

	srv.error_on_check = TG_WIRE_ERR_RATE_LIMITED;
	zassert_equal(checkin(), -TRACEGALE_ERR_SERVER);
	srv.error_on_check = TG_WIRE_ERR_SERVER_BUSY;
	zassert_equal(checkin(), -TRACEGALE_ERR_SERVER);
	zassert_equal(srv.gets, 0);
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
}

ZTEST(ota, test_stored_record_that_is_not_ours)
{
	struct record record = {.version = 2, .phase = TRACEGALE_UPDATE_REPORTING, .outcome = TRACEGALE_UPDATE_REVERTED,
				.image_ref = 77};

	/* Written by a later version of this firmware, before a downgrade. */
	record_write(&record, sizeof(record));
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
	zassert_equal(update_result(), TRACEGALE_UPDATE_NO_RESULT);

	record.version = 1;
	record.phase = 9;
	record_write(&record, sizeof(record));
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);

	record.phase = TRACEGALE_UPDATE_REPORTING;
	record_write(&record, sizeof(record) - 1);
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);

	/* And updates still work. */
	download_next();
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

ZTEST(ota, test_offline_during_trial_then_online)
{
	download_next();
	device_restart();
	srv.offline = true;
	zassert_equal(checkin(), -TRACEGALE_ERR_CONNECT);
	zassert_equal(update_state(), TRACEGALE_UPDATE_TESTING, "an image is confirmed only once it reached the server");
	srv.offline = false;
	expect_installed(next, sizeof(next), 5);
	k_sleep(K_SECONDS(TRIAL + 1));
	zassert_equal(restarts.revert, 0);
}

#if defined(__ZEPHYR__)
ZTEST(ota, test_stored_values_are_not_called_unknown)
{
	static const char *const names[] = {"tracegale/ota", "tracegale/ota_wait", "tracegale/ota_erased", "tracegale/ota_head",
					    "tracegale/ota_known0"};

	/* Zephyr logs an error, and Tracegale uploads it, for each stored value its owner refuses when all are loaded. */
	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		zassert_ok(settings_runtime_set(names[i], garbage, sizeof(garbage)), "%s", names[i]);
	}
	zassert_equal(settings_runtime_set("tracegale/nothing", garbage, sizeof(garbage)), -ENOENT);
}
#endif

ZTEST(ota, test_full_storage)
{
	if (IS_ENABLED(CONFIG_FLASH_SIMULATOR_SIMULATE_TIMING)) {
		/* At the speed of slow flash, NVS takes minutes to tidy up after a thousand values, also in the tests that follow. */
		ztest_test_skip();
	}
	fill_storage();
	offer(next, sizeof(next), 5);
	zassert_ok(checkin());
	zassert_equal(srv.gets, 0, "an update that couldn't be continued isn't begun");
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_STORAGE);
	zassert_ok(checkin(), "the device goes on without it");

	free_storage();
	k_sleep(K_SECONDS(2 * HOLD + 1));
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(next, sizeof(next), 5);
}

static int full_at;

static void fill_at(void)
{
	if (srv.gets == full_at) {
		fill_storage();
	}
}

/* From whichever piece on nothing can be stored, the device never gets stuck, and the update is through once there's room again. */
ZTEST(ota, test_storage_that_fills_up)
{
	if (IS_ENABLED(CONFIG_FLASH_SIMULATOR_SIMULATE_TIMING)) {
		ztest_test_skip();
	}
	for (full_at = 1; full_at <= GETS_NEXT; full_at += 7) {
		fake_server_reset();
		device_reset(base, sizeof(base));
		offer(next, sizeof(next), 5);
		srv.on_get = fill_at;
		(void)checkin();
		srv.on_get = NULL;
		device_restart();
		(void)checkin();
		device_restart();
		free_storage();
		for (int tries = 0; !in_slot(SLOT0, 0, next, sizeof(next)) || update_state() != TRACEGALE_UPDATE_NONE; tries++) {
			zassert_true(tries < 6, "full from piece %d: no update gets through, state %d", full_at, update_state());
			(void)checkin();
			if (update_state() == TRACEGALE_UPDATE_RESTART_PENDING) {
				device_restart();
			} else {
				k_sleep(K_SECONDS(4 * HOLD + 1));
			}
		}
	}
}

/* The same numbers at every run, so that a round that fails can be looked at again. */
static uint32_t dice(uint32_t sides)
{
	static uint32_t x = 2463534242U;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return x % sides;
}

struct stored {
	uint8_t bytes[96];
	size_t len;
};

static int read_stored(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg, void *param)
{
	struct stored *out = param;

	if ((key == NULL || key[0] == '\0') && len <= sizeof(out->bytes) && read_cb(cb_arg, out->bytes, len) == (ssize_t)len) {
		out->len = len;
	}
	return 0;
}

/* Changes a stored record as a fault may: a bit turned over, bytes that mean nothing, or a wrong length. */
static void damage(const char *name)
{
	struct stored value = {.len = 0};

	zassert_ok(settings_load_subtree_direct(name, read_stored, &value));
	if (value.len > 0 && dice(3) > 0) {
		value.bytes[dice(value.len)] ^= BIT(dice(8));
	} else {
		value.len = dice(4) > 0 && value.len > 0 ? value.len : 1 + dice(sizeof(value.bytes));
		for (size_t i = 0; i < value.len; i++) {
			value.bytes[i] = dice(256);
		}
	}
	zassert_ok(settings_save_one(name, value.bytes, value.len));
}

/* A value that stopped the device at every start would be the end of it. So whatever its records of updates say, it starts, and a new
 * image gets through: at worst after the longest wait that follows failed updates, a day.
 */
ZTEST(ota, test_damaged_records)
{
	static const char *const names[] = {"tracegale/ota",      "tracegale/ota_wait",   "tracegale/ota_erased",
					    "tracegale/ota_head", "tracegale/ota_known0", "tracegale/ota_known1"};

	for (uint32_t round = 0; round < 300; round++) {
		int tries = 0;

		fake_server_reset();
		device_reset(base, sizeof(base));
		/* Nothing under way, a download that was cut off, or one that waits for its restart. */
		offer(next, sizeof(next), 5);
		if (round % 3 == 1) {
			srv.drop_get_at = 1 + dice(GETS_NEXT);
		}
		if (round % 3 != 0) {
			(void)checkin();
		}
		if (dice(4) == 0 && swaps()) {
			/* Or an image on trial, whose record is about to be damaged. */
			device_restart();
		}
		for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
			if (dice(3) == 0) {
				damage(names[i]);
			}
		}
		device_restart();
		srv.drop_get_at = 0;
		offer(other, sizeof(other), 6);
		while (!in_slot(SLOT0, 0, other, sizeof(other))) {
			zassert_true(++tries <= 8, "round %u: no update gets through", round);
			(void)checkin();
			if (update_state() == TRACEGALE_UPDATE_RESTART_PENDING) {
				device_restart();
			} else if (tries > 2) {
				k_sleep(K_HOURS(25));
			}
		}
		zassert_ok(checkin(), "round %u", round);
		zassert_equal(update_result(), TRACEGALE_UPDATE_INSTALLED, "round %u", round);
	}
}

#if defined(CONFIG_TRACEGALE_OTA_ENCRYPTED)

static uint8_t secret[LEN_NEXT];
static uint8_t secret_plain[LEN_NEXT];
static uint8_t secret2[LEN_OTHER];

/* Installs an encrypted image on a device that runs one that isn't. */
static void install_secret(void)
{
	make_encrypted(secret, sizeof(secret), 3, 6);
	make_encrypted(secret2, sizeof(secret2), 4, 7);
	memcpy(secret_plain, secret, sizeof(secret));
	decrypt(secret_plain);
	zassert_true(memcmp(secret_plain, secret, sizeof(secret)) != 0);
	offer(secret, sizeof(secret), 5);
	zassert_ok(checkin());
	zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
	device_restart();
	expect_installed(secret_plain, sizeof(secret_plain), 5);
}

ZTEST(ota, test_encrypted_image)
{
	int gets;

	install_secret();
	/* It runs already, though its bytes in the first slot aren't the ones offered. */
	gets = srv.gets;
	zassert_ok(checkin());
	zassert_equal(srv.gets, gets, "the running image isn't downloaded again");
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);

	/* Then another encrypted one, and back to one that isn't. */
	offer(secret2, sizeof(secret2), 6);
	zassert_ok(checkin());
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_TESTING);
	zassert_ok(checkin());
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);
	make_image(other, sizeof(other), 4, 3);
	offer(other, sizeof(other), 7);
	zassert_ok(checkin());
	device_restart();
	expect_installed(other, sizeof(other), 7);
}

ZTEST(ota, test_encrypted_image_that_fails)
{
	int gets;

	install_secret();
	/* Twice, so that a note about each failed image has been made over the other's, never over the running one's. */
	for (int i = 0; i < 2; i++) {
		offer(secret2, sizeof(secret2), 6 + i);
		zassert_ok(checkin());
		zassert_equal(update_state(), TRACEGALE_UPDATE_RESTART_PENDING);
		bootloader_refuses = true;
		device_restart();
		zassert_true(in_slot(SLOT0, 0, secret_plain, sizeof(secret_plain)));
		zassert_ok(checkin());
		zassert_equal(last_outcome(), TRACEGALE_UPDATE_NOT_STARTED);
		k_sleep(K_SECONDS(2 * HOLD + 1));
	}
	gets = srv.gets;
	offer(secret, sizeof(secret), 8);
	zassert_ok(checkin());
	zassert_equal(srv.gets, gets, "the image that kept running is still recognised");
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_INSTALLED);
}

ZTEST(ota, test_encrypted_image_reverted)
{
	if (!swaps()) {
		ztest_test_skip();
	}
	install_secret();
	offer(secret2, sizeof(secret2), 6);
	zassert_ok(checkin());
	device_restart();
	zassert_equal(update_state(), TRACEGALE_UPDATE_TESTING);
	device_restart();
	zassert_true(in_slot(SLOT0, 0, secret_plain, sizeof(secret_plain)));
	zassert_ok(checkin());
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_REVERTED);
}

ZTEST(ota, test_encrypted_image_with_a_damaged_header)
{
	/* Lengths that don't fit the file end the update. They must not be followed out of the slot. */
	install_secret();
	sys_put_le32(0xfffffff0U, &secret2[12]);
	offer(secret2, sizeof(secret2), 6);
	zassert_ok(checkin());
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_STORAGE);
	zassert_equal(update_state(), TRACEGALE_UPDATE_NONE);
}

#else

ZTEST(ota, test_encrypted_image_without_the_option)
{
	static uint8_t secret[LEN_NEXT];

	make_encrypted(secret, sizeof(secret), 3, 6);
	offer(secret, sizeof(secret), 5);
	zassert_ok(checkin());
	zassert_equal(srv.gets, 1, "its first piece says it's encrypted");
	zassert_equal(last_outcome(), TRACEGALE_UPDATE_NOT_AN_IMAGE);
	zassert_true(blank_from(SLOT1, 0));
}

#endif

ZTEST_SUITE(ota, NULL, setup, before, NULL, NULL);
