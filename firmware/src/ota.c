/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Over-the-air updates, using "Server to device: firmware images" in docs/protocol/README.md.
 *
 * Tracegale only moves bytes. It downloads an image into MCUboot's second slot and asks MCUboot to try it. Whether the
 * image runs is decided by MCUboot's signature check alone, with a key the server never has, so nothing here is a
 * security check of the image (threat T1). What this file does guard is the device: against a download that's damaged,
 * against an older image offered again, and against a server that makes it erase its flash again and again.
 *
 * The position of a download is found from flash, so a download continues after a dropped connection, a restart or a
 * power loss. A small record in settings storage says which image the slot is for, and what became of it.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>

#include <tracegale/tracegale.h>

#include "build_id.h"
#include "compat.h"
#include "core.h"
#include "ota.h"
#include "service.h"
#include "sha256.h"
#include "wire.h"

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

/* The slot the running image is in, and the slot an update is downloaded into. */
#define SLOT_RUNNING TG_PARTITION_ID(slot0_partition)
#define SLOT_UPDATE TG_PARTITION_ID(slot1_partition)

/* What ends an update is sent as it is, so the public values and the protocol's must be the same. */
BUILD_ASSERT((int)TRACEGALE_UPDATE_INSTALLED == (int)TG_WIRE_OUTCOME_INSTALLED);
BUILD_ASSERT((int)TRACEGALE_UPDATE_NOT_STARTED == (int)TG_WIRE_OUTCOME_NOT_STARTED);
BUILD_ASSERT((int)TRACEGALE_UPDATE_REVERTED == (int)TG_WIRE_OUTCOME_REVERTED);
BUILD_ASSERT((int)TRACEGALE_UPDATE_DAMAGED == (int)TG_WIRE_OUTCOME_DAMAGED);
BUILD_ASSERT((int)TRACEGALE_UPDATE_TOO_LARGE == (int)TG_WIRE_OUTCOME_TOO_LARGE);
BUILD_ASSERT((int)TRACEGALE_UPDATE_NOT_AN_IMAGE == (int)TG_WIRE_OUTCOME_NOT_AN_IMAGE);
BUILD_ASSERT((int)TRACEGALE_UPDATE_DOWNGRADE == (int)TG_WIRE_OUTCOME_DOWNGRADE);
BUILD_ASSERT((int)TRACEGALE_UPDATE_STORAGE == (int)TG_WIRE_OUTCOME_STORAGE);
BUILD_ASSERT((int)TRACEGALE_UPDATE_UNSUPPORTED_KIND == (int)TG_WIRE_OUTCOME_UNSUPPORTED_KIND);

#define STATE_NAME "tracegale/ota"
#define STATE_VERSION 1
/* Values kept beside the record, each written by itself: how long the wait after a failure has lasted so far, how far the
 * slot has been erased for this download, and a hash of the first piece written. Each name must not be the record's name
 * followed by "/", since loading the record loads that subtree.
 */
#define WAIT_NAME "tracegale/ota_wait"
#define ERASED_NAME "tracegale/ota_erased"
#define HEAD_NAME "tracegale/ota_head"
/* How to recognise an encrypted image once MCUboot has decrypted it: the running one, and the one being installed. */
#define KNOWN_NAME_0 "tracegale/ota_known0"
#define KNOWN_NAME_1 "tracegale/ota_known1"
/* The most an IMG_DATA adds around its data, from "Cost per message" in docs/protocol/README.md. */
#define DATA_OVERHEAD 25
/* MCUboot's image header: a magic number first, and the version at byte 20. */
#define HEADER_SIZE 32
#define HEADER_MAGIC 0x96f3b83dU
#define HEADER_VERSION 20
/* In the header: its own length, the firmware's length, and flags that say the firmware is encrypted, with AES-128 or 256. */
#define HEADER_LEN 8
#define HEADER_IMAGE_LEN 12
#define HEADER_FLAGS 16
#define HEADER_ENCRYPTED 0x0cU
/* Erased at the end of the slot before MCUboot is asked to try an image: where its request is written. The rest of what it
 * keeps there, MCUboot erases itself before it swaps.
 */
#define TRAILER_SIZE 4096
/* Give up on a server that keeps sending no usable bytes. */
#define MAX_STALLS 3

/*
 * Some networks never deliver a reply above a few kilobytes: the first part arrives, then nothing. When a piece larger than
 * this never comes, pieces are no larger than this, the default message size, from then on until a restart, and the
 * check-in reconnects once to go on (tg_ota_fell_back()). Other networks keep the full size.
 */
#define SMALL_MESSAGE 1024
/* Only while no full-size piece has come whole since the restart: one connection lost in the middle of a download that
 * was going well is no reason to slow the rest down.
 */

#if defined(CONFIG_ZTEST)
/* Tests lower it to fit their small messages. */
static size_t small_message = SMALL_MESSAGE;
#else
#define small_message SMALL_MESSAGE
#endif

static bool small_pieces;
static bool fell_back;
/* A full-size piece came whole since the restart, so the network carries them, and a failure later is something else. */
static bool large_ok;
/* The longest wait after failed updates, however many there were. */
#define HOLD_MAX_S 86400U
/* How often the time waited is saved, and what a restart during the wait counts as, since the time since the last save
 * is lost with RAM. A twelfth of the wait, so a wait survives about twelve restarts at most, between 10 s and 5 minutes.
 */
#define WAIT_SAVE_S CLAMP(CONFIG_TRACEGALE_OTA_HOLD_S / 12, 10, 300)
/* How often an application that put off the restart to revert is asked again. */
#define REVERT_AGAIN_S 60
/* Hashing and erasing give lower-priority threads a turn this often, so a long one doesn't hold up the application. */
#define GIVE_WAY_BYTES 4096

enum phase {
	PHASE_NONE = TRACEGALE_UPDATE_NONE,
	/* The second slot was erased for the image in this record, and holds some or all of it. */
	PHASE_DOWNLOADING = TRACEGALE_UPDATE_DOWNLOADING,
	/* MCUboot was asked to try the image at the next restart. */
	PHASE_INSTALLING = TRACEGALE_UPDATE_RESTART_PENDING,
	/* The image is running, and MCUboot brings the previous one back at the next restart unless it's confirmed. */
	PHASE_TESTING = TRACEGALE_UPDATE_TESTING,
	/* The outcome is known, and the server hasn't been told yet. */
	PHASE_RESULT = TRACEGALE_UPDATE_REPORTING,
};

/* What's kept in settings storage. After the result was sent, the rest stays, so the same bad image isn't tried forever. */
struct ota_state {
	uint8_t version;
	uint8_t phase;
	/* How the image in this record ended, as sent in IMG_RESULT. */
	uint8_t outcome;
	/* Failed attempts at the image in this record. */
	uint8_t failures;
	/* Failed updates in a row, of any image. */
	uint8_t streak;
	uint8_t reserved[3];
	uint32_t image_ref;
	uint32_t total_len;
	uint8_t sha256[TG_SHA256_SIZE];
};

BUILD_ASSERT(sizeof(struct ota_state) == 48, "the stored record must not change size");

struct offer {
	uint32_t image_ref;
	uint32_t total_len;
	uint32_t kind;
	uint8_t sha256[TG_SHA256_SIZE];
};

/* The first piece written, so that a download continues only on a slot nothing else has written since. */
struct ota_head {
	uint32_t len;
	uint8_t sha256[8];
};

static struct ota_state st;
/* How much of the image is in the slot. Known after this boot erased the slot or looked at it. */
static uint32_t offset;
static bool offset_known;
/* The slot is erased from its start up to here for this download, and only this download has written to it. */
static uint32_t erased_to;
static struct ota_head head;
static atomic_t paused;
/* Held while the slot is written or erased, and while the record changes with it, so tracegale_update_pause() and
 * tracegale_update_abandon() can wait until no write is in flight.
 */
