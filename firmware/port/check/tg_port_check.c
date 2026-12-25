/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tries every function of a port, on the device itself, and says what's wrong. Add this file to a build for testing, and call
 * tg_port_check() once what the port needs is running. Run it twice, with a power cut in between: some checks compare two starts.
 */

#include <errno.h>
#include <string.h>

#include <tracegale/port.h>
#include <tracegale/tracegale.h>

#define NAME_COUNT "tracegale/chk_count"
#define NAME_VALUE "tracegale/chk_value12345"

static int wrong;

#define SAY(...) tg_port_log(3, __VA_ARGS__)
/* One check, with what it means if it fails. */
#define CHECK(ok, ...)                                                                                                          \
	do {                                                                                                                    \
		if (!(ok)) {                                                                                                    \
			wrong++;                                                                                                \
			tg_port_log(1, "WRONG: " __VA_ARGS__);                                                                  \
		}                                                                                                               \
	} while (0)

static void check_time(void)
{
	int64_t started = tg_port_uptime_ms(), last = started, now;
	bool back = false;

	for (int i = 0; i < 10000; i++) {
		now = tg_port_uptime_ms();
		back = back || now < last;
		last = now;
	}
	CHECK(!back, "tg_port_uptime_ms() went back");
	started = tg_port_uptime_ms();
	tg_port_sleep_ms(200);
	now = tg_port_uptime_ms() - started;
	/* A little less, for a clock of whole ticks. */
	CHECK(now >= 180 && now <= 400, "tg_port_sleep_ms(200) took %ld ms by tg_port_uptime_ms()", (long)now);
	SAY("time: checked");
}

static void check_random(void)
{
	uint32_t first = tg_port_random();
	int same = 0;

	for (int i = 0; i < 16; i++) {
		same += tg_port_random() == first;
	}
	CHECK(same < 3, "tg_port_random() repeats itself");
	SAY("random: checked. Compare two starts: this one began with %08lx, and it has to differ each time", (unsigned long)first);
}

static void check_critical(void)
{
	unsigned int outer = tg_port_critical_begin();
	unsigned int inner = tg_port_critical_begin();
	int64_t before;

	tg_port_critical_end(inner);
	tg_port_critical_end(outer);
	/* If interrupts stayed off, most clocks stand still from here on, and this never returns. */
	before = tg_port_uptime_ms();
	tg_port_sleep_ms(20);
	CHECK(tg_port_uptime_ms() > before, "time stands still after tg_port_critical_end()");
	SAY("critical sections: checked");
}

#if TRACEGALE_PORT_THREADS
static void check_threads(void)
{
	void *mutex = NULL;

	CHECK(tg_port_mutex_lock(&mutex, -1) == 0, "tg_port_mutex_lock() of a new mutex");
	CHECK(tg_port_mutex_lock(&mutex, 0) == 0, "the thread that has a mutex has to be able to lock it again");
	tg_port_mutex_unlock(&mutex);
	tg_port_mutex_unlock(&mutex);
	CHECK(tg_port_mutex_lock(&mutex, 0) == 0, "a mutex unlocked as often as locked has to be free");
	tg_port_mutex_unlock(&mutex);
	CHECK(tg_port_thread() != NULL && tg_port_thread() == tg_port_thread(), "tg_port_thread() has to name this thread, always the same");
	SAY("threads: checked, from this one");
}
#endif

#if defined(CONFIG_SETTINGS)
static uint8_t value[CONFIG_TRACEGALE_CRED_MAX_SIZE], back[CONFIG_TRACEGALE_CRED_MAX_SIZE];

/* Writes a value of this length, and reads it back. */
static bool keeps(size_t len, uint8_t seed)
{
	for (size_t i = 0; i < len; i++) {
		value[i] = (uint8_t)(seed + i * 7);
	}
	memset(back, 0, sizeof(back));
	return tg_port_storage_write(NAME_VALUE, value, len) == 0 && tg_port_storage_read(NAME_VALUE, back, sizeof(back)) == (int)len &&
	       memcmp(value, back, len) == 0;
}

