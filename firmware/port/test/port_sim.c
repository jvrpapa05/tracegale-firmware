/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A port to nothing at all, for the tests: a clock that moves only when something waits, storage and flash in memory, and flash
 * that behaves as the real kind does. It can be written once between two erases, and only in whole blocks.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tg_names.h>
#include <tracegale/port.h>

static int64_t now_ms = 1000;

/* How long the device has been running when the tests begin. After 49.7 days, a clock of 32 bits in milliseconds starts again from 0. */
void tg_sim_uptime(int64_t ms)
{
	now_ms = ms;
}

/* For flash that takes its time, as CONFIG_FLASH_SIMULATOR_ has it on Zephyr. */
static int64_t now_us;
/* Critical sections, one within another, during which the clock stands still. */
static unsigned int depth;
static int64_t stopped_at;

/* What check.c has this port do wrong, for firmware/port/check to find. */
const char *const tg_sim_mistakes[] = {
	"the clock goes back now and then",
	"sleeping takes no time",
	"random numbers repeat",
	"a critical section never ends",
	"a value written over a longer one keeps its length",
	"values are cut at 255 bytes",
	"a value is read without regard to the room",
	"a deleted value stays",
	"deleting what isn't there fails",
	"storage fills up",
#if defined(CONFIG_TRACEGALE_OTA)
	"an erased page isn't blank",
	"pages are twice as large as they say",
	"a write leaves its last byte out",
	"writes are of 64 bytes only",
	"a read past the end succeeds",
#endif
	NULL,
};
static const char *mistake;

static bool wrongly(const char *what)
{
	return mistake != NULL && strcmp(mistake, what) == 0;
}

void tg_sim_mistake(const char *what)
{
	mistake = what;
	depth = 0;
}

int64_t tg_port_uptime_ms(void)
{
	static int calls;

	if (depth > 0) {
		return stopped_at;
	}
	return now_ms + now_us / 1000 - (wrongly("the clock goes back now and then") && ++calls % 1000 == 0 ? 5 : 0);
}

/* What Tracegale has put off until later happens on time in between, as it does where a loop calls tracegale_run_engine(). */
void tg_port_sleep_ms(uint32_t ms)
{
	uint32_t next = tg_work_run();

	if (wrongly("sleeping takes no time")) {
		return;
	}
	while (ms > 0) {
		uint32_t step = MIN(ms, MAX(next, 1));

		now_ms += step;
		ms -= step;
		next = tg_work_run();
	}
}

uint32_t tg_port_random(void)
{
	static uint32_t state = 2463534242U;

	if (wrongly("random numbers repeat")) {
		return 4;
	}
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return state;
}

unsigned int tg_port_critical_begin(void)
{
	if (depth == 0) {
		stopped_at = tg_port_uptime_ms();
	}
	return depth++;
}

void tg_port_critical_end(unsigned int state)
{
	depth = wrongly("a critical section never ends") ? 1 : state;
}

void tg_port_log(int level, const char *format, ...)
{
	va_list args;

	if (getenv("TG_LOG") == NULL) {
		return;
	}
	printf("[%lld] <%d> ", (long long)tg_port_uptime_ms(), level);
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	printf("\n");
}

__attribute__((weak)) void tg_port_restart(void)
{
	printf("restart\n");
	exit(1);
}

uint32_t tg_port_reset_reason(void)
{
	return 1;
}

size_t tg_port_build_id(const uint8_t **id)
{
	static const uint8_t build[20] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

	*id = build;
	return sizeof(build);
}

/* --- Storage --- */

static struct {
	char name[32];
	uint8_t data[2048];
	size_t len;
} values[24];

int tg_port_storage_write(const char *name, const void *data, size_t len)
{
	static int writes;
	int free_at = -1;

	if (wrongly("storage fills up") && ++writes > 50) {
		return -ENOSPC;
	}
	if (wrongly("values are cut at 255 bytes")) {
		len = MIN(len, 255);
	}
	if (len > sizeof(values[0].data) || strlen(name) >= sizeof(values[0].name)) {
		return -EINVAL;
	}
	for (int i = 0; i < (int)ARRAY_SIZE(values); i++) {
		if (strcmp(values[i].name, name) == 0) {
			free_at = i;
			break;
		}
		if (free_at < 0 && values[i].name[0] == '\0') {
			free_at = i;
		}
	}
	if (free_at < 0) {
		return -ENOSPC;
	}
	strcpy(values[free_at].name, name);
	memcpy(values[free_at].data, data, len);
	values[free_at].len = wrongly("a value written over a longer one keeps its length") ? MAX(len, values[free_at].len) : len;
	return 0;
}

int tg_port_storage_read(const char *name, void *data, size_t cap)
{
	for (size_t i = 0; i < ARRAY_SIZE(values); i++) {
		if (values[i].name[0] != '\0' && strcmp(values[i].name, name) == 0) {
			if (cap > 0) {
				memcpy(data, values[i].data, wrongly("a value is read without regard to the room") ? values[i].len : MIN(cap, values[i].len));
			}
			return (int)values[i].len;
		}
	}
	return -ENOENT;
}

int tg_port_storage_delete(const char *name)
{
	int deleted = 0;

	for (size_t i = 0; i < ARRAY_SIZE(values); i++) {
		if (strcmp(values[i].name, name) == 0) {
			deleted++;
			if (!wrongly("a deleted value stays")) {
				memset(&values[i], 0, sizeof(values[i]));
			}
		}
	}
	return deleted == 0 && wrongly("deleting what isn't there fails") ? -ENOENT : 0;
}

/* --- Flash --- */