static K_MUTEX_DEFINE(slot_lock);
/* The wait after a failed update: seconds already waited before hold_from, and the uptime it has counted on from. */
static K_MUTEX_DEFINE(wait_lock);
static uint32_t waited_before;
static int64_t hold_from;
/* The trial of a new image has begun counting. */
static bool trial_started;
/* For the progress line: the tenth of the image last logged. */
static uint32_t tenth_logged;
/* Least free stack seen on the thread that ran the download, or UINT32_MAX. */
static uint32_t stack_least = UINT32_MAX;

/*
 * Gives the log's thread a moment to write what's waiting, before a restart. Not LOG_PANIC(), which has backends write at
 * once and wait for the hardware: on a USB console that nobody has open, that wait may never end.
 */
static void flush_logs(void)
{
#if defined(CONFIG_LOG_MODE_DEFERRED) && defined(CONFIG_LOG_PROCESS_THREAD)
	for (int i = 0; i < 50 && log_buffered_cnt() > 0; i++) {
		k_sleep(K_MSEC(10));
	}
	/* The last line may still be on its way out. */
	k_sleep(K_MSEC(20));
#endif
}

__weak void tracegale_update_restart(enum tracegale_restart_reason reason)
{
	ARG_UNUSED(reason);
	flush_logs();
	sys_reboot(SYS_REBOOT_WARM);
}

__weak void tracegale_update_progress(uint32_t offset_now, uint32_t total)
{
	ARG_UNUSED(offset_now);
	ARG_UNUSED(total);
}

void tracegale_update_pause(bool pause)
{
	atomic_set(&paused, pause ? 1 : 0);
	if (pause && !k_is_in_isr() && !k_is_pre_kernel()) {
		/* A write that was already under way finishes before this returns, and no other starts. */
		k_mutex_lock(&slot_lock, K_FOREVER);
		k_mutex_unlock(&slot_lock);
	}
	if (!pause && st.phase == PHASE_DOWNLOADING) {
		/* Continues at once, on a link that is up. */
		tg_core_wake();
	}
}

static int save(void)
{
	int rc = settings_save_one(STATE_NAME, &st, sizeof(st));

	if (rc != 0) {
		LOG_ERR("Can't store the update's state: %d", rc);
	}
	return rc;
}

static int save_erased(void)
{
	return settings_save_one(ERASED_NAME, &erased_to, sizeof(erased_to));
}

static int save_head(void)
{
	return settings_save_one(HEAD_NAME, &head, sizeof(head));
}

/* Lets threads of lower priority run. Never on the system work queue, which is cooperative and mustn't sleep. */
static void give_way(void)
{
	if (!k_is_pre_kernel() && !k_is_in_isr()) {
		k_sleep(K_TICKS(1));
	}
}

#if CONFIG_TRACEGALE_OTA_HOLD_S > 0
/* Seconds the current wait has lasted, across restarts. Caller holds wait_lock. */
static uint32_t waited_s(void)
{
	int64_t now = (k_uptime_get() - hold_from) / MSEC_PER_SEC;

	return (uint32_t)MIN((int64_t)waited_before + MAX(now, 0), (int64_t)UINT32_MAX);
}

/* How long the wait lasts after this many failures in a row. */
static uint32_t hold_length(void)
{
	uint32_t hold = CONFIG_TRACEGALE_OTA_HOLD_S;

	for (uint8_t i = 1; i < st.streak && hold < HOLD_MAX_S; i++) {
		hold *= 2;
	}
	return MIN(hold, HOLD_MAX_S);
}

