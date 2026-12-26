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
#include <zephyr/linker/section_tags.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>

#include <tracegale/tracegale.h>

#include "ack.h"
#include "build_id.h"
#include "compat.h"
#include "core.h"
#include "event.h"
#include "ota.h"
#include "reset.h"
#include "service.h"
#include "sha256.h"
#include "store.h"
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
BUILD_ASSERT((int)TRACEGALE_UPDATE_WRONG_SIGNING_KEY == (int)TG_WIRE_OUTCOME_WRONG_SIGNING_KEY);
BUILD_ASSERT((int)TRACEGALE_UPDATE_CANNOT_DECRYPT == (int)TG_WIRE_OUTCOME_CANNOT_DECRYPT);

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
 * check-in reconnects once to go on. Other networks keep the full size.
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

/*
 * Where the download is, in RAM that a restart doesn't clear, so that after a crash it goes on right there. After a power cut, it begins
 * again at the last page that has data, since a write may have been cut short. Where a page is as large as 128 KB, that alone would keep
 * a device that crashes every minute from ever getting past one on a slow link. Volatile, since a crash can come between any two writes.
 */
#define SPOT_MAGIC 0x5447534fu /* "TGSO" */
static TG_KEPT volatile struct {
	uint32_t magic;
	/* Which image: the start of its SHA-256. */
	uint32_t image;
	uint32_t offset;
	/* A write is under way, so what's in the flash there isn't certain. */
	uint32_t writing;
	uint32_t check;
} spot;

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
/* The running image is on trial, but not by this record: another updater installed it, or the record was damaged. It gets the same trial
 * as one of Tracegale's own, and shows as update 0. Until it's kept, the second slot holds the image to go back to, so nothing is
 * written there. In MCUboot's swap using offset, a new image also belongs at another place in the slot until then.
 */
static bool others_trial;

static uint32_t trial_ref(void)
{
	return others_trial ? 0 : st.image_ref;
}
/* For the progress line: the tenth of the image last logged. */
static uint32_t tenth_logged;
/* Least free stack seen on the thread that ran the download, or UINT32_MAX. */
static uint32_t stack_least = UINT32_MAX;

/* What the service is in the middle of, between two of its steps. */
enum work {
	/* Asking whether there's an update. */
	WORK_CHECK,
	/* Telling the server the recorded outcome, or that an offer is declined. */
	WORK_RESULT,
	WORK_DECLINE,
	/* Looking in the slot for where the download stopped, a page at a time, and erasing the last page with data. */
	WORK_FIND,
	WORK_FIND_ERASE,
	/* Hashing the running image, to tell whether it's the one offered. */
	WORK_COMPARE,
	/* Erasing the start of the slot for a new image. */
	WORK_BEGIN,
	/* Pieces are asked for, and awaited. */
	WORK_PIECES,
	/* Erasing the slot ahead of the piece in the buffer. */
	WORK_ERASE,
	/* Hashing what was downloaded, then having MCUboot try it. */
	WORK_VERIFY,
	WORK_INSTALL,
	/* Connecting again, to start over with smaller pieces. */
	WORK_REOPEN,
};

#define WINDOW_MAX 8

/* A piece asked for and not answered yet. */
struct in_flight {
	uint32_t id;
	uint32_t at;
	uint32_t len;
};

/* The service's own state, from its first step in a check-in to its last. */
static struct {
	uint8_t work;
	/* The check was already repeated, after the rollout changed during the download. */
	bool repeated;
	/* The application gave the update up since the service's turn began, and the slot is its own: see may_write(). */
	bool given_up;
	/* What ends this update, or declines the offer: a tracegale_update_result, or 0. */
	uint8_t outcome;
	/* The offer is for the image in the record. */
	bool same;
	struct offer offer;
	/* The ID of a message that isn't for a piece. */
	uint32_t id;
	const struct flash_area *running;
	const struct flash_area *slot;
	/* Where the image starts in the slot, and what a write's length must be a multiple of. */
	size_t start;
	size_t align;
	/* What part of a slot is still to be hashed: see hash_step(). */
	const struct flash_area *hash_of;
	size_t hash_at;
	size_t hash_end;
	/* Pages being erased, one a step, from and to. Nothing is while the end is 0. */
	size_t erase_at;
	size_t erase_end;
	/* The search for where the download stopped: everything in the slot from here on is blank. */
	size_t blank_from;

	/* The download. The size to ask for, and where the image ended in the slot when it began. */
	size_t want;
	uint32_t before;
	struct in_flight flight[WINDOW_MAX];
	size_t count;
	/* How many may be in flight: the whole window, but one after a rewind, growing again with each piece that comes in
	 * order, so a link that keeps reordering still makes progress, and one at the start of an image.
	 */
	size_t limit;
	size_t window;
	uint32_t next;
	uint32_t asked;
	uint8_t stalls;
	/* Nothing more is asked for until every piece in flight has come. */
	bool draining;
	bool stop;
	int failure;
	int failure_detail;
	/* The piece in the buffer, ready to write, and how much of it was asked for. */
	size_t usable;
	uint32_t piece_len;
} o;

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
	tg_event(TRACEGALE_EVENT_UPDATE_ENDED, outcome, 0);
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