static void check_storage(void)
{
	uint32_t count = 0;
	bool all = true;

	CHECK(keeps(1, 1), "storage doesn't give back a value of 1 byte");
	CHECK(keeps(sizeof(value), 2), "storage doesn't give back a value of %u bytes, the largest credential", (unsigned int)sizeof(value));
	CHECK(keeps(32, 3), "storage doesn't give back a shorter value written over a longer one");
	CHECK(tg_port_storage_read(NAME_VALUE, NULL, 0) == 32, "tg_port_storage_read() with no room has to return the value's length");
	memset(back, 0xaa, sizeof(back));
	CHECK(tg_port_storage_read(NAME_VALUE, back, 5) == 32 && memcmp(value, back, 5) == 0 && back[5] == 0xaa,
	      "tg_port_storage_read() with room for 5 bytes has to give those, no more, and return the length");
	CHECK(tg_port_storage_delete(NAME_VALUE) == 0, "tg_port_storage_delete()");
	CHECK(tg_port_storage_read(NAME_VALUE, back, sizeof(back)) < 0, "a deleted value can still be read");
	CHECK(tg_port_storage_delete(NAME_VALUE) == 0, "deleting what isn't there has to succeed");
	/* More than most storage has room for, so it has to clean up. */
	for (int i = 0; i < 100 && all; i++) {
		all = keeps(256, (uint8_t)i);
	}
	CHECK(all, "storage fails after many writes: old values have to make room");
	(void)tg_port_storage_delete(NAME_VALUE);

	if (tg_port_storage_read(NAME_COUNT, &count, sizeof(count)) != sizeof(count)) {
		count = 0;
	}
	count++;
	CHECK(tg_port_storage_write(NAME_COUNT, &count, sizeof(count)) == 0, "storage doesn't take a second value");
	SAY("storage: checked. Compare two starts: this is number %lu, and it has to go up each time", (unsigned long)count);
}
#endif