static void wait_save(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(wait_work, wait_save);

/* Saves how long the wait has lasted, now and then, so that restarts don't start it over. */
static void wait_save(struct k_work *work)
{
	uint32_t waited;

	ARG_UNUSED(work);
	k_mutex_lock(&wait_lock, K_FOREVER);
	waited = waited_s();
	if (st.streak > 0) {
		(void)settings_save_one(WAIT_NAME, &waited, sizeof(waited));
	}
	k_mutex_unlock(&wait_lock);
	if (st.streak > 0 && waited < hold_length()) {
		(void)k_work_reschedule(&wait_work, K_SECONDS(WAIT_SAVE_S));
	}
}
#endif

/* A wait starts now, from nothing. @param store whether to store it, which a failing flash may not allow. */
static void wait_start(bool store)
{
	k_mutex_lock(&wait_lock, K_FOREVER);
	waited_before = 0;
	hold_from = k_uptime_get();
	if (store) {
		uint32_t zero = 0;

		(void)settings_save_one(WAIT_NAME, &zero, sizeof(zero));
	}
	k_mutex_unlock(&wait_lock);
#if CONFIG_TRACEGALE_OTA_HOLD_S > 0
	(void)k_work_reschedule(&wait_work, K_SECONDS(WAIT_SAVE_S));
#endif
}

/* Records how an update ended. It's sent to the server by send_result(). */
static void conclude(uint8_t outcome)
{
	st.phase = PHASE_RESULT;
	st.outcome = outcome;
	if (outcome == TRACEGALE_UPDATE_INSTALLED) {
		st.failures = 0;
		st.streak = 0;
	} else {
		if (outcome == TRACEGALE_UPDATE_NOT_AN_IMAGE || outcome == TRACEGALE_UPDATE_DOWNGRADE) {
			/* Trying this image again can't end differently. */
			st.failures = UINT8_MAX;
		} else if (st.failures < UINT8_MAX) {
			st.failures++;
		}
		if (st.streak < UINT8_MAX) {
			st.streak++;
		}
	}
	offset_known = false;
	(void)save();
	if (outcome != TRACEGALE_UPDATE_INSTALLED) {
		wait_start(true);
	}
}

/*
 * After failed updates, a new one waits: by default an hour after the first failure, and twice as long after each
 * further one. The time is the device's running time since the failure, added up across restarts, since a device
 * without a clock can't tell how long it was off. It's saved now and then, and a restart counts as the time between two
 * saves, so a device that restarts often still gets through. This bounds how often a server, even a breached one, can
 * make a device erase its flash and restart.
 */
static bool held(void)
{
#if CONFIG_TRACEGALE_OTA_HOLD_S > 0
	bool waiting;

	if (st.streak == 0) {
		return false;
	}
	k_mutex_lock(&wait_lock, K_FOREVER);
	waiting = waited_s() < hold_length();
	k_mutex_unlock(&wait_lock);
	return waiting;
#else
	return false;
#endif
}

static int hash_area(const struct flash_area *fa, size_t start, size_t len, uint8_t *scratch, size_t cap,
		     uint8_t digest[TG_SHA256_SIZE])
{
	struct tg_sha256 ctx;

	tg_sha256_init(&ctx);
	for (size_t done = 0, since = 0; done < len;) {
		size_t n = MIN(cap, len - done);

		if (flash_area_read(fa, start + done, scratch, n) != 0) {
			return -TRACEGALE_ERR_STORAGE;
		}
		tg_sha256_update(&ctx, scratch, n);
		done += n;
		since += n;
		if (since >= GIVE_WAY_BYTES) {
			/* A whole image takes a while, at boot too, while the application starts. */
			give_way();
			since = 0;
		}
	}
	tg_sha256_final(&ctx, digest);
	return 0;
}

static bool header_encrypted(const uint8_t *header)
{
	return sys_get_le32(header) == HEADER_MAGIC && (sys_get_le32(&header[HEADER_FLAGS]) & HEADER_ENCRYPTED) != 0U;
}

struct value {
	void *out;
	size_t len;
	bool found;
};

static int value_read(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg, void *param)
{
	struct value *v = param;

	if (key == NULL && len == v->len && read_cb(cb_arg, v->out, v->len) == (ssize_t)v->len) {
		v->found = true;
	}
	return 0;
}

/* Reads one value of this size. @return true if it was there. */
static bool value_load(const char *name, void *out, size_t len)
{
	struct value v = {.out = out, .len = len};

	(void)settings_load_subtree_direct(name, value_read, &v);
	return v.found;
}

#if defined(CONFIG_TRACEGALE_OTA_ENCRYPTED)
/*
 * MCUboot decrypts an image as it copies it to the first slot, so what runs isn't the bytes that were downloaded. It
 * copies the header and the records after the firmware unchanged, though, and those hold the SHA-256 of the decrypted
 * image and its signature. A hash of the two is noted when an image is about to be installed, beside the SHA-256 of the
 * file it came from, which is what the server offers.
 */
struct ota_known {
	uint32_t total_len;
	uint8_t sha256[TG_SHA256_SIZE];
	uint8_t marks[TG_SHA256_SIZE];
};

static const char *const known_names[] = {KNOWN_NAME_0, KNOWN_NAME_1};

/* Hashes what MCUboot copies unchanged of an encrypted image of this size. @return 0, or a negative tracegale_error. */
static int hash_marks(const struct flash_area *fa, size_t start, size_t total_len, uint8_t digest[TG_SHA256_SIZE])
{
	uint8_t chunk[HEADER_SIZE];
	struct tg_sha256 ctx;
	uint32_t header_len;
	uint32_t image_len;

	if (total_len < HEADER_SIZE || total_len > fa->fa_size - start ||
	    flash_area_read(fa, start, chunk, sizeof(chunk)) != 0) {
		return -TRACEGALE_ERR_STORAGE;
	}
	header_len = sys_get_le16(&chunk[HEADER_LEN]);
	image_len = sys_get_le32(&chunk[HEADER_IMAGE_LEN]);
	if (!header_encrypted(chunk) || header_len < HEADER_SIZE || header_len >= total_len ||
	    image_len >= total_len - header_len) {
		return -TRACEGALE_ERR_STORAGE;
	}
	tg_sha256_init(&ctx);
	tg_sha256_update(&ctx, chunk, sizeof(chunk));
	for (size_t at = header_len + image_len; at < total_len;) {
		size_t n = MIN(sizeof(chunk), total_len - at);

		if (flash_area_read(fa, start + at, chunk, n) != 0) {
			return -TRACEGALE_ERR_STORAGE;
		}
		tg_sha256_update(&ctx, chunk, n);
		at += n;
	}
	tg_sha256_final(&ctx, digest);
	return 0;
}

/* @return true if this note is about the image that's running. */
static bool known_runs(const struct flash_area *running, const struct ota_known *known)
{
	uint8_t marks[TG_SHA256_SIZE];

	return hash_marks(running, 0, known->total_len, marks) == 0 && memcmp(marks, known->marks, sizeof(marks)) == 0;
}

/* Notes how to recognise the image in the second slot once it runs. The note about the running image stays, so that it's
 * still recognised if the new one fails.
 */
static int known_save(const struct flash_area *slot, size_t start)
{
	const struct flash_area *running;
	struct ota_known known;
	size_t at = 0;

	if (flash_area_open(SLOT_RUNNING, &running) != 0) {
		return -TRACEGALE_ERR_STORAGE;
	}
	if (value_load(known_names[0], &known, sizeof(known)) && known_runs(running, &known)) {
		at = 1;
	}
	flash_area_close(running);
	known.total_len = st.total_len;
	memcpy(known.sha256, st.sha256, sizeof(known.sha256));
	if (hash_marks(slot, start, st.total_len, known.marks) != 0) {
		return -TRACEGALE_ERR_STORAGE;
	}
	return settings_save_one(known_names[at], &known, sizeof(known)) == 0 ? 0 : -TRACEGALE_ERR_STORAGE;
}

/* @return true if the running image came from the encrypted file with this size and SHA-256. */
static bool running_is_known(const struct flash_area *running, const uint8_t sha256[TG_SHA256_SIZE], size_t len)
{
	for (size_t i = 0; i < ARRAY_SIZE(known_names); i++) {
		struct ota_known known;

		if (value_load(known_names[i], &known, sizeof(known)) && known.total_len == len &&
		    memcmp(known.sha256, sha256, sizeof(known.sha256)) == 0) {
			return known_runs(running, &known);
		}
	}
	return false;
}
#endif /* CONFIG_TRACEGALE_OTA_ENCRYPTED */

/* @return true if the running image is the one with this size and SHA-256. */
static bool running_is(const uint8_t sha256[TG_SHA256_SIZE], size_t len, uint8_t *scratch, size_t cap)
{
	uint8_t digest[TG_SHA256_SIZE];
	const struct flash_area *fa;
	bool same = false;

	if (flash_area_open(SLOT_RUNNING, &fa) != 0) {
		return false;
	}
#if defined(CONFIG_TRACEGALE_OTA_ENCRYPTED)
	uint8_t header[HEADER_SIZE];

	if (flash_area_read(fa, 0, header, sizeof(header)) == 0 && header_encrypted(header)) {
		same = running_is_known(fa, sha256, len);
		flash_area_close(fa);
		return same;
	}
#endif
	if (len >= HEADER_SIZE && len <= fa->fa_size && hash_area(fa, 0, len, scratch, cap, digest) == 0) {
		same = memcmp(digest, sha256, sizeof(digest)) == 0;
	}
	flash_area_close(fa);
	return same;
}

/* Where an image starts in the second slot. One of MCUboot's modes keeps the slot's first sector free. */
static size_t slot_start(void)
{
#if defined(CONFIG_MCUBOOT_BOOTLOADER_MODE_SWAP_USING_OFFSET)
	return boot_get_image_start_offset(SLOT_UPDATE);
#else
	return 0;
#endif
}

/* Erases every flash page that has a part in this range of the slot. */
static int erase_pages(const struct flash_area *fa, size_t from, size_t to)
{
	const struct device *dev = flash_area_get_device(fa);

	while (from < to) {
		struct flash_pages_info page;
		int rc = flash_get_page_info_by_offs(dev, fa->fa_off + from, &page);

		if (rc != 0 || page.start_offset < fa->fa_off || page.size == 0) {
			return -TRACEGALE_ERR_STORAGE;
		}
		size_t begin = page.start_offset - fa->fa_off;
		size_t len = MIN(page.size, fa->fa_size - begin);

		if (flash_area_flatten(fa, begin, len) != 0) {
			return -TRACEGALE_ERR_STORAGE;
		}
		from = begin + len;
		if (from < to) {
			/* The CPU may stop during each page's erase. Between pages, the application gets a turn. */
			give_way();
		}
	}
	return 0;
}

/* The page boundary at or after this offset in the slot. */
static size_t page_end(const struct flash_area *fa, size_t at)
{
	struct flash_pages_info page;

	if (at >= fa->fa_size ||
	    flash_get_page_info_by_offs(flash_area_get_device(fa), fa->fa_off + at, &page) != 0 ||
	    page.start_offset < fa->fa_off) {
		return fa->fa_size;
	}
	return MIN(page.start_offset - fa->fa_off + page.size, fa->fa_size);
}

/* Erases more of the slot, so that it's erased at least up to this offset. Caller holds slot_lock. */
static int erase_ahead(const struct flash_area *fa, size_t to)
{
	size_t step = CONFIG_TRACEGALE_OTA_ERASE_STEP > 0 ? CONFIG_TRACEGALE_OTA_ERASE_STEP : fa->fa_size;
	size_t end;

	if (to <= erased_to) {
		return 0;
	}
	end = MIN(MAX(to, (size_t)erased_to + step), fa->fa_size);
	end = page_end(fa, end - 1);
	if (erase_pages(fa, erased_to, end) != 0) {
		return -TRACEGALE_ERR_STORAGE;
	}
	/* Stored before anything is written past the old end, so that after a power loss the search for where the
	 * download stopped begins in erased flash.
	 */
	erased_to = end;
	return save_erased() == 0 ? 0 : -TRACEGALE_ERR_STORAGE;
}

/*
 * Erases the end of the slot, where MCUboot's request goes. Not what lies between the image and there: nothing reads it, and
 * on a chip whose CPU stops during an erase, hundreds of pages in a row hold up the application, and the kernel's time with
 * it, for long enough to miss a watchdog (found on an i.MX RT1062, 2026-12-16). Caller holds slot_lock.
 */
static int erase_trailer(const struct flash_area *fa)
{
	size_t from = fa->fa_size > TRAILER_SIZE ? fa->fa_size - TRAILER_SIZE : 0;

	/* Up to erased_to it's erased already, and may hold the image's end. */
	return erase_pages(fa, MAX(from, (size_t)erased_to), fa->fa_size);
}

static int is_blank(const struct flash_area *fa, size_t from, size_t to, uint8_t *scratch, size_t cap, bool *blank)
{
	uint8_t erased = flash_area_erased_val(fa);

	*blank = true;
	while (from < to) {
		size_t n = MIN(cap, to - from);

		if (flash_area_read(fa, from, scratch, n) != 0) {
			return -TRACEGALE_ERR_STORAGE;
		}
		for (size_t i = 0; i < n; i++) {
			if (scratch[i] != erased) {
				*blank = false;
				return 0;
			}
		}
		from += n;
	}
	return 0;
}

/*
 * Finds how much of the image is in the slot, after a restart. The slot was erased before the download began, so
 * everything after the last page with data in it is still blank. That last page may hold a write that a power loss cut
 * short, so it's erased and downloaded again, along with what a single write after it could have touched.
 */
static int find_offset(const struct flash_area *fa, size_t start, uint8_t *scratch, size_t cap)
{
	const struct device *dev = flash_area_get_device(fa);
	size_t end = start + st.total_len;
	/* Past what was erased for this download, the slot holds whatever was there before. */
	size_t pos = MIN(end, erased_to);

	offset = 0;
	while (pos > 0) {
		struct flash_pages_info page;
		bool blank;
		int rc = flash_get_page_info_by_offs(dev, fa->fa_off + pos - 1, &page);

		if (rc != 0 || page.start_offset < fa->fa_off || page.size == 0) {
			return -TRACEGALE_ERR_STORAGE;
		}
		size_t begin = page.start_offset - fa->fa_off;

		rc = is_blank(fa, begin, MIN(begin + page.size, fa->fa_size), scratch, cap, &blank);
		if (rc != 0) {
			return rc;
		}
		if (!blank) {
			rc = erase_pages(fa, begin, MIN(begin + page.size + cap, fa->fa_size));
			if (rc != 0) {
				return rc;
			}
			offset = begin > start ? begin - start : 0;
			break;
		}
		pos = begin;
	}
	offset_known = true;
	return 0;
}

/*
 * Whether the slot still starts with what this download wrote there. Another updater, such as MCUmgr, writes the same
 * slot, and a download mustn't continue on top of its image.
 */
static bool head_intact(const struct flash_area *fa, size_t start, uint8_t *scratch, size_t cap)
{
	uint8_t digest[TG_SHA256_SIZE];

	if (head.len == 0 || offset == 0) {
		/* Not known, or nothing of the slot is kept anyway. */
		return true;
	}
	if (offset < head.len || hash_area(fa, start, head.len, scratch, cap, digest) != 0) {
		return false;
	}
	return memcmp(digest, head.sha256, sizeof(head.sha256)) == 0;
}

/* Sends one message and reads the reply. Bad data can only fail this attempt. */
static int exchange(const struct tg_transport *transport, uint8_t *buf, size_t cap, size_t len, uint32_t id,
		    struct tg_message *reply, int *detail)
{
	size_t reply_len = 0;
	uint32_t code = 0;
	int rc = transport->exchange(buf, len, buf, cap, &reply_len, detail);

	if (rc != 0) {
		return rc;
	}
	if (tg_read_message(buf, reply_len, reply) != 0 || reply->id != id) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	if (reply->type == TG_ERROR) {
		(void)tg_read_uint(reply, 0, &code);
		*detail = code;
		return -TRACEGALE_ERR_SERVER;
	}
	return 0;
}

/* @return true for a refusal that isn't worth failing the check-in for, because asking again soon can't help. */
static bool refused_for_good(int rc, int detail)
{
	return rc == -TRACEGALE_ERR_SERVER && detail != TG_WIRE_ERR_RATE_LIMITED && detail != TG_WIRE_ERR_SERVER_BUSY;
}

static int send_outcome(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t id, uint32_t image_ref,
			uint8_t outcome, int *detail)
{
	struct tg_message reply;
	struct tg_writer w;
	int rc;

	tg_write_begin(&w, buf, cap, TG_IMG_RESULT, id, 2);
	tg_write_uint(&w, 0, image_ref);
	tg_write_uint(&w, 1, outcome);
	if (w.overflow) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	LOG_INF("Update %u: reporting outcome %u, message %u", image_ref, outcome, id);
	rc = exchange(transport, buf, cap, w.len, id, &reply, detail);
	if (rc == 0 && reply.type != TG_ACK) {
		rc = -TRACEGALE_ERR_BAD_REPLY;
	}
	if (refused_for_good(rc, *detail)) {
		/* For example, the rollout was deleted, so nobody is waiting for this. */
		LOG_WRN("Server didn't take the update's outcome: error %d", *detail);
		rc = 0;
	}
	return rc;
}

/* Sends the recorded outcome, and marks it sent. */
static int send_result(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t id, int *detail)
{
	int rc = send_outcome(transport, buf, cap, id, st.image_ref, st.outcome, detail);

	if (rc == 0) {
		st.phase = PHASE_NONE;
		(void)save();
	}
	return rc;
}

static int check(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t id, struct offer *offer,
		 bool *offered, int *detail)
{
	const uint8_t *build_id;
	size_t build_id_len = tg_build_id(&build_id);
	const uint8_t *sha256;
	size_t sha256_len;
	struct tg_message reply;
	struct tg_writer w;
	int rc;

	*offered = false;
	tg_write_begin(&w, buf, cap, TG_IMG_CHECK, id, 3);
	tg_write_text(&w, 0, tg_core_fw_version());
	tg_write_bytes(&w, 1, build_id, build_id_len);
	tg_write_text(&w, 2, CONFIG_TRACEGALE_HARDWARE);
	if (w.overflow) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	LOG_DBG("Asking for an update, message %u", id);
	rc = exchange(transport, buf, cap, w.len, id, &reply, detail);
	if (rc != 0 || reply.type == TG_ACK) {
		return rc;
	}
	if (reply.type != TG_IMG_OFFER || !tg_read_uint(&reply, 0, &offer->image_ref) ||
	    !tg_read_uint(&reply, 2, &offer->kind)) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	*offered = true;
	if (offer->kind != 0) {
		/* A kind this firmware doesn't know may have other fields. */
		return 0;
	}
	if (!tg_read_uint(&reply, 1, &offer->total_len) || !tg_read_bytes(&reply, 5, &sha256, &sha256_len) ||
	    sha256_len != sizeof(offer->sha256)) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	memcpy(offer->sha256, sha256, sizeof(offer->sha256));
	return 0;
}

#if !defined(CONFIG_TRACEGALE_OTA_DOWNGRADE)
/* Compares two MCUboot image versions: major, minor, revision, build. */
static int version_compare(const uint8_t *a, const uint8_t *b)
{
	uint32_t parts_a[] = {a[0], a[1], sys_get_le16(&a[2]), sys_get_le32(&a[4])};
	uint32_t parts_b[] = {b[0], b[1], sys_get_le16(&b[2]), sys_get_le32(&b[4])};

	for (size_t i = 0; i < ARRAY_SIZE(parts_a); i++) {
		if (parts_a[i] != parts_b[i]) {
			return parts_a[i] < parts_b[i] ? -1 : 1;
		}
	}
	return 0;
}
#endif

/* Looks at the start of a new image before any of it is written. @return 0, or the outcome that ends this update. */
static uint8_t header_check(const uint8_t *header, const struct flash_area *running)
{
	if (sys_get_le32(header) != HEADER_MAGIC) {
		return TRACEGALE_UPDATE_NOT_AN_IMAGE;
	}
	if (!IS_ENABLED(CONFIG_TRACEGALE_OTA_ENCRYPTED) && header_encrypted(header)) {
		LOG_ERR("Encrypted image: needs CONFIG_TRACEGALE_OTA_ENCRYPTED");
		return TRACEGALE_UPDATE_NOT_AN_IMAGE;
	}
#if !defined(CONFIG_TRACEGALE_OTA_DOWNGRADE)
	uint8_t mine[HEADER_SIZE];

	/* An image this device can't compare with its own is refused, since it might be an older one. */
	if (flash_area_read(running, 0, mine, sizeof(mine)) != 0 || sys_get_le32(mine) != HEADER_MAGIC) {
		return TRACEGALE_UPDATE_STORAGE;
	}
	if (version_compare(&header[HEADER_VERSION], &mine[HEADER_VERSION]) < 0) {
		return TRACEGALE_UPDATE_DOWNGRADE;
	}
#else
	ARG_UNUSED(running);
#endif
	return 0;
}

/* Notes the least free stack on the thread that runs the download. */
static void note_stack(void)
{
#if defined(CONFIG_INIT_STACKS) && defined(CONFIG_THREAD_STACK_INFO)
	size_t unused = 0;

	if (k_thread_stack_space_get(k_current_get(), &unused) == 0 && unused < stack_least) {
		stack_least = unused;
	}
#endif
}

/* A line in the log at each tenth of the image, and the application's hook after each piece. */
static void progress(void)
{
	uint32_t tenth = (uint32_t)((uint64_t)offset * 10U / st.total_len);

	if (tenth != tenth_logged && offset < st.total_len) {
		tenth_logged = tenth;
		LOG_INF("Update %u: %u of %u bytes, %u%%", st.image_ref, offset, st.total_len, tenth * 10U);
	}
	LOG_DBG("Update %u: %u of %u bytes", st.image_ref, offset, st.total_len);
	tracegale_update_progress(offset, st.total_len);
}

/*
 * Writes the data of one IMG_DATA that starts where the slot's data ends, and moves the offset past it.
 *
 * @param data the reply's data, inside buf; the start of buf is free to stage the write.
 * @param used gets how many bytes were written: whole write blocks, or what was left of the image, or 0 when too little
 *        arrived to write.
 * @return 0 to go on, 1 to stop (paused, abandoned, or an outcome in *outcome that ends this update), or a negative
 *         tracegale_error.
 */
static int store_piece(const struct flash_area *slot, const struct flash_area *running, size_t start, size_t align,
		       uint8_t *buf, const uint8_t *data, size_t n, size_t *used, uint8_t *outcome)
{
	/* Flash is written in whole blocks, so a short reply's odd bytes are asked for again. */
	size_t usable = offset + n == st.total_len ? n : ROUND_DOWN(n, align);

	*used = 0;
	if (offset == 0 && usable < HEADER_SIZE) {
		usable = 0;
	}
	if (usable == 0) {
		return 0;
	}
	/* The data sits inside the reply. At the start of the buffer there's room to fill the last block. */
	memmove(buf, data, usable);
	if (offset == 0) {
		*outcome = header_check(buf, running);
		if (*outcome != 0) {
			return 1;
		}
	}
	size_t padded = ROUND_UP(usable, align);

	memset(&buf[usable], flash_area_erased_val(slot), padded - usable);
	k_mutex_lock(&slot_lock, K_FOREVER);
	if (atomic_get(&paused) != 0 || st.phase != PHASE_DOWNLOADING) {
		/* Paused or abandoned while this piece was on its way: nothing more is written. */
		k_mutex_unlock(&slot_lock);
		return 1;
	}
	if (erase_ahead(slot, start + offset + padded) != 0) {
		k_mutex_unlock(&slot_lock);
		LOG_ERR("Update %u: can't erase the slot at %u", st.image_ref, erased_to);
		*outcome = TRACEGALE_UPDATE_STORAGE;
		return 1;
	}
	if (flash_area_write(slot, start + offset, buf, padded) != 0) {
		k_mutex_unlock(&slot_lock);
		LOG_ERR("Update %u: can't write flash at %u", st.image_ref, (unsigned int)(start + offset));
		*outcome = TRACEGALE_UPDATE_STORAGE;
		return 1;
	}
	if (offset == 0) {
		uint8_t digest[TG_SHA256_SIZE];
		struct tg_sha256 ctx;

		tg_sha256_init(&ctx);
		tg_sha256_update(&ctx, buf, usable);
		tg_sha256_final(&ctx, digest);
		head.len = usable;
		memcpy(head.sha256, digest, sizeof(head.sha256));
		(void)save_head();
	}
	offset += usable;
	k_mutex_unlock(&slot_lock);
	*used = usable;
	note_stack();
	progress();
	return 0;
}

/* Asks for one piece: len bytes at from. @return the message's length in buf, or 0 if it doesn't fit. */
static size_t write_get(uint8_t *buf, size_t cap, uint32_t id, uint32_t from, uint32_t len)
{
	struct tg_writer w;

	tg_write_begin(&w, buf, cap, TG_IMG_GET, id, 3);
	tg_write_uint(&w, 0, st.image_ref);
	tg_write_uint(&w, 1, from);
	tg_write_uint(&w, 2, len);
	return w.overflow ? 0 : w.len;
}

/* Reads an IMG_DATA for the piece asked for at `at`, of up to len bytes. @return 0, or -TRACEGALE_ERR_BAD_REPLY. */
static int read_data(const struct tg_message *reply, uint32_t at, uint32_t len, const uint8_t **data, size_t *n)
{
	uint32_t image_ref;
	uint32_t got_at;

	if (reply->type != TG_IMG_DATA || !tg_read_uint(reply, 0, &image_ref) || image_ref != st.image_ref ||
	    !tg_read_uint(reply, 1, &got_at) || got_at != at || !tg_read_bytes(reply, 2, data, n) || *n > len) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	return 0;
}

static bool budget_spent(uint32_t bytes)
{
	return CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN > 0 && bytes >= CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN;
}

/* One piece at a time: the way for a link that can only wait for each reply, such as HTTPS. */
static int download_one_by_one(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t (*next_id)(void),
			       const struct flash_area *slot, const struct flash_area *running, size_t start, size_t align,
			       size_t want, uint8_t *outcome, int *detail)
{
	uint32_t stalls = 0;
	uint32_t fetched = 0;

	while (offset < st.total_len && atomic_get(&paused) == 0 && !budget_spent(fetched)) {
		size_t len = MIN(want, st.total_len - offset);
		struct tg_message reply;
		uint32_t id = next_id();
		const uint8_t *data;
		size_t n;
		size_t used;
		size_t tx_len = write_get(buf, cap, id, offset, len);
		int rc;

		if (tx_len == 0) {
			return -TRACEGALE_ERR_TOO_LARGE;
		}
		rc = exchange(transport, buf, cap, tx_len, id, &reply, detail);
		if (rc == 0) {
			rc = read_data(&reply, offset, len, &data, &n);
		}
		if (rc == 0) {
			rc = store_piece(slot, running, start, align, buf, data, n, &used, outcome);
		}
		if (rc != 0) {
			return rc < 0 ? rc : 0;
		}
		if (used == 0) {
			if (++stalls >= MAX_STALLS) {
				return -TRACEGALE_ERR_BAD_REPLY;
			}
			continue;
		}
		stalls = 0;
		fetched += used;
	}
	return 0;
}

#define WINDOW_MAX 8

/* A piece asked for and not answered yet. */
struct in_flight {
	uint32_t id;
	uint32_t at;
	uint32_t len;
};

/*
 * Several pieces in flight at once, for a link that can send without waiting, so that a download isn't held to one round
 * trip per piece. Replies may come in any order, as they do through an MQTT broker, but the slot is still written in order,
 * so that a download can be continued from what's in flash: a reply that isn't for the next piece is dropped, the rest in
 * flight are drained, and the window starts again where the slot ends. So is a short reply, which leaves a gap.
 */
static int download_windowed(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t (*next_id)(void),
			     const struct flash_area *slot, const struct flash_area *running, size_t start, size_t align,
			     size_t want, uint8_t *outcome, int *detail)
{
	struct in_flight flight[WINDOW_MAX];
	/* How many may be in flight: the whole window, but one after a rewind, growing again with each piece that comes in
	 * order, so a link that keeps reordering still makes progress, and one at the start of an image.
	 */
	size_t limit = MIN(CONFIG_TRACEGALE_OTA_WINDOW, WINDOW_MAX);
	size_t count = 0;

	/* From the start, the first piece holds the image's header, which may end the update (a downgrade, the wrong
	 * hardware): ask for it alone, so that costs one piece, and let the window grow from there.
	 */
	if (offset == 0) {
		limit = 1;
	}
	uint32_t next = offset;
	uint32_t asked = 0;
	uint32_t stalls = 0;
	bool draining = false;
	bool stop = false;
	int failure = 0;
	int failure_detail = 0;

	for (;;) {
		while (!draining && count < limit && next < st.total_len &&
		       atomic_get(&paused) == 0 && !budget_spent(asked)) {
			uint32_t len = MIN(want, st.total_len - next);
			uint32_t id = next_id();
			size_t tx_len = write_get(buf, cap, id, next, len);
			int rc;

			if (tx_len == 0) {
				return -TRACEGALE_ERR_TOO_LARGE;
			}
			rc = transport->send(buf, tx_len, detail);
			if (rc != 0) {
				/* The connection is gone, with whatever was in flight. */
				return rc;
			}
			flight[count++] = (struct in_flight){.id = id, .at = next, .len = len};
			next += len;
			asked += len;
		}
		if (count == 0) {
			if (draining && failure == 0 && !stop && offset < st.total_len && atomic_get(&paused) == 0 &&
			    !budget_spent(asked)) {
				/* Start again where the slot ends, one piece at a time at first. */
				draining = false;
				next = offset;
				limit = 1;
				continue;
			}
			break;
		}

		struct tg_message reply;
		size_t reply_len = 0;
		size_t i;
		int rc = transport->receive(buf, cap, &reply_len, detail);

		if (rc != 0) {
			return rc;
		}
		if (tg_read_message(buf, reply_len, &reply) != 0) {
			return -TRACEGALE_ERR_BAD_REPLY;
		}
		for (i = 0; i < count && flight[i].id != reply.id; i++) {
		}
		if (i == count) {
			return -TRACEGALE_ERR_BAD_REPLY;
		}
		struct in_flight piece = flight[i];

		memmove(&flight[i], &flight[i + 1], (count - i - 1) * sizeof(flight[0]));
		count--;
		if (draining) {
			continue;
		}
		if (reply.type == TG_ERROR) {
			uint32_t code = 0;

			(void)tg_read_uint(&reply, 0, &code);
			failure = -TRACEGALE_ERR_SERVER;
			failure_detail = code;
			draining = true;
			continue;
		}
		if (piece.at != offset) {
			/* A later piece came first. */
			draining = true;
			continue;
		}

		const uint8_t *data;
		size_t n;
		size_t used = 0;

		rc = read_data(&reply, piece.at, piece.len, &data, &n);
		if (rc == 0) {
			rc = store_piece(slot, running, start, align, buf, data, n, &used, outcome);
		}
		if (rc != 0) {
			failure = rc < 0 ? rc : 0;
			stop = rc > 0;
			draining = true;
			continue;
		}
		if (used == 0 && ++stalls >= MAX_STALLS) {
			failure = -TRACEGALE_ERR_BAD_REPLY;
			draining = true;
			continue;
		}
		if (used != 0) {
			stalls = 0;
			limit = MIN(limit + 1, MIN(CONFIG_TRACEGALE_OTA_WINDOW, WINDOW_MAX));
		}
		if (used < piece.len && offset < st.total_len) {
			/* Fewer bytes than asked for: the pieces after it would leave a gap. */
			draining = true;
		}
	}
	if (failure != 0) {
		*detail = failure_detail;
	}
	return failure;
}

/*
 * Downloads from where the slot ends, until the image is complete, the application pauses updates, or something fails.
 *
 * @return 0 with *outcome 0 when it stopped or finished normally, 0 with an outcome that ends this update, or a negative
 *         tracegale_error for a failure that's worth another try.
 */
static int download(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t (*next_id)(void),
		    const struct flash_area *slot, const struct flash_area *running, size_t start, uint8_t *outcome,
		    int *detail)
{
	size_t align = MAX(flash_area_align(slot), 1U);
	size_t want = ROUND_DOWN(cap - DATA_OVERHEAD, align);
	size_t small = ROUND_DOWN(small_message - DATA_OVERHEAD, align);
	bool can_shrink = small >= HEADER_SIZE && small < want;
	int rc;

	if (want < HEADER_SIZE) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	size_t before = offset;

	if (small_pieces && can_shrink) {
		want = small;
	}
	if (CONFIG_TRACEGALE_OTA_WINDOW > 1 && transport->send != NULL && transport->receive != NULL) {
		rc = download_windowed(transport, buf, cap, next_id, slot, running, start, align, want, outcome, detail);
	} else {
		rc = download_one_by_one(transport, buf, cap, next_id, slot, running, start, align, want, outcome, detail);
	}
	if (offset > before && !small_pieces) {
		large_ok = true;
	}
	if ((rc == -TRACEGALE_ERR_TIMEOUT || rc == -TRACEGALE_ERR_SEND) && can_shrink && !small_pieces && !large_ok) {
		LOG_WRN("Update %u: a %u-byte piece never came whole; asking for %u bytes at a time until a restart",
			st.image_ref, (unsigned int)want, (unsigned int)small);
		small_pieces = true;
		fell_back = true;
	}
	if (rc == 0 && offset < st.total_len && CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN > 0 && atomic_get(&paused) == 0 &&
	    *outcome == 0 && st.phase == PHASE_DOWNLOADING) {
		LOG_INF("Update %u: %u of %u bytes. The rest comes at the next check-in", st.image_ref, offset, st.total_len);
	}
	return rc;
}

/* The whole image is in the slot. @return 0 if MCUboot will try it at the next restart, or the outcome that ends it. */
static uint8_t install(const struct flash_area *slot, size_t start, uint8_t *scratch, size_t cap)
{
	uint8_t digest[TG_SHA256_SIZE];

	if (hash_area(slot, start, st.total_len, scratch, cap, digest) != 0) {
		return TRACEGALE_UPDATE_STORAGE;
	}
	if (memcmp(digest, st.sha256, sizeof(digest)) != 0) {
		LOG_ERR("Update %u: what was downloaded isn't the image that was offered", st.image_ref);
		return TRACEGALE_UPDATE_DAMAGED;
	}
	k_mutex_lock(&slot_lock, K_FOREVER);
	if (st.phase != PHASE_DOWNLOADING) {
		/* Abandoned meanwhile. */
		k_mutex_unlock(&slot_lock);
		return 0;
	}
	if (erase_trailer(slot) != 0) {
		k_mutex_unlock(&slot_lock);
		return TRACEGALE_UPDATE_STORAGE;
	}
#if defined(CONFIG_TRACEGALE_OTA_ENCRYPTED)
	uint8_t header[HEADER_SIZE];

	if (flash_area_read(slot, start, header, sizeof(header)) != 0 ||
	    (header_encrypted(header) && known_save(slot, start) != 0)) {
		k_mutex_unlock(&slot_lock);
		return TRACEGALE_UPDATE_STORAGE;
	}
#endif
	/* Asked for before it's recorded. If power is lost between the two, tg_ota_boot() still finds the new image
	 * running. The other order would report a failure for an image that was never tried.
	 */
	if (boot_request_upgrade(BOOT_UPGRADE_TEST) != 0) {
		k_mutex_unlock(&slot_lock);
		return TRACEGALE_UPDATE_STORAGE;
	}
	st.phase = PHASE_INSTALLING;
	(void)save();
	k_mutex_unlock(&slot_lock);
	if (stack_least != UINT32_MAX) {
		LOG_INF("Update %u: downloaded and intact, with %u bytes of stack left at the least. It's installed at the next "
			"restart", st.image_ref, stack_least);
	} else {
		LOG_INF("Update %u: downloaded and intact. It's installed at the next restart", st.image_ref);
	}
	return 0;
}

/* Answers an offer without touching flash. */
static int decline(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t id,
		   const struct offer *offer, uint8_t outcome, int *detail)
{
	return send_outcome(transport, buf, cap, id, offer->image_ref, outcome, detail);
}

/* Erases the slot for a new image, and records which image it's for. @return 0, or the outcome that ends it. */
static uint8_t begin(const struct flash_area *slot, const struct offer *offer, bool same)
{
	uint8_t failures = same ? st.failures : 0;

	if (st.phase == PHASE_DOWNLOADING) {
		/* The record must stop describing the slot before the slot changes. */
		st.phase = PHASE_NONE;
		if (save() != 0) {
			return TRACEGALE_UPDATE_STORAGE;
		}
	}
	LOG_INF("Update %u: %u bytes. Erasing the slot for it", offer->image_ref, offer->total_len);
	/* Every page, including pages that read as blank, since an erase that was cut short can leave such a page
	 * unreliable: the first part now, the rest just ahead of the download, so the device isn't held up for long.
	 */
	k_mutex_lock(&slot_lock, K_FOREVER);
	erased_to = 0;
	head.len = 0;
	int rc = save_head();

	if (rc == 0) {
		rc = erase_ahead(slot, 1);
	}
	k_mutex_unlock(&slot_lock);
	if (rc != 0) {
		LOG_ERR("Update %u: can't erase the slot", offer->image_ref);
		/* Not stored, since this flash is failing, but it still makes the next try wait. */
		st.streak = MIN(st.streak + 1, UINT8_MAX);
		wait_start(false);
		return TRACEGALE_UPDATE_STORAGE;
	}
	st.version = STATE_VERSION;
	st.phase = PHASE_DOWNLOADING;
	st.outcome = 0;
	st.failures = failures;
	st.image_ref = offer->image_ref;
	st.total_len = offer->total_len;
	memcpy(st.sha256, offer->sha256, sizeof(st.sha256));
	if (save() != 0) {
		st.phase = PHASE_NONE;
		return TRACEGALE_UPDATE_STORAGE;
	}
	offset = 0;
	offset_known = true;
	tenth_logged = 0;
	stack_least = UINT32_MAX;
	return 0;
}

static int take(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t (*next_id)(void),
		const struct offer *offer, int *detail)
{
	bool same = st.version == STATE_VERSION && memcmp(offer->sha256, st.sha256, sizeof(st.sha256)) == 0;
	bool resume = same && st.phase == PHASE_DOWNLOADING && st.total_len == offer->total_len;
	const struct flash_area *running = NULL;
	const struct flash_area *slot = NULL;
	uint8_t outcome = 0;
	int rc = 0;

	if (offer->kind != 0) {
		return decline(transport, buf, cap, next_id(), offer, TRACEGALE_UPDATE_UNSUPPORTED_KIND, detail);
	}
	if (same && !resume && st.failures >= CONFIG_TRACEGALE_OTA_MAX_ATTEMPTS) {
		LOG_WRN("Update %u: this image already failed here, so it's declined", offer->image_ref);
		return decline(transport, buf, cap, next_id(), offer, st.outcome, detail);
	}
	if (flash_area_open(SLOT_RUNNING, &running) != 0 || flash_area_open(SLOT_UPDATE, &slot) != 0) {
		return decline(transport, buf, cap, next_id(), offer, TRACEGALE_UPDATE_STORAGE, detail);
	}
	size_t start = slot_start();
	size_t room = slot->fa_size > start ? slot->fa_size - start : 0;

	if (offer->total_len < HEADER_SIZE) {
		rc = decline(transport, buf, cap, next_id(), offer, TRACEGALE_UPDATE_NOT_AN_IMAGE, detail);
		goto out;
	}
	if (offer->total_len > room || ROUND_UP(offer->total_len, MAX(flash_area_align(slot), 1U)) > room) {
		rc = decline(transport, buf, cap, next_id(), offer, TRACEGALE_UPDATE_TOO_LARGE, detail);
		goto out;
	}
	if (resume) {
		if (st.image_ref != offer->image_ref) {
			/* The same image under a new rollout. */
			st.image_ref = offer->image_ref;
			(void)save();
		}
		if (!offset_known && find_offset(slot, start, buf, cap) != 0) {
			outcome = TRACEGALE_UPDATE_STORAGE;
		} else if (!head_intact(slot, start, buf, cap)) {
			LOG_WRN("Update %u: something else wrote to the slot since, so the download starts over", st.image_ref);
			outcome = begin(slot, offer, same);
			if (outcome != 0) {
				rc = decline(transport, buf, cap, next_id(), offer, outcome, detail);
				goto out;
			}
		} else {
			LOG_INF("Update %u: continuing at %u of %u bytes", st.image_ref, offset, st.total_len);
		}
	} else {
		if (held()) {
			LOG_INF("Update %u: waiting a while after the last failed update", offer->image_ref);
			goto out;
		}
		if (running_is(offer->sha256, offer->total_len, buf, cap)) {
			/* The device decides this, not the server: it's the one that knows what it runs. */
			rc = decline(transport, buf, cap, next_id(), offer, TRACEGALE_UPDATE_INSTALLED, detail);
			goto out;
		}
		outcome = begin(slot, offer, same);
		if (outcome != 0) {
			/* Nothing was recorded, so there's no update to end. */
			rc = decline(transport, buf, cap, next_id(), offer, outcome, detail);
			goto out;
		}
	}
	if (outcome == 0) {
		rc = download(transport, buf, cap, next_id, slot, running, start, &outcome, detail);
	}
	if (rc == 0 && outcome == 0 && offset == st.total_len) {
		outcome = install(slot, start, buf, cap);
	}
	if (rc == 0 && outcome != 0) {
		conclude(outcome);
		rc = send_result(transport, buf, cap, next_id(), detail);
	}
out:
	if (slot != NULL) {
		flash_area_close(slot);
	}
	if (running != NULL) {
		flash_area_close(running);
	}
	return rc;
}

int tg_ota_run(const struct tg_transport *transport, uint8_t *buf, size_t cap, uint32_t (*next_id)(void),
	       uint32_t pending, int *detail)
{
	if (cap <= DATA_OVERHEAD + HEADER_SIZE) {
		return 0;
	}
	if (st.phase == PHASE_RESULT) {
		/* Only this, in this check-in. A failed image is then not downloaded again straight away. */
		return send_result(transport, buf, cap, next_id(), detail);
	}
	if (st.phase == PHASE_INSTALLING || st.phase == PHASE_TESTING || atomic_get(&paused) != 0 ||
	    (pending & TG_PENDING_UPDATE) == 0U) {
		/* An unfinished download stays as it is. It continues when the server offers the same image again. */
		return 0;
	}
	if (st.phase != PHASE_DOWNLOADING && held()) {
		return 0;
	}
	for (int round = 0;; round++) {
		struct offer offer = {0};
		bool offered;
		int rc = check(transport, buf, cap, next_id(), &offer, &offered, detail);

		if (refused_for_good(rc, *detail)) {
			LOG_WRN("Server refused to say whether there's an update: error %d", *detail);
			return 0;
		}
		if (rc != 0 || !offered) {
			return rc;
		}
		rc = take(transport, buf, cap, next_id, &offer, detail);
		if (rc == -TRACEGALE_ERR_SERVER && round == 0 &&
		    (*detail == TG_WIRE_ERR_UNKNOWN_IMAGE || *detail == TG_WIRE_ERR_BAD_OFFSET)) {
			/* The rollout changed during the download: ask what to do now, once. */
			continue;
		}
		return rc;
	}
}

bool tg_ota_fell_back(void)
{
	bool was = fell_back;

	fell_back = false;
	return was;
}

#if defined(CONFIG_ZTEST)
void tg_ota_test_small_message(size_t size)
{
	small_message = size;
}

void tg_ota_test_forget_pieces(void)
{
	small_pieces = false;
	fell_back = false;
	large_ok = false;
}
#endif

void tg_ota_connected(void)
{
	if (st.phase != PHASE_TESTING) {
		return;
	}
#if defined(CONFIG_TRACEGALE_OTA_CONFIRM)
	/* This image started, joined the network and reached the server, so it can be replaced again if it's bad. */
	if (!boot_is_img_confirmed() && boot_write_img_confirmed() != 0) {
		LOG_ERR("Can't confirm the update");
	}
#endif
	if (boot_is_img_confirmed()) {
		LOG_INF("Update %u: confirmed, so this image stays", st.image_ref);
		conclude(TRACEGALE_UPDATE_INSTALLED);
	}
}

void tg_ota_closed(void)
{
	if (st.phase == PHASE_INSTALLING) {
		LOG_INF("Update %u: restarting to install it", st.image_ref);
		tracegale_update_restart(TRACEGALE_RESTART_INSTALL);
	}
}

#if CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S > 0
static void revert(struct k_work *work)
{
	if (st.phase == PHASE_TESTING && !boot_is_img_confirmed()) {
		LOG_ERR("Update %u: not confirmed after %d s. Restarting, so the bootloader brings the previous image back",
			st.image_ref, CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S);
		tracegale_update_restart(TRACEGALE_RESTART_REVERT);
		/* Still here: the application put it off, so it's asked again later. */
		(void)k_work_reschedule(k_work_delayable_from_work(work), K_SECONDS(REVERT_AGAIN_S));
	}
}

static K_WORK_DELAYABLE_DEFINE(revert_work, revert);
#endif

static int state_read(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg, void *param)
{
	struct ota_state stored;

	ARG_UNUSED(key);
	ARG_UNUSED(param);
	if (len == sizeof(stored) && read_cb(cb_arg, &stored, sizeof(stored)) == (ssize_t)sizeof(stored) &&
	    stored.version == STATE_VERSION && stored.phase <= PHASE_RESULT) {
		st = stored;
	}
	return 0;
}

void tg_ota_boot(void)
{
	uint8_t scratch[128];
	uint32_t waited = 0;

	memset(&st, 0, sizeof(st));
	offset_known = false;
	trial_started = false;
	(void)settings_load_subtree_direct(STATE_NAME, state_read, NULL);
	/* Missing, as after firmware without it: the whole slot was erased before the download. */
	if (!value_load(ERASED_NAME, &erased_to, sizeof(erased_to))) {
		erased_to = UINT32_MAX;
	}
	if (!value_load(HEAD_NAME, &head, sizeof(head))) {
		head.len = 0;
	}
	k_mutex_lock(&wait_lock, K_FOREVER);
	hold_from = k_uptime_get();
	/* What wasn't saved before the restart is lost, so the restart counts as the time between two saves. */
	waited_before = st.streak > 0 && value_load(WAIT_NAME, &waited, sizeof(waited))
				? (uint32_t)MIN((uint64_t)waited + WAIT_SAVE_S, UINT32_MAX)
				: 0;
	k_mutex_unlock(&wait_lock);
	if (st.phase == PHASE_DOWNLOADING || st.phase == PHASE_INSTALLING || st.phase == PHASE_TESTING) {
		/* What's running tells what MCUboot did with the image, in every mode it has. */
		if (running_is(st.sha256, st.total_len, scratch, sizeof(scratch))) {
			if (st.phase != PHASE_TESTING) {
				LOG_INF("Update %u: the new image is running", st.image_ref);
				st.phase = PHASE_TESTING;
				(void)save();
			}
		} else if (st.phase == PHASE_TESTING) {
			LOG_ERR("Update %u: the bootloader brought the previous image back", st.image_ref);
			conclude(TRACEGALE_UPDATE_REVERTED);
		} else if (st.phase == PHASE_INSTALLING) {
			LOG_ERR("Update %u: the bootloader didn't start the new image", st.image_ref);
			conclude(TRACEGALE_UPDATE_NOT_STARTED);
		}
	}
#if CONFIG_TRACEGALE_OTA_HOLD_S > 0
	if (held()) {
		(void)k_work_reschedule(&wait_work, K_SECONDS(WAIT_SAVE_S));
	}
#endif
	if (tg_core_link_up()) {
		tg_ota_trial_start();
	}
}

void tg_ota_trial_start(void)
{
#if CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S > 0
	/* On a link that's down at boot, counted from when the application first has it, or first checks in. */
	if (!trial_started && st.phase == PHASE_TESTING && !boot_is_img_confirmed()) {
		trial_started = true;
		(void)k_work_reschedule(&revert_work, K_SECONDS(CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S));
	}
#endif
}

int tracegale_update_abandon(void)
{
	const struct flash_area *slot;
	int rc = 0;

	k_mutex_lock(&slot_lock, K_FOREVER);
	if (st.phase == PHASE_INSTALLING) {
		/* MCUboot was asked to try it. Erasing the slot's last page takes the request back. */
		if (flash_area_open(SLOT_UPDATE, &slot) != 0) {
			rc = -TRACEGALE_ERR_STORAGE;
		} else {
			rc = erase_pages(slot, slot->fa_size - 1, slot->fa_size);
			flash_area_close(slot);
		}
	}
	if (rc == 0 && (st.phase == PHASE_DOWNLOADING || st.phase == PHASE_INSTALLING)) {
		LOG_INF("Update %u: abandoned. The slot is left to the application", st.image_ref);
		st.phase = PHASE_NONE;
		offset_known = false;
		head.len = 0;
		rc = save() == 0 && save_head() == 0 ? 0 : -TRACEGALE_ERR_STORAGE;
	}
	k_mutex_unlock(&slot_lock);
	return rc;
}

void tg_ota_status(struct tracegale_status *out)
{
	out->update_state = (enum tracegale_update_state)st.phase;
	out->update_result = (enum tracegale_update_result)st.outcome;
	out->update_total = st.phase == PHASE_DOWNLOADING || st.phase == PHASE_INSTALLING ? st.total_len : 0;
	out->update_offset = 0;
	if (st.phase == PHASE_INSTALLING) {
		out->update_offset = st.total_len;
	} else if (st.phase == PHASE_DOWNLOADING && offset_known) {
		out->update_offset = offset;
	}
}

static int ota_service(struct tg_session *session, int *detail)
{
	int rc = tg_ota_run(session->transport, session->buf, session->cap, session->new_id, session->pending, detail);

	if (rc != 0 && tg_ota_fell_back()) {
		/* A large piece never came, and smaller ones are asked for from now on: on a new connection, since the old one may
		 * still be waiting for the rest of it.
		 */
		session->transport->close();
		rc = session->transport->open(detail);
		if (rc != 0) {
			session->open = false;
			tg_core_log_open_failure(rc, *detail);
			return rc;
		}
		rc = tg_ota_run(session->transport, session->buf, session->cap, session->new_id, session->pending, detail);
	}
	return rc;
}

static void ota_checked_in(uint32_t ms)
{
	ARG_UNUSED(ms);
	tg_ota_connected();
}

/* After the crashes, which matter more and are much smaller. A report of metrics or logs lost with its connection doesn't
 * hold it back: on a link that connects for each message, the next one may well get through, and an update stored in this
 * check-in is still worth a restart.
 */
TG_SERVICE_DEFINE(90, ota, .name = "Update", .priority = TRACEGALE_PRIORITY_HIGH,
		  .flags = TG_SERVICE_AFTER_LOST_REPORT | TG_SERVICE_SHOWS_ID, .run = ota_service, .checked_in = ota_checked_in,
		  .closed = tg_ota_closed);
