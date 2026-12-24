/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A Zephyr log backend that keeps records in a RAM buffer, and sends them with LOGS at each check-in.
 *
 * The buffer holds records one after another, never split. When a record doesn't fit at the end, the rest of the end is left
 * empty and the record goes at the start, if the oldest records have left room there. When the buffer is full, the oldest
 * records go, and are counted as dropped. While a message is on its way, the records in it stay put: a record that arrives
 * then and finds no room is the one dropped. So sending needs the lock only for moments, never for a whole message.
 *
 * With CONFIG_TRACEGALE_LOGS_KEEP, the buffer and its state are in RAM that a reset leaves alone, sealed with a checksum after
 * each change. At start-up, records still there from the boot before are kept, if the seal and every record check out, and
 * go first, under that boot's ID, so the lines just before a crash, a watchdog or a software reset still reach the server.
 * Each record holds its module's name itself, not a pointer into the firmware, which may have changed by then.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/logging/log_msg.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/cbprintf.h>
#include <zephyr/init.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include <tracegale/tracegale.h>

#include "ack.h"
#include "logs.h"
#include "service.h"
#include "wire.h"

#define CAPACITY       CONFIG_TRACEGALE_LOGS_BUFFER_SIZE
#define MAX_RECORDS    256U
#define MAX_MODULE     32U
#define MAX_MESSAGES   CONFIG_TRACEGALE_LOGS_MESSAGES_PER_CHECK_IN
/* The outer array, version, type, an ID of up to 5 bytes, and the body's map. */
#define ENVELOPE_SIZE  9U

struct record {
	uint32_t seq;
	/* Bytes from this header to the next record. */
	uint16_t size;
	uint8_t level;
	/* The text's length, after the module's name, which takes the first mlen bytes. */
	uint8_t len;
	uint64_t uptime_ms;
	uint8_t mlen;
	char text[];
};

#define KEEP_MAGIC 0x474c4754u /* "TGLG" */

struct buffer {
	uint32_t magic;
	/* Of the fields from head up to the ring. */
	uint32_t crc;
	/* The oldest record, where the next goes, and how many there are. */
	uint32_t head, tail;
	uint32_t count;
	/* Set when records continue from the start of the buffer, with the end unused from wrap_at. */
	uint32_t wrapped;
	uint32_t wrap_at;
	uint32_t next_seq;
	uint32_t dropped;
	/* This boot's ID, set at the first send. */
	uint32_t boot;
	/* The oldest records can be from the boot before, kept through a reset: how many, and that boot's ID. */
	uint32_t earlier;
	uint32_t earlier_boot;
	uint8_t ring[CAPACITY] __aligned(8);
};

#if defined(CONFIG_TRACEGALE_LOGS_KEEP)
static __noinit struct buffer b;
#else
static struct buffer b;
#endif
static struct k_spinlock lock;
static uint32_t sent;
static bool sending;

static uint32_t seal_crc(void)
{
	return crc32_ieee((const uint8_t *)&b.head, offsetof(struct buffer, ring) - offsetof(struct buffer, head));
}

/* After every change to the state, with the lock held, so a reset finds it whole or not at all. */
static void seal(void)
{
	if (IS_ENABLED(CONFIG_TRACEGALE_LOGS_KEEP)) {
		b.magic = KEEP_MAGIC;
		b.crc = seal_crc();
	}
}

static struct record *at(size_t pos)
{
	return (struct record *)&b.ring[pos];
}

static size_t after(size_t pos)
{
	pos += at(pos)->size;
	return b.wrapped && pos == b.wrap_at ? 0 : pos;
}

static void forget_oldest(void)
{
	b.head += at(b.head)->size;
	if (b.wrapped && b.head == b.wrap_at) {
		b.head = 0;
		b.wrapped = false;
	}
	b.count--;
	if (b.earlier > 0) {
		b.earlier--;
	}
	if (b.count == 0) {
		b.head = b.tail = 0;
		b.wrapped = false;
	}
}