#if defined(CONFIG_TRACEGALE_OTA)
/* Uses the last page of the update slot, which holds nothing while no update is under way. */
static void check_slots(void)
{
	static uint8_t block[256], got[256];
	size_t size = tg_port_slot_size(TG_PORT_SLOT_UPDATE), align = tg_port_slot_align(), start = 0, page = 0, pages = 0;
	int64_t began, took;
	bool whole = true, blank = true;

	CHECK(tg_port_slot_size(TG_PORT_SLOT_RUNNING) > 0 && size > 0, "tg_port_slot_size() is 0");
	CHECK(align > 0 && align <= 32 && (align & (align - 1)) == 0, "tg_port_slot_align() is %u, not a power of 2 up to 32", (unsigned int)align);
	if (!tg_port_confirmed()) {
		SAY("slots: not checked, because the running image isn't confirmed, and the update slot has the one to go back to");
		return;
	}
	for (size_t at = 0; at < size && whole; at += page, pages++) {
		whole = tg_port_slot_page(TG_PORT_SLOT_UPDATE, at, &start, &page) == 0 && start == at && page > 0 && start + page <= size;
		if (whole && page > 1) {
			size_t same_start = 0, same_size = 0;

			whole = tg_port_slot_page(TG_PORT_SLOT_UPDATE, at + page - 1, &same_start, &same_size) == 0 && same_start == start &&
				same_size == page;
		}
	}
	CHECK(whole, "tg_port_slot_page() has to give the page around a place, and the pages have to fill the slot: see %u", (unsigned int)start);
	if (!whole || size == 0 || align == 0 || page < sizeof(block)) {
		return;
	}
	began = tg_port_uptime_ms();
	CHECK(tg_port_slot_erase(TG_PORT_SLOT_UPDATE, start, page) == 0, "tg_port_slot_erase()");
	took = tg_port_uptime_ms() - began;
	CHECK(tg_port_slot_read(TG_PORT_SLOT_UPDATE, start, got, sizeof(got)) == 0, "tg_port_slot_read()");
	for (size_t i = 0; i < sizeof(got); i++) {
		blank = blank && got[i] == 0xff;
		block[i] = (uint8_t)(i * 5 + 1);
	}
	CHECK(blank, "an erased page doesn't read as 0xff");
	/* The smallest write, at the first place it can't share with the one before it, and then the rest. */
	CHECK(tg_port_slot_write(TG_PORT_SLOT_UPDATE, start, block, align) == 0 &&
		      tg_port_slot_write(TG_PORT_SLOT_UPDATE, start + align, &block[align], sizeof(block) - align) == 0,
	      "tg_port_slot_write() of %u bytes, and of the rest after them", (unsigned int)align);
	CHECK(tg_port_slot_read(TG_PORT_SLOT_UPDATE, start, got, sizeof(got)) == 0 && memcmp(got, block, sizeof(got)) == 0,
	      "a slot doesn't give back what was written");
	CHECK(tg_port_slot_read(TG_PORT_SLOT_UPDATE, start + 3, got, 5) == 0 && memcmp(got, &block[3], 5) == 0,
	      "tg_port_slot_read() has to take any place and length");
	CHECK(tg_port_slot_read(TG_PORT_SLOT_UPDATE, size - 1, got, 2) != 0, "reading past a slot's end has to fail");
	CHECK(tg_port_slot_erase(TG_PORT_SLOT_UPDATE, start, page) == 0, "tg_port_slot_erase() of a written page");
	SAY("slots: checked, %u pages. Erasing one took %ld ms, which is the longest that an update holds up the loop", (unsigned int)pages,
	    (long)took);
}
#endif

static void check_identity(void)
{
	const uint8_t *id = NULL;
	size_t len = tg_port_build_id(&id);

	CHECK(len != 1 && len <= 32 && (len == 0 || id != NULL), "tg_port_build_id() gave %u bytes at %p", (unsigned int)len, (const void *)id);
	if (len == 0) {
		SAY("build ID: none, so the server can't find this image's symbol file");
	} else if (len > 1 && id != NULL) {
		SAY("build ID: %u bytes, from %02x%02x. Compare it with the image's, from readelf -n", (unsigned int)len, id[0], id[1]);
	}
#if defined(CONFIG_TRACEGALE_ENROLL)
	uint8_t device[32];
	int got = tg_port_device_id(device, sizeof(device));

	CHECK(got <= (int)sizeof(device), "tg_port_device_id() returned more than there's room for");
	if (got > 0) {
		SAY("serial number: %d bytes, from %02x. It has to differ on each device, and never change", got, device[0]);
	} else {
		SAY("serial number: none, so Tracegale makes a random one and keeps it");
	}
#endif
}

int tg_port_check(void)
{
	wrong = 0;
#if defined(CONFIG_TRACEGALE_CRASH) || defined(CONFIG_TRACEGALE_METRICS) || defined(CONFIG_TRACEGALE_LOGS) || defined(CONFIG_TRACEGALE_OTA)
	CHECK(tg_port_list_tg_service != NULL, "the start-up code has to run constructors before main(), as __libc_init_array() does");
#endif
	check_time();
	check_random();
	check_critical();
#if TRACEGALE_PORT_THREADS
	check_threads();
#endif
#if defined(CONFIG_SETTINGS)
	check_storage();
#endif
#if defined(CONFIG_TRACEGALE_OTA)
	check_slots();
#endif
	check_identity();
	if (wrong == 0) {
		SAY("The port passed. What's left is a check-in with a server, and a wrong server, which has to be refused");
	} else {
		tg_port_log(1, "%d checks of the port failed", wrong);
	}
	return wrong;
}