/* Erases the flash page that this offset in the slot is in, and moves the offset past it. */
static int erase_page(const struct flash_area *fa, size_t *at)
{
	struct flash_pages_info page;
	int rc = flash_get_page_info_by_offs(flash_area_get_device(fa), fa->fa_off + *at, &page);

	if (rc != 0 || page.start_offset < fa->fa_off || page.size == 0) {
		return -TRACEGALE_ERR_STORAGE;
	}
	size_t begin = page.start_offset - fa->fa_off;
	size_t len = MIN(page.size, fa->fa_size - begin);

	if (flash_area_flatten(fa, begin, len) != 0) {
		return -TRACEGALE_ERR_STORAGE;
	}
	*at = begin + len;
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

/*
 * Erases one more page, until the slot is erased at least up to this offset. The CPU may stop during a page's erase, and
 * between pages the application gets a turn. Caller holds slot_lock.
 *
 * @return 0 once it's erased, TG_STEP_AGAIN to be called again, or a negative tracegale_error.
 */
static int erase_ahead(const struct flash_area *fa, size_t to)
{
	if (to <= erased_to) {
		return 0;
	}
	if (o.erase_end == 0) {
		size_t step = CONFIG_TRACEGALE_OTA_ERASE_STEP > 0 ? CONFIG_TRACEGALE_OTA_ERASE_STEP : fa->fa_size;

		o.erase_at = erased_to;
		o.erase_end = page_end(fa, MIN(MAX(to, (size_t)erased_to + step), fa->fa_size) - 1);
	}
	if (erase_page(fa, &o.erase_at) != 0) {
		o.erase_end = 0;
		return -TRACEGALE_ERR_STORAGE;
	}
	if (o.erase_at < o.erase_end) {
		return TG_STEP_AGAIN;
	}
	/* Stored before anything is written past the old end, so that after a power loss the search for where the
	 * download stopped begins in erased flash.
	 */
	erased_to = o.erase_end;
	o.erase_end = 0;
	return save_erased() == 0 ? 0 : -TRACEGALE_ERR_STORAGE;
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

/*
 * Whether the slot, and the record of what's in it, are still this service's to change. Between two steps the application can
 * pause updates, or give this one up and have something else write the slot. So every step that writes asks first, and holds
 * slot_lock from then until it has written.
 */
static bool may_write(void)
{
	return atomic_get(&paused) == 0 && !o.given_up;
}

/* Starts a hash of part of a slot, which hash_step() takes. */
static void hash_start(struct tg_session *session, const struct flash_area *fa, size_t from, size_t len)
{
	size_t scratch;

	o.hash_of = fa;
	o.hash_at = from;
	o.hash_end = from + len;
	tg_sha256_init(tg_session_hash(session, &scratch));
}

/* Hashes a little more. @return 0 once the hash is in digest, TG_STEP_AGAIN, or a negative tracegale_error. */
static int hash_step(struct tg_session *session, uint8_t digest[TG_SHA256_SIZE])
{
	size_t stop = MIN(o.hash_end, o.hash_at + GIVE_WAY_BYTES);
	size_t scratch;
	struct tg_sha256 *sha = tg_session_hash(session, &scratch);

	while (o.hash_at < stop) {
		size_t n = MIN(scratch, stop - o.hash_at);

		if (flash_area_read(o.hash_of, o.hash_at, session->buf, n) != 0) {
			return -TRACEGALE_ERR_STORAGE;
		}
		tg_sha256_update(sha, session->buf, n);
		o.hash_at += n;
	}
	if (o.hash_at < o.hash_end) {
		return TG_STEP_AGAIN;
	}
	tg_sha256_final(sha, digest);
	return 0;
}

/* Reads the reply to the message o.id. Bad data can only fail this attempt. */
static int read_reply(struct tg_session *session, struct tg_message *reply)
{
	if (tg_read_message(session->buf, session->len, reply) != 0 || reply->id != o.id) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	return reply->type == TG_ERROR ? tg_read_refusal(session, reply) : 0;
}

/* @return true for a refusal that isn't worth failing the check-in for, because asking again soon can't help. */
static bool refused_for_good(int rc, int detail)
{
	return rc == -TRACEGALE_ERR_SERVER && detail != TG_WIRE_ERR_RATE_LIMITED && detail != TG_WIRE_ERR_SERVER_BUSY;
}

/* Puts away what the service used in this check-in. @return rc, which ends its turn. */
static int finish(int rc)
{
	if (o.slot != NULL) {
		flash_area_close(o.slot);
		o.slot = NULL;
	}
	if (o.running != NULL) {
		flash_area_close(o.running);
		o.running = NULL;
	}
	return rc;
}

static int write_outcome(struct tg_session *session, enum work work, uint32_t image_ref, uint8_t outcome)
{
	struct tg_writer w;

	o.work = work;
	o.id = session->new_id();
	tg_write_begin(&w, session->buf, session->cap, TG_IMG_RESULT, o.id, 2);
	tg_write_uint(&w, 0, image_ref);
	tg_write_uint(&w, 1, outcome);
	if (w.overflow) {
		return finish(-TRACEGALE_ERR_TOO_LARGE);
	}
	LOG_INF("Update %u: reporting outcome %u, message %u", image_ref, outcome, o.id);
	session->len = w.len;
	return TG_STEP_SEND;
}

/* Sends the recorded outcome, which is then marked sent. */
static int send_result(struct tg_session *session)
{
	return write_outcome(session, WORK_RESULT, st.image_ref, st.outcome);
}

/* Answers an offer without touching flash. */
static int decline(struct tg_session *session, uint8_t outcome)
{
	return write_outcome(session, WORK_DECLINE, o.offer.image_ref, outcome);
}

/* The server's answer to an outcome. */
static int outcome_answered(struct tg_session *session)
{
	struct tg_message reply;
	int rc = read_reply(session, &reply);

	if (rc == 0 && reply.type != TG_ACK) {
		rc = -TRACEGALE_ERR_BAD_REPLY;
	}
	if (refused_for_good(rc, session->detail)) {
		/* For example, the rollout was deleted, so nobody is waiting for this. */
		LOG_WRN("Server didn't take the update's outcome: error %d", session->detail);
		rc = 0;
	}
	if (rc == 0 && o.work == WORK_RESULT) {
		st.phase = PHASE_NONE;
		(void)save();
	}
	return finish(rc);
}

/* Asks whether there's an update. */
static int write_check(struct tg_session *session)
{
	const uint8_t *build_id;
	size_t build_id_len = tg_build_id(&build_id);
	struct tg_writer w;

	o.work = WORK_CHECK;
	o.id = session->new_id();
	tg_write_begin(&w, session->buf, session->cap, TG_IMG_CHECK, o.id, 3);
	tg_write_text(&w, 0, tg_core_fw_version());
	tg_write_bytes(&w, 1, build_id, build_id_len);
	tg_write_text(&w, 2, CONFIG_TRACEGALE_HARDWARE);
	if (w.overflow) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	LOG_DBG("Asking for an update, message %u", o.id);
	session->len = w.len;
	return TG_STEP_SEND;
}

/* The server's answer to IMG_CHECK. @return 0, with *offered set if there's an offer, now in o.offer; or an error. */
static int read_offer(struct tg_session *session, bool *offered)
{
	const uint8_t *sha256;
	size_t sha256_len;
	struct tg_message reply;
	int rc = read_reply(session, &reply);

	*offered = false;
	if (rc != 0 || reply.type == TG_ACK) {
		return rc;
	}
	memset(&o.offer, 0, sizeof(o.offer));
	if (reply.type != TG_IMG_OFFER || !tg_read_uint(&reply, 0, &o.offer.image_ref) ||
	    !tg_read_uint(&reply, 2, &o.offer.kind)) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	*offered = true;
	if (o.offer.kind != 0) {
		/* A kind this firmware doesn't know may have other fields. */
		return 0;
	}
	if (!tg_read_uint(&reply, 1, &o.offer.total_len) || !tg_read_bytes(&reply, 5, &sha256, &sha256_len) ||
	    sha256_len != sizeof(o.offer.sha256)) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	memcpy(o.offer.sha256, sha256, sizeof(o.offer.sha256));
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

static int next_piece(struct tg_session *session);
static int download_ended(struct tg_session *session, int rc);

/* The piece just written: how it changes what's asked for next. used is how many of its bytes are now in the slot. */
static int piece_done(struct tg_session *session, size_t used)
{
	/* What the reply didn't bring wasn't downloaded. */
	o.asked -= o.piece_len - MIN(o.piece_len, used);
	if (used == 0 && ++o.stalls >= MAX_STALLS) {
		o.failure = -TRACEGALE_ERR_BAD_REPLY;
		o.draining = true;
		return next_piece(session);
	}
	if (used != 0) {
		o.stalls = 0;
		o.limit = MIN(o.limit + 1, o.window);
	}
	if (used < o.piece_len && offset < st.total_len) {
		/* Fewer bytes than asked for: the pieces after it would leave a gap. */
		o.draining = true;
	}
	return next_piece(session);
}

/* Nothing more is stored: paused, abandoned, or o.outcome ends this update. What's in flight is still waited for, so that the
 * connection can be used after it.
 */
static int stop(struct tg_session *session)
{
	o.work = WORK_PIECES;
	o.erase_end = 0;
	o.stop = true;
	o.draining = true;
	return next_piece(session);
}

static uint32_t spot_check(void)
{
	return ~(spot.image ^ spot.offset ^ spot.writing);
}

static void spot_keep(bool writing)
{
	spot.magic = 0;
	spot.image = sys_get_le32(st.sha256);
	spot.offset = offset;
	spot.writing = writing;
	spot.check = spot_check();
	spot.magic = SPOT_MAGIC;
}

/* Whether the slot's data is known to end inside this page, or at its end, with the rest of the page blank. Then *end is where. */
static bool spot_in_page(size_t begins, size_t size, uint8_t *scratch, size_t cap, uint32_t *end)
{
	uint32_t at = spot.offset;
	bool blank = true;

	if (spot.magic != SPOT_MAGIC || spot.check != spot_check() || spot.writing != 0U || spot.image != sys_get_le32(st.sha256) ||
	    at > st.total_len || at % o.align != 0U || o.start + at <= begins || o.start + at > begins + size) {
		return false;
	}
	/* RAM can be behind the flash after a watchdog's reset, on a chip that writes RAM through a cache. */
	if (is_blank(o.slot, o.start + at, MIN(begins + size, o.slot->fa_size), scratch, cap, &blank) != 0) {
		return false;
	}
	*end = at;
	return blank;
}

/* Writes the piece in the buffer where the slot's data ends, once the slot is erased that far, and moves the offset past it. */
static int store_step(struct tg_session *session)
{
	size_t padded = ROUND_UP(o.usable, o.align);
	int rc;

	k_mutex_lock(&slot_lock, K_FOREVER);
	if (!may_write() || st.phase != PHASE_DOWNLOADING) {
		/* Paused or abandoned while this piece was on its way: nothing more is written. */
		k_mutex_unlock(&slot_lock);
		return stop(session);
	}
	rc = erase_ahead(o.slot, o.start + offset + padded);
	if (rc == TG_STEP_AGAIN) {
		k_mutex_unlock(&slot_lock);
		o.work = WORK_ERASE;
		return TG_STEP_AGAIN;
	}
	o.work = WORK_PIECES;
	if (rc != 0) {
		k_mutex_unlock(&slot_lock);
		LOG_ERR("Update %u: can't erase the slot at %u", st.image_ref, erased_to);
		o.outcome = TRACEGALE_UPDATE_STORAGE;
		return stop(session);
	}
	spot_keep(true);
	if (flash_area_write(o.slot, o.start + offset, session->buf, padded) != 0) {
		k_mutex_unlock(&slot_lock);
		LOG_ERR("Update %u: can't write flash at %u", st.image_ref, (unsigned int)(o.start + offset));
		o.outcome = TRACEGALE_UPDATE_STORAGE;
		return stop(session);
	}
	if (offset == 0) {
		uint8_t digest[TG_SHA256_SIZE];
		struct tg_sha256 ctx;

		tg_sha256_init(&ctx);
		tg_sha256_update(&ctx, session->buf, o.usable);
		tg_sha256_final(&ctx, digest);
		head.len = o.usable;
		memcpy(head.sha256, digest, sizeof(head.sha256));
		(void)save_head();
	}
	offset += o.usable;
	spot_keep(false);
	k_mutex_unlock(&slot_lock);
	note_stack();
	progress();
	return piece_done(session, o.usable);
}

/* Takes the data of a piece that starts where the slot's data ends, n bytes inside the buffer, whose start is free to stage the
 * write.
 */
static int store_piece(struct tg_session *session, const uint8_t *data, size_t n)
{
	/* Flash is written in whole blocks, so a short reply's odd bytes are asked for again. */
	o.usable = offset + n == st.total_len ? n : ROUND_DOWN(n, o.align);
	if (offset == 0 && o.usable < HEADER_SIZE) {
		o.usable = 0;
	}
	if (o.usable == 0) {
		return piece_done(session, 0);
	}
	/* The data sits inside the reply. At the start of the buffer there's room to fill the last block. */
	memmove(session->buf, data, o.usable);
	if (offset == 0) {
		o.outcome = header_check(session->buf, o.running);
		if (o.outcome != 0) {
			return stop(session);
		}
	}
	memset(&session->buf[o.usable], flash_area_erased_val(o.slot), ROUND_UP(o.usable, o.align) - o.usable);
	return store_step(session);
}

/* Asks for one piece: len bytes at from. @return a tg_step, or a negative tracegale_error. */
static int write_get(struct tg_session *session, uint32_t from, uint32_t len)
{
	uint32_t id = session->new_id();
	struct tg_writer w;

	tg_write_begin(&w, session->buf, session->cap, TG_IMG_GET, id, 3);
	tg_write_uint(&w, 0, st.image_ref);
	tg_write_uint(&w, 1, from);
	tg_write_uint(&w, 2, len);
	if (w.overflow) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	o.flight[o.count++] = (struct in_flight){.id = id, .at = from, .len = len};
	session->len = w.len;
	return o.window > 1 ? TG_STEP_PUSH : TG_STEP_SEND;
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

/* Whether the download goes on: not paused or given up, not complete, and within this check-in's share. */
static bool wants_more(uint32_t from)
{
	return from < st.total_len && may_write() && !budget_spent(o.asked);
}

/*
 * The download asks for several pieces before the first reply, on a link that can have several messages on their way, so that it
 * isn't held to one round trip per piece. Replies may come in any order, as they do through an MQTT broker, but the slot is still
 * written in order, so that a download can be continued from what's in flash: a reply that isn't for the next piece is
 * dropped, the rest in flight are drained, and the window starts again where the slot ends. So is a short reply, which leaves
 * a gap. On any other link, it's the same with a window of one.
 */
static int next_piece(struct tg_session *session)
{
	if (!o.draining && o.count < o.limit && wants_more(o.next)) {
		uint32_t len = MIN(o.want, st.total_len - o.next);
		int next = write_get(session, o.next, len);

		if (next < 0) {
			return download_ended(session, next);
		}
		o.next += len;
		o.asked += len;
		return next;
	}
	if (o.count > 0) {
		return TG_STEP_RECEIVE;
	}
	if (o.draining && o.failure == 0 && !o.stop && wants_more(offset)) {
		/* Start again where the slot ends, one piece at a time at first. */
		o.draining = false;
		o.next = offset;
		o.limit = 1;
		return next_piece(session);
	}
	if (o.failure != 0) {
		session->detail = o.failure_detail;
	}
	return download_ended(session, o.failure);
}

/* A reply to one of the pieces in flight. */
static int piece_step(struct tg_session *session)
{
	struct tg_message reply;
	struct in_flight piece;
	const uint8_t *data;
	size_t n;
	size_t i;

	if (tg_read_message(session->buf, session->len, &reply) != 0) {
		return download_ended(session, -TRACEGALE_ERR_BAD_REPLY);
	}
	for (i = 0; i < o.count && o.flight[i].id != reply.id; i++) {
	}
	if (i == o.count) {
		return download_ended(session, -TRACEGALE_ERR_BAD_REPLY);
	}
	piece = o.flight[i];
	o.count--;
	memmove(&o.flight[i], &o.flight[i + 1], (o.count - i) * sizeof(o.flight[0]));
	if (o.draining) {
		return next_piece(session);
	}
	if (reply.type == TG_ERROR) {
		o.failure = tg_read_refusal(session, &reply);
		o.failure_detail = session->detail;
		o.draining = true;
		return next_piece(session);
	}
	if (piece.at != offset) {
		/* A later piece came first. */
		o.draining = true;
		return next_piece(session);
	}
	if (read_data(&reply, piece.at, piece.len, &data, &n) != 0) {
		o.failure = -TRACEGALE_ERR_BAD_REPLY;
		o.draining = true;
		return next_piece(session);
	}
	o.piece_len = piece.len;
	return store_piece(session, data, n);
}

/* Downloads from where the slot ends, until the image is complete, the application pauses updates, or something fails. */
static int download_start(struct tg_session *session)
{
	size_t small = ROUND_DOWN(small_message - DATA_OVERHEAD, o.align);

	o.work = WORK_PIECES;
	o.before = offset;
	o.want = ROUND_DOWN(session->cap - DATA_OVERHEAD, o.align);
	if (o.want < HEADER_SIZE) {
		return finish(-TRACEGALE_ERR_TOO_LARGE);
	}
	if (small_pieces && small >= HEADER_SIZE && small < o.want) {
		o.want = small;
	}
	o.window = session->pipeline ? MIN(CONFIG_TRACEGALE_OTA_WINDOW, WINDOW_MAX) : 1;
	/* From the start, the first piece holds the image's header, which may end the update (a downgrade, the wrong
	 * hardware): ask for it alone, so that costs one piece, and let the window grow from there.
	 */
	o.limit = offset == 0 ? 1 : o.window;
	o.count = 0;
	o.next = offset;
	o.asked = 0;
	o.stalls = 0;
	o.draining = false;
	o.stop = false;
	o.failure = 0;
	o.failure_detail = 0;
	tg_link_pipeline(o.window > 1);
	return next_piece(session);
}

/* Records how the update in progress ended, and tells the server. */
static int end_update(struct tg_session *session, uint8_t outcome)
{
	if (o.given_up) {
		/* It ended when the application gave it up, and the server isn't told. */
		return finish(0);
	}
	conclude(outcome);
	return send_result(session);
}

/* The download is over for now: complete, stopped, ended by o.outcome, or failed with an error that's worth another try. */
static int download_ended(struct tg_session *session, int rc)
{
	size_t small = ROUND_DOWN(small_message - DATA_OVERHEAD, o.align);
	bool can_shrink = small >= HEADER_SIZE && small < ROUND_DOWN(session->cap - DATA_OVERHEAD, o.align);

	tg_link_pipeline(false);
	if (offset > o.before && !small_pieces) {
		large_ok = true;
	}
	if ((rc == -TRACEGALE_ERR_TIMEOUT || rc == -TRACEGALE_ERR_SEND) && session->detail != -ECANCELED && can_shrink &&
	    !small_pieces && !large_ok) {
		LOG_WRN("Update %u: a %u-byte piece never came whole; asking for %u bytes at a time until a restart",
			st.image_ref, (unsigned int)o.want, (unsigned int)small);
		small_pieces = true;
		/* On a new connection, since the old one may still be waiting for the rest of the piece. */
		(void)finish(0);
		o.work = WORK_REOPEN;
		return TG_STEP_REOPEN;
	}
	if (rc == -TRACEGALE_ERR_SERVER && !o.repeated &&
	    (session->detail == TG_WIRE_ERR_UNKNOWN_IMAGE || session->detail == TG_WIRE_ERR_BAD_OFFSET)) {
		/* The rollout changed during the download: ask what to do now, once. */
		o.repeated = true;
		(void)finish(0);
		return write_check(session);
	}
	if (rc != 0) {
		return finish(rc);
	}
	if (o.outcome != 0) {
		return end_update(session, o.outcome);
	}
	if (offset < st.total_len) {
		if (CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN > 0 && atomic_get(&paused) == 0 && st.phase == PHASE_DOWNLOADING) {
			LOG_INF("Update %u: %u of %u bytes. The rest comes at the next check-in", st.image_ref, offset, st.total_len);
		}
		return finish(0);
	}
	/* The whole image is in the slot. */
	o.work = WORK_VERIFY;
	hash_start(session, o.slot, o.start, st.total_len);
	return TG_STEP_AGAIN;
}

/* Hashes the image in the slot, and compares it with what was offered. */
static int verify_step(struct tg_session *session)
{
	uint8_t digest[TG_SHA256_SIZE];
	int rc;

	if (!may_write()) {
		/* What's in the slot now may be something else's. If updates are only paused, this starts again later. */
		return finish(0);
	}
	rc = hash_step(session, digest);
	if (rc == TG_STEP_AGAIN) {
		return rc;
	}
	if (rc != 0) {
		return end_update(session, TRACEGALE_UPDATE_STORAGE);
	}
	if (memcmp(digest, st.sha256, sizeof(digest)) != 0) {
		LOG_ERR("Update %u: what was downloaded isn't the image that was offered", st.image_ref);
		return end_update(session, TRACEGALE_UPDATE_DAMAGED);
	}
	/*
	 * The end of the slot is erased next, where MCUboot's request goes. Not what lies between the image and there: nothing
	 * reads it, and on a chip whose CPU stops during an erase, hundreds of pages in a row hold up the application, and the
	 * kernel's time with it, for long enough to miss a watchdog (found on an i.MX RT1062, 2026-12-16). Up to erased_to it's
	 * erased already, and may hold the image's end.
	 */
	o.work = WORK_INSTALL;
	o.erase_at = MAX(o.slot->fa_size > TRAILER_SIZE ? o.slot->fa_size - TRAILER_SIZE : 0, (size_t)erased_to);
	return TG_STEP_AGAIN;
}

/* Has MCUboot try the image at the next restart. Caller holds slot_lock. @return 0, or a negative tracegale_error. */
static int request_install(void)
{
#if defined(CONFIG_TRACEGALE_OTA_ENCRYPTED)
	uint8_t header[HEADER_SIZE];

	if (flash_area_read(o.slot, o.start, header, sizeof(header)) != 0 ||
	    (header_encrypted(header) && known_save(o.slot, o.start) != 0)) {
		return -TRACEGALE_ERR_STORAGE;
	}
#endif
	/* Asked for before it's recorded. If power is lost between the two, tg_ota_boot() still finds the new image
	 * running. The other order would report a failure for an image that was never tried.
	 */
	if (boot_request_upgrade(BOOT_UPGRADE_TEST) != 0) {
		return -TRACEGALE_ERR_STORAGE;
	}
	st.phase = PHASE_INSTALLING;
	(void)save();
	return 0;
}

/* Erases the end of the slot, a page at a time, then asks MCUboot to try the image. */
static int install_step(struct tg_session *session)
{
	int rc;

	k_mutex_lock(&slot_lock, K_FOREVER);
	if (!may_write() || st.phase != PHASE_DOWNLOADING) {
		/* Paused or abandoned meanwhile. */
		k_mutex_unlock(&slot_lock);
		return finish(0);
	}
	if (o.erase_at < o.slot->fa_size) {
		rc = erase_page(o.slot, &o.erase_at) != 0 ? -TRACEGALE_ERR_STORAGE : TG_STEP_AGAIN;
	} else {
		rc = request_install();
	}
	k_mutex_unlock(&slot_lock);
	if (rc == TG_STEP_AGAIN) {
		return rc;
	}
	if (rc != 0) {
		return end_update(session, TRACEGALE_UPDATE_STORAGE);
	}
	if (stack_least != UINT32_MAX) {
		LOG_INF("Update %u: downloaded and intact, with %u bytes of stack left at the least. It's installed at the next "
			"restart", st.image_ref, stack_least);
	} else {
		LOG_INF("Update %u: downloaded and intact. It's installed at the next restart", st.image_ref);
	}
	tg_event(TRACEGALE_EVENT_UPDATE_READY, 0, 0);
	return finish(0);
}

/* Records which image the slot is for. Caller holds slot_lock. @return 0, or a negative errno. */
static int record_offer(void)
{
	int rc;

	st.version = STATE_VERSION;
	st.phase = PHASE_DOWNLOADING;
	st.outcome = 0;
	st.failures = o.same ? st.failures : 0;
	st.image_ref = o.offer.image_ref;
	st.total_len = o.offer.total_len;
	memcpy(st.sha256, o.offer.sha256, sizeof(st.sha256));
	rc = save();
	if (rc != 0) {
		st.phase = PHASE_NONE;
	}
	return rc;
}

/* The flash is failing, so it can't be stored that this update did, but it still makes the next try wait. Nothing was recorded, so
 * there's no update to end.
 */
static int cannot_erase(struct tg_session *session)
{
	LOG_ERR("Update %u: can't erase the slot", o.offer.image_ref);
	st.streak = MIN(st.streak + 1, UINT8_MAX);
	wait_start(false);
	return decline(session, TRACEGALE_UPDATE_STORAGE);
}

/* Erases the start of the slot for a new image, then records which image it's for, and starts the download. */
static int begin_step(struct tg_session *session)
{
	int rc = -EPERM;
	bool ours;

	k_mutex_lock(&slot_lock, K_FOREVER);
	ours = may_write();
	if (ours) {
		rc = erase_ahead(o.slot, 1);
	}
	if (rc != 0) {
		k_mutex_unlock(&slot_lock);
		if (!ours) {
			/* Paused or given up meanwhile. Nothing is recorded, so it begins again when the server next offers it. */
			return finish(0);
		}
		return rc == TG_STEP_AGAIN ? rc : cannot_erase(session);
	}
	rc = record_offer();
	offset = 0;
	offset_known = true;
	tenth_logged = 0;
	stack_least = UINT32_MAX;
	k_mutex_unlock(&slot_lock);
	return rc == 0 ? download_start(session) : decline(session, TRACEGALE_UPDATE_STORAGE);
}

/* The slot is wanted for a new image. */
static int begin(struct tg_session *session)
{
	int rc = 0;

	k_mutex_lock(&slot_lock, K_FOREVER);
	if (!may_write()) {
		k_mutex_unlock(&slot_lock);
		return finish(0);
	}
	if (st.phase == PHASE_DOWNLOADING) {
		/* The record must stop describing the slot before the slot changes. */
		st.phase = PHASE_NONE;
		rc = save();
	}
	if (rc != 0) {
		k_mutex_unlock(&slot_lock);
		return decline(session, TRACEGALE_UPDATE_STORAGE);
	}
	LOG_INF("Update %u: %u bytes. Erasing the slot for it", o.offer.image_ref, o.offer.total_len);
	/* Every page, including pages that read as blank, since an erase that was cut short can leave such a page
	 * unreliable: the first part now, the rest just ahead of the download, so the device isn't held up for long.
	 */
	erased_to = 0;
	head.len = 0;
	o.erase_end = 0;
	rc = save_head();
	k_mutex_unlock(&slot_lock);
	if (rc != 0) {
		return cannot_erase(session);
	}
	o.work = WORK_BEGIN;
	return begin_step(session);
}

/* Hashes the running image, and declines an offer of the same one. The device decides this, not the server: it's the one that
 * knows what it runs.
 */
static int compare_step(struct tg_session *session)
{
	uint8_t digest[TG_SHA256_SIZE];
	int rc = hash_step(session, digest);

	if (rc == TG_STEP_AGAIN) {
		return rc;
	}
	if (rc == 0 && memcmp(digest, o.offer.sha256, sizeof(digest)) == 0) {
		return decline(session, TRACEGALE_UPDATE_INSTALLED);
	}
	return begin(session);
}

static int compare(struct tg_session *session)
{
#if defined(CONFIG_TRACEGALE_OTA_ENCRYPTED)
	uint8_t header[HEADER_SIZE];

	if (flash_area_read(o.running, 0, header, sizeof(header)) == 0 && header_encrypted(header)) {
		return running_is_known(o.running, o.offer.sha256, o.offer.total_len) ? decline(session, TRACEGALE_UPDATE_INSTALLED)
										      : begin(session);
	}
#endif
	if (o.offer.total_len > o.running->fa_size) {
		return begin(session);
	}
	o.work = WORK_COMPARE;
	hash_start(session, o.running, 0, o.offer.total_len);
	return compare_step(session);
}

/* The slot's data ends at offset: the download goes on there, unless something else has written to the slot. */
static int resume(struct tg_session *session)
{
	if (!head_intact(o.slot, o.start, session->buf, session->cap)) {
		LOG_WRN("Update %u: something else wrote to the slot since, so the download starts over", st.image_ref);
		return begin(session);
	}
	LOG_INF("Update %u: continuing at %u of %u bytes", st.image_ref, offset, st.total_len);
	return download_start(session);
}

/*
 * Finds how much of the image is in the slot, after a restart, a page at a time from the end. The slot was erased before the
 * download began, so everything after the last page with data in it is still blank. That last page may hold a write that a
 * power loss cut short, so it's erased and downloaded again, along with what a single write after it could have touched. Unless RAM
 * still says where the data ends: see spot.
 */
static int find_step(struct tg_session *session)
{
	struct flash_pages_info page;
	bool blank;
	int rc = 0;

	k_mutex_lock(&slot_lock, K_FOREVER);
	if (!may_write() || st.phase != PHASE_DOWNLOADING) {
		/* Paused or abandoned meanwhile. */
		k_mutex_unlock(&slot_lock);
		return finish(0);
	}
	if (o.work == WORK_FIND_ERASE) {
		rc = erase_page(o.slot, &o.erase_at);
	}
	k_mutex_unlock(&slot_lock);
	if (rc != 0) {
		return end_update(session, TRACEGALE_UPDATE_STORAGE);
	}
	if (o.work == WORK_FIND_ERASE && o.erase_at < o.erase_end) {
		return TG_STEP_AGAIN;
	}
	if (o.work == WORK_FIND_ERASE || o.blank_from == 0) {
		o.erase_end = 0;
		offset = o.blank_from > o.start ? o.blank_from - o.start : 0;
		offset_known = true;
		return resume(session);
	}
	if (flash_get_page_info_by_offs(flash_area_get_device(o.slot), o.slot->fa_off + o.blank_from - 1, &page) != 0 ||
	    page.start_offset < o.slot->fa_off || page.size == 0) {
		return end_update(session, TRACEGALE_UPDATE_STORAGE);
	}
	size_t begins = page.start_offset - o.slot->fa_off;

	if (is_blank(o.slot, begins, MIN(begins + page.size, o.slot->fa_size), session->buf, session->cap, &blank) != 0) {
		return end_update(session, TRACEGALE_UPDATE_STORAGE);
	}
	o.blank_from = begins;
	if (!blank && spot_in_page(begins, page.size, session->buf, session->cap, &offset)) {
		o.erase_end = 0;
		offset_known = true;
		return resume(session);
	}
	if (!blank) {
		o.erase_at = begins;
		o.erase_end = MIN(begins + page.size + session->cap, o.slot->fa_size);
		o.work = WORK_FIND_ERASE;
	}
	return TG_STEP_AGAIN;
}

/* An offer: declines it, continues its download, or begins it. */
static int take(struct tg_session *session)
{
	bool resumes;

	o.outcome = 0;
	o.same = st.version == STATE_VERSION && memcmp(o.offer.sha256, st.sha256, sizeof(st.sha256)) == 0;
	resumes = o.same && st.phase == PHASE_DOWNLOADING && st.total_len == o.offer.total_len;
	if (o.offer.kind != 0) {
		return decline(session, TRACEGALE_UPDATE_UNSUPPORTED_KIND);
	}
	if (o.same && !resumes && st.failures >= CONFIG_TRACEGALE_OTA_MAX_ATTEMPTS) {
		LOG_WRN("Update %u: this image already failed here, so it's declined", o.offer.image_ref);
		return decline(session, st.outcome);
	}
	if (flash_area_open(SLOT_RUNNING, &o.running) != 0 || flash_area_open(SLOT_UPDATE, &o.slot) != 0) {
		return decline(session, TRACEGALE_UPDATE_STORAGE);
	}
	o.start = slot_start();
	o.align = MAX(flash_area_align(o.slot), 1U);
	size_t room = o.slot->fa_size > o.start ? o.slot->fa_size - o.start : 0;

	if (o.offer.total_len < HEADER_SIZE) {
		return decline(session, TRACEGALE_UPDATE_NOT_AN_IMAGE);
	}
	if (o.offer.total_len > room || ROUND_UP(o.offer.total_len, o.align) > room) {
		return decline(session, TRACEGALE_UPDATE_TOO_LARGE);
	}
	if (!resumes) {
		if (held()) {
			LOG_INF("Update %u: waiting a while after the last failed update", o.offer.image_ref);
			return finish(0);
		}
		return compare(session);
	}
	if (st.image_ref != o.offer.image_ref) {
		/* The same image under a new rollout. */
		st.image_ref = o.offer.image_ref;
		(void)save();
	}
	if (offset_known) {
		return resume(session);
	}
	/* Past what was erased for this download, the slot holds whatever was there before. */
	o.blank_from = MIN(o.start + st.total_len, erased_to);
	o.work = WORK_FIND;
	return find_step(session);
}

/* The server's answer to the question whether there's an update. */
static int offer_step(struct tg_session *session)
{
	bool offered;
	int rc = read_offer(session, &offered);

	if (refused_for_good(rc, session->detail)) {
		LOG_WRN("Server refused to say whether there's an update: error %d", session->detail);
		return TG_STEP_DONE;
	}
	return rc != 0 || !offered ? rc : take(session);
}

/* The service's turn: reports the last update, or asks for one. */
static int ota_start(struct tg_session *session)
{
	/* An attempt can end at any step, so the last one may have left something open. */
	(void)finish(0);
	o.erase_end = 0;
	o.repeated = false;
	o.given_up = false;
	if (session->cap <= DATA_OVERHEAD + HEADER_SIZE) {
		return TG_STEP_DONE;
	}
	if (st.phase == PHASE_RESULT) {
		/* Only this, in this check-in. A failed image is then not downloaded again straight away. */
		return send_result(session);
	}
	if (st.phase == PHASE_INSTALLING || st.phase == PHASE_TESTING || others_trial || atomic_get(&paused) != 0 ||
	    (session->pending & TG_PENDING_UPDATE) == 0U) {
		/* An unfinished download stays as it is. It continues when the server offers the same image again. */
		return TG_STEP_DONE;
	}
	if (st.phase != PHASE_DOWNLOADING && held()) {
		return TG_STEP_DONE;
	}
	return write_check(session);
}

#if defined(CONFIG_ZTEST)
void tg_ota_test_small_message(size_t size)
{
	small_message = size;
}

void tg_ota_test_forget_pieces(void)
{
	small_pieces = false;
	large_ok = false;
}

void tg_ota_test_spot(bool writing)
{
	if (writing) {
		spot_keep(true);
	} else {
		spot.magic = 0;
	}
}
#endif

void tg_ota_connected(void)
{
	if (st.phase != PHASE_TESTING && !others_trial) {
		return;
	}
#if defined(CONFIG_TRACEGALE_OTA_CONFIRM)
	/* This image started, joined the network and reached the server, so it can be replaced again if it's bad. */
	if (!boot_is_img_confirmed() && boot_write_img_confirmed() != 0) {
		LOG_ERR("Can't confirm the update");
	}
#endif
	if (boot_is_img_confirmed()) {
		LOG_INF("Update %u: confirmed, so this image stays", trial_ref());
		if (others_trial) {
			others_trial = false;
		} else {
			conclude(TRACEGALE_UPDATE_INSTALLED);
		}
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
static bool on_trial(void)
{
	return (st.phase == PHASE_TESTING || others_trial) && !boot_is_img_confirmed();
}

static void revert(struct k_work *work)
{
	if (!on_trial()) {
		return;
	}
	/* A device that isn't provisioned can't check in, which says nothing about the image that another updater installed. */
	if (!others_trial || tg_store_ready()) {
		LOG_ERR("Update %u: not confirmed after %d s. Restarting, so the bootloader brings the previous image back",
			trial_ref(), CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S);
		tracegale_update_restart(TRACEGALE_RESTART_REVERT);
	}
	/* Still here: the application put it off, so it's asked again later. */
	(void)k_work_reschedule(k_work_delayable_from_work(work), K_SECONDS(REVERT_AGAIN_S));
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
#if defined(CONFIG_ZTEST)
	/* As a restart leaves it, which only a test's device needs told. */
	memset(&o, 0, sizeof(o));
#endif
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
	others_trial = st.phase != PHASE_TESTING && mcuboot_swap_type() == BOOT_SWAP_TYPE_REVERT;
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
	if (!trial_started && on_trial()) {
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
	/* Whatever the service is in the middle of, it writes nothing more. */
	o.given_up = true;
	if (st.phase == PHASE_INSTALLING) {
		/* MCUboot was asked to try it. Erasing the slot's last page takes the request back. */
		if (flash_area_open(SLOT_UPDATE, &slot) != 0) {
			rc = -TRACEGALE_ERR_STORAGE;
		} else {
			size_t last = slot->fa_size - 1;

			rc = erase_page(slot, &last);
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

enum tracegale_update_result tg_ota_ended(void)
{
	return st.phase == PHASE_RESULT ? (enum tracegale_update_result)st.outcome : TRACEGALE_UPDATE_NO_RESULT;
}

void tg_ota_status(struct tracegale_status *out)
{
	out->update_state = others_trial && st.phase == PHASE_NONE ? TRACEGALE_UPDATE_TESTING : (enum tracegale_update_state)st.phase;
	out->update_result = (enum tracegale_update_result)st.outcome;
	out->update_total = st.phase == PHASE_DOWNLOADING || st.phase == PHASE_INSTALLING ? st.total_len : 0;
	out->update_offset = 0;
	if (st.phase == PHASE_INSTALLING) {
		out->update_offset = st.total_len;
	} else if (st.phase == PHASE_DOWNLOADING && offset_known) {
		out->update_offset = offset;
	}
}

static int ota_step(struct tg_session *session, enum tg_event event)
{
	if (event == TG_EVENT_START) {
		return ota_start(session);
	}
	if (event == TG_EVENT_LOST) {
		return o.work == WORK_PIECES ? download_ended(session, session->rc) : finish(session->rc);
	}
	switch (o.work) {
	case WORK_CHECK:
		return offer_step(session);
	case WORK_RESULT:
	case WORK_DECLINE:
		return outcome_answered(session);
	case WORK_FIND:
	case WORK_FIND_ERASE:
		return find_step(session);
	case WORK_COMPARE:
		return compare_step(session);
	case WORK_BEGIN:
		return begin_step(session);
	case WORK_PIECES:
		return event == TG_EVENT_REPLY ? piece_step(session) : next_piece(session);
	case WORK_ERASE:
		return store_step(session);
	case WORK_VERIFY:
		return verify_step(session);
	case WORK_INSTALL:
		return install_step(session);
	default:
		return ota_start(session);
	}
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
		  .flags = TG_SERVICE_AFTER_LOST_REPORT | TG_SERVICE_SHOWS_ID | TG_SERVICE_MENDS, .step = ota_step, .checked_in = ota_checked_in,
		  .closed = tg_ota_closed);