/* Where a record of this size can go, or -1. */
static int room_for(size_t size)
{
	if (b.count == 0) {
		b.head = b.tail = 0;
		b.wrapped = false;
		return 0;
	}
	if (b.wrapped) {
		return b.head - b.tail >= size ? (int)b.tail : -1;
	}
	if (CAPACITY - b.tail >= size) {
		return b.tail;
	}
	if (b.head >= size) {
		b.wrapped = true;
		b.wrap_at = b.tail;
		b.tail = 0;
		return 0;
	}
	return -1;
}

/* Only printable ASCII is kept, so the text is always valid UTF-8 and can't move a terminal's cursor. */
static char clean(char c)
{
	return (c >= 0x20 && c < 0x7f) ? c : '?';
}

static size_t module_len(const char *module);

/* The bytes a record takes in the buffer. */
static size_t stored_size(size_t mlen, size_t len)
{
	return ROUND_UP(sizeof(struct record) + mlen + len, 8);
}

void tg_logs_add(uint8_t level, const char *module, const char *text, size_t len)
{
	size_t size, mlen;
	k_spinlock_key_t key;
	int pos;

	while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r')) {
		len--;
	}
	len = MIN(len, CONFIG_TRACEGALE_LOGS_LINE_MAX);
	module = module != NULL ? module : "";
	mlen = module_len(module);
	size = stored_size(mlen, len);
	key = k_spin_lock(&lock);
	while ((pos = room_for(size)) < 0) {
		if (sending) {
			/* The records on their way stay. This one goes instead. */
			b.dropped++;
			seal();
			k_spin_unlock(&lock, key);
			return;
		}
		forget_oldest();
		b.dropped++;
	}
	struct record *r = at(pos);

	r->seq = b.next_seq++;
	r->size = size;
	r->level = level;
	r->len = len;
	r->uptime_ms = k_uptime_get();
	r->mlen = mlen;
	for (size_t i = 0; i < mlen; i++) {
		r->text[i] = clean(module[i]);
	}
	for (size_t i = 0; i < len; i++) {
		r->text[mlen + i] = clean(text[i]);
	}
	b.tail = pos + size;
	b.count++;
	seal();
	k_spin_unlock(&lock, key);
}

void tg_logs_reset(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	b.head = b.tail = 0;
	b.count = 0;
	b.wrapped = false;
	b.next_seq = 0;
	b.dropped = 0;
	b.earlier = 0;
	sent = 0;
	sending = false;
	seal();
	k_spin_unlock(&lock, key);
}

void tg_logs_state_get(struct tg_logs_state *out)
{
	k_spinlock_key_t key = k_spin_lock(&lock);
	size_t used = 0;

	for (uint32_t i = 0, pos = b.head; i < b.count; i++, pos = after(pos)) {
		used += at(pos)->size;
	}
	*out = (struct tg_logs_state){.waiting = b.count, .dropped = b.dropped, .sent = sent, .next_seq = b.next_seq, .used = used};
	k_spin_unlock(&lock, key);
}

bool tg_logs_peek(uint32_t index, struct tg_logs_record *out)
{
	k_spinlock_key_t key = k_spin_lock(&lock);
	bool found = index < b.count;

	if (found) {
		size_t pos = b.head;

		for (uint32_t i = 0; i < index; i++) {
			pos = after(pos);
		}
		struct record *r = at(pos);

		out->seq = r->seq;
		out->uptime_ms = r->uptime_ms;
		out->level = r->level;
		memcpy(out->module, r->text, r->mlen);
		out->module[r->mlen] = '\0';
		memcpy(out->text, &r->text[r->mlen], r->len);
		out->text[r->len] = '\0';
	}
	k_spin_unlock(&lock, key);
	return found;
}

/* The bytes a text of this length takes, with its head. */
static size_t text_size(size_t len)
{
	return (len < 24 ? 1 : 2) + len;
}

/* strnlen() is POSIX, not C, so not in every C library Zephyr builds with. */
static size_t module_len(const char *module)
{
	size_t len = 0;

	while (len < MAX_MODULE && module[len] != '\0') {
		len++;
	}
	return len;
}

static size_t record_size(const struct record *r, size_t len)
{
	return 1 + tg_uint_size(r->seq) + tg_uint64_size(r->uptime_ms) + 1 + text_size(r->mlen) + text_size(len);
}

