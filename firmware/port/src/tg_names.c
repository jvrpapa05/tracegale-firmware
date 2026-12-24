/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The parts of tg_names.h that are more than a line.
 */

#include "tg_names.h"

#include "../../src/build_id.h"
#include "../../src/reset.h"

/* --- Lists --- */

struct tg_port_item *tg_port_list_tracegale_metric;
struct tg_port_item *tg_port_list_tg_service;

/* In the order of the names, as the linker has them on Zephyr, would need more than this knows: they're in the order of start-up. */
void tg_port_list_add(struct tg_port_item **list, struct tg_port_item *entry)
{
	while (*list != NULL) {
		list = &(*list)->next;
	}
	*list = entry;
}

void *tg_port_list_next(const struct tg_port_item *list, const void *item)
{
	if (item != NULL) {
		while (list != NULL && list->item != item) {
			list = list->next;
		}
		list = list != NULL ? list->next : NULL;
	}
	return list != NULL ? list->item : NULL;
}

/* Without constructors, everything would seem to work, and nothing but check-ins would reach the server. */
static void check_lists(void)
{
#if defined(CONFIG_TRACEGALE_CRASH) || defined(CONFIG_TRACEGALE_METRICS) || defined(CONFIG_TRACEGALE_LOGS) || defined(CONFIG_TRACEGALE_OTA)
	static bool told;

	if (tg_port_list_tg_service == NULL && !told) {
		told = true;
		LOG_ERR("Only check-ins work: the start-up code has to run constructors before main(), as __libc_init_array() does");
	}
#endif
}

/* --- What the device is --- */

size_t tg_build_id(const uint8_t **id)
{
	*id = NULL;
	return tg_port_build_id(id);
}

uint32_t tg_reset_reason(void)
{
	return tg_port_reset_reason();
}

/* --- Small helpers --- */

uint32_t crc32_ieee(const uint8_t *data, size_t len)
{
	uint32_t crc = 0xffffffffU;

	for (size_t i = 0; i < len; i++) {
		crc ^= data[i];
		for (int bit = 0; bit < 8; bit++) {
			crc = (crc >> 1) ^ ((crc & 1U) != 0 ? 0xedb88320U : 0);
		}
	}
	return ~crc;
}

void sys_rand_get(void *data, size_t len)
{
	uint8_t *out = data;

	for (size_t i = 0; i < len; i++) {
		out[i] = (uint8_t)(tg_port_random() >> 8);
	}
}

size_t bin2hex(const uint8_t *data, size_t len, char *text, size_t cap)
{
	static const char digits[] = "0123456789abcdef";

	if (cap < 2 * len + 1) {
		return 0;
	}
	for (size_t i = 0; i < len; i++) {
		text[2 * i] = digits[data[i] >> 4];
		text[2 * i + 1] = digits[data[i] & 15];
	}
	text[2 * len] = '\0';
	return 2 * len;
}

static int base64_digit(uint8_t c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
}

int base64_decode(uint8_t *out, size_t cap, size_t *len, const void *data, size_t text_len)
{
	const uint8_t *text = data;
	size_t n = 0;

	*len = 0;
	if (text_len % 4 != 0) {
		return -EINVAL;
	}
	for (size_t at = 0; at < text_len; at += 4) {
		size_t digits = at + 4 < text_len || text[at + 3] != '=' ? 4 : text[at + 2] != '=' ? 3 : 2;
		uint32_t bits = 0;

		for (size_t i = 0; i < 4; i++) {
			int digit = i < digits ? base64_digit(text[at + i]) : 0;

			if (digit < 0) {
				return -EINVAL;
			}
			bits = (bits << 6) | (uint32_t)digit;
		}
		if (n + digits - 1 > cap) {
			return -ENOMEM;
		}
		for (size_t i = 0; i < digits - 1; i++) {
			out[n++] = (uint8_t)(bits >> (16 - 8 * i));
		}
	}
	*len = n;
	return 0;
}

int k_sem_take(struct k_sem *sem, k_timeout_t timeout)
{
	k_timepoint_t until = sys_timepoint_calc(timeout);

	for (;;) {
		unsigned int state = tg_port_critical_begin();
		bool taken = sem->count > 0;

		if (taken) {
			sem->count--;
		}
		tg_port_critical_end(state);
		if (taken) {
			return 0;
		}
		if (sys_timepoint_expired(until)) {
			return -EAGAIN;
		}
		tg_port_sleep_ms(1);
	}
}

/* --- Work put off until later --- */

static struct k_work_delayable *works;

int k_work_reschedule(struct k_work_delayable *work, k_timeout_t delay)
{
	unsigned int state = tg_port_critical_begin();
	struct k_work_delayable *known = works;

	work->due = tg_port_uptime_ms() + delay.ticks;
	work->waiting = true;
	while (known != NULL && known != work) {
		known = known->next;
	}
	if (known == NULL) {
		work->next = works;
		works = work;
	}
	tg_port_critical_end(state);
	return 0;
}