#if defined(CONFIG_TRACEGALE_OTA)
#define PAGE_SIZE 4096
#define SLOT_SIZE (TG_SIM_SLOT_PAGES * PAGE_SIZE)
#define WRITE_BLOCK 8

static uint8_t slots[2][SLOT_SIZE];

/* Where MCUboot's requests and answers are, from a slot's end, as its documentation gives them: tests/ota's stand-in for it reads
 * and writes them there.
 */
#define FROM_END_MAGIC    16
#define FROM_END_IMAGE_OK (FROM_END_MAGIC + WRITE_BLOCK)
static const uint8_t magic[] = {0x77, 0xc2, 0x95, 0xf3, 0x60, 0xd2, 0xef, 0x7f, 0x35, 0x52, 0x50, 0x0f, 0x2c, 0xb6, 0x79, 0x80};

size_t tg_port_slot_size(enum tg_port_slot slot)
{
	(void)slot;
	return SLOT_SIZE;
}

size_t tg_port_slot_align(void)
{
	return WRITE_BLOCK;
}

int tg_port_slot_page(enum tg_port_slot slot, size_t at, size_t *start, size_t *size)
{
	(void)slot;
	/* Larger than erasing one takes. */
	*size = wrongly("pages are twice as large as they say") ? 2 * PAGE_SIZE : PAGE_SIZE;
	*start = at / PAGE_SIZE * PAGE_SIZE;
	return at < SLOT_SIZE ? 0 : -EINVAL;
}

int tg_port_slot_read(enum tg_port_slot slot, size_t at, void *data, size_t len)
{
	if (wrongly("a read past the end succeeds") && at < SLOT_SIZE) {
		len = MIN(len, SLOT_SIZE - at);
	}
	if (at > SLOT_SIZE || len > SLOT_SIZE - at) {
		return -EINVAL;
	}
	memcpy(data, &slots[slot][at], len);
	return 0;
}

int tg_port_slot_write(enum tg_port_slot slot, size_t at, const void *data, size_t len)
{
	const uint8_t *from = data;

	if (at > SLOT_SIZE || len > SLOT_SIZE - at || at % WRITE_BLOCK != 0 || len % WRITE_BLOCK != 0 ||
	    (wrongly("writes are of 64 bytes only") && len != 64)) {
		return -EINVAL;
	}
	for (size_t i = 0; i < len; i++) {
		if (slots[slot][at + i] != 0xff) {
			printf("written twice at %zu of slot %d\n", at + i, slot);
			return -EIO;
		}
	}
	memcpy(&slots[slot][at], from, len - wrongly("a write leaves its last byte out"));
	now_us += CONFIG_FLASH_SIMULATOR_MIN_WRITE_TIME_US * (int64_t)(len / WRITE_BLOCK);
	return 0;
}

int tg_port_slot_erase(enum tg_port_slot slot, size_t at, size_t len)
{
	if (at % PAGE_SIZE != 0 || len % PAGE_SIZE != 0 || at > SLOT_SIZE || len > SLOT_SIZE - at) {
		return -EINVAL;
	}
	memset(&slots[slot][at], wrongly("an erased page isn't blank") ? 0 : 0xff, len);
	now_us += CONFIG_FLASH_SIMULATOR_MIN_ERASE_TIME_US * (int64_t)(len / PAGE_SIZE);
	return 0;
}

int tg_port_install_request(void)
{
	return tg_port_slot_write(TG_PORT_SLOT_UPDATE, SLOT_SIZE - FROM_END_MAGIC, magic, sizeof(magic));
}

bool tg_port_confirmed(void)
{
	const uint8_t *slot = slots[TG_PORT_SLOT_RUNNING];

	/* An image without MCUboot's mark at its end was never on trial. */
	return memcmp(&slot[SLOT_SIZE - FROM_END_MAGIC], magic, sizeof(magic)) != 0 || slot[SLOT_SIZE - FROM_END_IMAGE_OK] == 1;
}

int tg_port_confirm(void)
{
	static const uint8_t ok[WRITE_BLOCK] = {1, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

	return tg_port_confirmed() ? 0 : tg_port_slot_write(TG_PORT_SLOT_RUNNING, SLOT_SIZE - FROM_END_IMAGE_OK, ok, sizeof(ok));
}
#endif

/* --- A crash, kept --- */

#if defined(CONFIG_TRACEGALE_CRASH)
static uint8_t crash[4096];
static size_t crash_len;

/* Adds a memory block of 8 random bytes, by which two crashes always differ. */
void tg_sim_crash(const uint8_t *data, size_t len)
{
	static const uint8_t mark_head[3] = {'M', 1, 0};

	memcpy(crash, data, len);
	memcpy(&crash[len], mark_head, sizeof(mark_head));
	memset(&crash[len + sizeof(mark_head)], 0, 2 * sizeof(void *));
	crash[len + sizeof(mark_head) + sizeof(void *)] = 8;
	crash_len = len + sizeof(mark_head) + 2 * sizeof(void *) + 8;
	for (size_t i = 1; i <= 8; i++) {
		crash[crash_len - i] = (uint8_t)tg_port_random();
	}
}

size_t tg_port_crash_size(void)
{
	return crash_len;
}

int tg_port_crash_read(size_t at, void *data, size_t len)
{
	if (at > crash_len || len > crash_len - at) {
		return -EINVAL;
	}
	memcpy(data, &crash[at], len);
	return 0;
}

void tg_port_crash_erase(void)
{
	crash_len = 0;
}

size_t tg_port_crash_build_id(uint8_t *id, size_t cap)
{
	const uint8_t *own;
	size_t len = MIN(tg_port_build_id(&own), cap);

	memcpy(id, own, len);
	return len;
}
#endif