/* The message under way. */
static struct {
	uint32_t id;
	/* The records in it, from the oldest, and the number of lost ones it reports. */
	uint32_t count;
	uint32_t lost;
	/* Records are left for another message, of which a check-in sends at most MAX_MESSAGES. */
	bool more;
	uint8_t messages;
} batch;

/* Ends the message under way. The records in it are given up if the server has them, or will never take them. */
static void batch_ended(int rc, int detail)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	if (rc == 0 || (rc == -TRACEGALE_ERR_SERVER && !tg_refusal_is_temporary(detail))) {
		for (uint32_t i = 0; i < batch.count; i++) {
			forget_oldest();
		}
		b.dropped -= batch.lost;
		sent += rc == 0 ? batch.count : 0;
	}
	sending = false;
	seal();
	k_spin_unlock(&lock, key);
}

/* Writes one message: as many records as fit, from the oldest. @return a tg_step, or a negative tracegale_error. */
static int write_batch(struct tg_session *session)
{
	struct tg_writer w;
	k_spinlock_key_t key = k_spin_lock(&lock);
	/* Records from the boot before go first, in messages of their own, as a message has one boot. */
	uint32_t total = b.count;
	uint32_t waiting = b.earlier > 0 ? b.earlier : total;
	uint32_t from_boot = b.earlier > 0 ? b.earlier_boot : b.boot;
	uint32_t lost = b.dropped;
	size_t first = b.head;
	uint64_t now = k_uptime_get();
	size_t used = ENVELOPE_SIZE + 2 + tg_uint_size(from_boot) + 2 + tg_uint64_size(now) + 1 + 3 + (lost > 0 ? 1 + tg_uint_size(lost) : 0);
	uint32_t n = 0;
	size_t first_len = 0;
	size_t pos;

	sending = waiting > 0;
	k_spin_unlock(&lock, key);
	if (waiting == 0 && lost == 0) {
		return TG_STEP_DONE;
	}

	/* The records in [first, first + waiting) can't move or go until sending is cleared. */
	pos = first;
	for (uint32_t i = 0; i < waiting && n < MAX_RECORDS; i++) {
		struct record *r = at(pos);
		size_t size = record_size(r, r->len);

		if (used + size > session->cap) {
			if (n == 0) {
				/* Larger than a whole message, which only a very small buffer allows. Its text is cut to fit. */
				size_t spare = session->cap - used - record_size(r, 0);

				first_len = MIN(r->len, spare > 2 ? spare - 2 : 0);
				n = 1;
			}
			break;
		}
		used += size;
		n++;
		key = k_spin_lock(&lock);
		pos = after(pos);
		k_spin_unlock(&lock, key);
	}
	batch.count = n;
	batch.lost = lost;
	batch.more = n < total;
	batch.messages++;
	batch.id = session->new_id();
	tg_write_begin(&w, session->buf, session->cap, TG_LOGS, batch.id, lost > 0 ? 4 : 3);
	tg_write_uint(&w, 0, from_boot);
	tg_write_uint64(&w, 1, now);
	tg_write_array(&w, 2, n);
	pos = first;
	for (uint32_t i = 0; i < n; i++) {
		struct record *r = at(pos);

		tg_write_item_array(&w, 5);
		tg_write_item_uint64(&w, r->seq);
		tg_write_item_uint64(&w, r->uptime_ms);
		tg_write_item_uint64(&w, r->level);
		tg_write_item_textn(&w, r->text, r->mlen);
		tg_write_item_textn(&w, &r->text[r->mlen], (i == 0 && first_len > 0) ? first_len : r->len);
		key = k_spin_lock(&lock);
		pos = after(pos);
		k_spin_unlock(&lock, key);
	}
	if (lost > 0) {
		tg_write_uint(&w, 3, lost);
	}
	if (w.overflow) {
		batch_ended(-TRACEGALE_ERR_TOO_LARGE, 0);
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	session->len = w.len;
	return TG_STEP_SEND;
}

/* Names the boots the waiting records are from, once each. Not at start-up, where the random generator may not be ready. Records
 * before the first message share it anyway.
 */
static void name_boots(void)
{
	uint32_t earlier_boot = 0, this_boot = 0;

	if (b.earlier > 0 && b.earlier_boot == 0) {
		earlier_boot = sys_rand32_get() | 1U;
	}
	if (b.boot == 0) {
		do {
			this_boot = sys_rand32_get() | 1U;
		} while (this_boot == b.earlier_boot || this_boot == earlier_boot);
	}

	k_spinlock_key_t key = k_spin_lock(&lock);

	if (b.earlier > 0 && b.earlier_boot == 0) {
		b.earlier_boot = earlier_boot;
	}
	if (b.boot == 0) {
		b.boot = this_boot;
	}
	seal();
	k_spin_unlock(&lock, key);
}

/* A limit for each check-in, so a device that logs without pause still gets to its update. Records logged while this runs,
 * including Tracegale's own, wait for the next check-in.
 */
static int logs_step(struct tg_session *session, enum tg_event event)
{
	if (event == TG_EVENT_START) {
		name_boots();
		batch.messages = 0;
		return write_batch(session);
	}

	int rc = event == TG_EVENT_REPLY ? tg_read_ack(session, batch.id) : session->rc;

	batch_ended(rc, session->detail);
	return rc == 0 && batch.more && batch.messages < MAX_MESSAGES ? write_batch(session) : rc;
}

/* The backend. */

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
	k_spinlock_key_t key = k_spin_lock(&lock);

	ARG_UNUSED(backend);
	b.dropped += cnt;
	seal();
	k_spin_unlock(&lock, key);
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

/* Whether the buffer left by the boot before is whole: its seal, and every record where the state says, in order. */
static bool kept_whole(void)
{
	uint32_t pos = b.head;

	if (b.magic != KEEP_MAGIC || b.crc != seal_crc() || b.count > CAPACITY / sizeof(struct record) || b.head >= CAPACITY ||
	    b.tail > CAPACITY || b.wrap_at > CAPACITY || b.earlier > b.count || (b.wrapped != 0 && b.wrapped != 1)) {
		return false;
	}
	for (uint32_t i = 0; i < b.count; i++) {
		struct record *r;
		uint32_t end = !b.wrapped ? CAPACITY : (pos >= b.head ? b.wrap_at : b.head);

		if (pos % 8 != 0 || pos + sizeof(struct record) > end) {
			return false;
		}
		r = at(pos);
		if (r->level < 1 || r->level > 4 || r->mlen > MAX_MODULE || r->len > CONFIG_TRACEGALE_LOGS_LINE_MAX ||
		    r->size != stored_size(r->mlen, r->len) || pos + r->size > end) {
			return false;
		}
		pos += r->size;
		if (b.wrapped && pos == b.wrap_at) {
			pos = 0;
		}
	}
	return b.count == 0 || pos == b.tail;
}

/* At start-up, before anything is logged: keeps what the boot before left, or starts empty. */
static void restart(void)
{
	if (IS_ENABLED(CONFIG_TRACEGALE_LOGS_KEEP) && kept_whole() && b.count > 0) {
		if (b.earlier > 0) {
			/* Records from two boots back: a message carries one boot, so they go, and are counted as dropped. */
			uint32_t older = b.earlier;

			for (uint32_t i = 0; i < older; i++) {
				forget_oldest();
			}
			b.dropped += older;
		}
		b.earlier = b.count;
		b.earlier_boot = b.boot;
	} else {
		b.head = b.tail = b.wrap_at = 0;
		b.count = 0;
		b.wrapped = false;
		b.dropped = 0;
		b.earlier = 0;
		b.earlier_boot = 0;
	}
	b.boot = 0;
	b.next_seq = 0;
	sent = 0;
	sending = false;
	seal();
}

#if defined(CONFIG_TRACEGALE_LOGS_KEEP)
static int keep_init(void)
{
	restart();
	return 0;
}

SYS_INIT(keep_init, PRE_KERNEL_1, 0);
#endif

#if defined(CONFIG_ZTEST)
void tg_logs_restart(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	restart();
	k_spin_unlock(&lock, key);
}

void tg_logs_corrupt(void)
{
	b.ring[0] ^= 0xff;
	b.crc ^= 1;
}
#endif

TG_SERVICE_DEFINE(30, logs, .name = "Logs", .priority = TRACEGALE_PRIORITY_LOW,
		  .flags = TG_SERVICE_REFUSAL_OK | TG_SERVICE_REPORT, .step = logs_step);