uint32_t tg_work_run(void)
{
	int64_t next = INT64_MAX;

	check_lists();
	for (struct k_work_delayable *work = works; work != NULL; work = work->next) {
		if (work->waiting && work->due <= tg_port_uptime_ms()) {
			work->waiting = false;
			work->work.handler(&work->work);
		}
	}
	for (struct k_work_delayable *work = works; work != NULL; work = work->next) {
		if (work->waiting) {
			next = MIN(next, work->due);
		}
	}
	return next == INT64_MAX ? UINT32_MAX : (uint32_t)CLAMP(next - tg_port_uptime_ms(), 0, (int64_t)UINT32_MAX - 1);
}

/* --- Settings storage --- */

#if defined(CONFIG_SETTINGS)
/* Every value Tracegale keeps, without "tracegale/". Zephyr's storage can list what it has; a port's needn't. */
static const char *const names[] = {"host", "port", "ca", "cert", "key", "enroll/token", "enroll/key", "enroll/serial"};

#define VALUE_MAX 2048

struct stored {
	const char *name;
	size_t len;
};

static ssize_t read_stored(void *arg, void *data, size_t len)
{
	const struct stored *value = arg;
	int got = tg_port_storage_read(value->name, data, MIN(len, value->len));

	return got < 0 ? got : (ssize_t)MIN(len, value->len);
}

/* Finds a value's length, without its bytes. */
static bool find(struct stored *value, const char *name)
{
	int len = tg_port_storage_read(name, NULL, 0);

	value->name = name;
	value->len = len < 0 ? 0 : (size_t)len;
	return len > 0;
}

extern int (*const tg_settings_set)(const char *key, size_t len, settings_read_cb read, void *arg);

int settings_load_subtree(const char *subtree)
{
	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		char name[32];
		struct stored value;

		snprintf(name, sizeof(name), "%s/%s", subtree, names[i]);
		if (find(&value, name)) {
			(void)tg_settings_set(names[i], value.len, read_stored, &value);
		}
	}
	return 0;
}

int settings_load_subtree_direct(const char *subtree, settings_load_direct_cb found, void *param)
{
	size_t len = strlen(subtree);
	struct stored value;

	if (find(&value, subtree)) {
		(void)found(NULL, value.len, read_stored, &value, param);
	}
	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		char name[32];

		snprintf(name, sizeof(name), "tracegale/%s", names[i]);
		if (strncmp(name, subtree, len) == 0 && name[len] == '/' && find(&value, name)) {
			(void)found(&name[len + 1], value.len, read_stored, &value, param);
		}
	}
	return 0;
}

int settings_name_steq(const char *name, const char *key, const char **next)
{
	size_t len = strlen(key);

	*next = NULL;
	if (strncmp(name, key, len) != 0 || (name[len] != '\0' && name[len] != '/')) {
		return 0;
	}
	if (name[len] == '/') {
		*next = &name[len + 1];
	}
	return 1;
}
#endif

/* --- The slots of an update --- */

#if defined(CONFIG_TRACEGALE_OTA)
int flash_area_open(uint8_t id, const struct flash_area **area)
{
	static struct flash_area areas[2];

	if (id >= ARRAY_SIZE(areas)) {
		return -ENOENT;
	}
	areas[id].slot = id;
	areas[id].fa_size = tg_port_slot_size((enum tg_port_slot)id);
	*area = &areas[id];
	return areas[id].fa_size > 0 ? 0 : -ENODEV;
}

const struct device *flash_area_get_device(const struct flash_area *area)
{
	static const struct device slots[2] = {{.slot = 0}, {.slot = 1}};

	return &slots[area->slot];
}

int flash_get_page_info_by_offs(const struct device *slot, off_t at, struct flash_pages_info *page)
{
	size_t start = 0;
	int rc = tg_port_slot_page((enum tg_port_slot)slot->slot, (size_t)at, &start, &page->size);

	page->start_offset = (off_t)start;
	return rc;
}
#endif

/* --- Stored crashes --- */

#if defined(CONFIG_TRACEGALE_CRASH)
int coredump_query(int query, void *arg)
{
	ARG_UNUSED(query);
	ARG_UNUSED(arg);
	return (int)tg_port_crash_size();
}

int coredump_cmd(int command, void *arg)
{
	const struct coredump_cmd_copy_arg *copy = arg;

	if (command == COREDUMP_CMD_ERASE_STORED_DUMP) {
		tg_port_crash_erase();
		return 0;
	}
	return tg_port_crash_read((size_t)copy->offset, copy->buffer, copy->length) == 0 ? (int)copy->length : -EIO;
}
#endif

/* --- The application's logs --- */

#if defined(CONFIG_TRACEGALE_LOGS)
void tg_logs_add(uint8_t level, const char *module, const char *text, size_t len);

void tracegale_log(int level, const char *module, const char *text, size_t len)
{
	if (level > 0 && level <= CONFIG_TRACEGALE_LOGS_LEVEL) {
		tg_logs_add((uint8_t)level, module, text, len);
	}
}
#endif
