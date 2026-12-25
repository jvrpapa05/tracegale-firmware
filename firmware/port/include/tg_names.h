/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tracegale's sources are written in Zephyr's vocabulary, for Zephyr is where most of them run. This gives the few names of it that the
 * portable ones use, in terms of tracegale/port.h, for every other system. So there is one source for all, which its users on
 * Zephyr can read, and a port fills in tracegale/port.h without knowing any of these. The headers in zephyr/ only include this
 * one.
 *
 * Only Tracegale's own sources include this, so none of these names reach the application. Written for this purpose from the
 * documented behaviour of each name; no code is Zephyr's. Needs C11, and GCC or Clang.
 */

#ifndef TG_NAMES_H_
#define TG_NAMES_H_

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

#include <tracegale/port.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Small helpers --- */

#define ARG_UNUSED(x)         ((void)(x))
#define ARRAY_SIZE(a)         (sizeof(a) / sizeof((a)[0]))
#ifndef MIN
#define MIN(a, b)             (((a) < (b)) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b)             (((a) > (b)) ? (a) : (b))
#endif
#define CLAMP(v, low, high)   (((v) <= (low)) ? (low) : MIN(v, high))
#define DIV_ROUND_UP(n, d)    (((n) + (d) - 1) / (d))
#define ROUND_UP(x, align)    (DIV_ROUND_UP((x), (align)) * (align))
#define ROUND_DOWN(x, align)  (((x) / (align)) * (align))
#define BIT(n)                (1UL << (n))
#define BIT_MASK(n)           (BIT(n) - 1UL)
#define BUILD_ASSERT(c, ...)  _Static_assert(c, "" __VA_ARGS__)
#define TG_CONCAT(a, b)       a##b
#define _CONCAT(a, b)         TG_CONCAT(a, b)
/* C libraries for microcontrollers have some of these already, and mean the same. */
#ifndef __weak
#define __weak                __attribute__((weak))
#endif
#ifndef __aligned
#define __aligned(n)          __attribute__((aligned(n)))
#endif
#ifndef __maybe_unused
#define __maybe_unused        __attribute__((unused))
#endif
/* RAM that the start-up code leaves alone, for logs kept through a reset: the linker script has to have this section. */
#define __noinit              __attribute__((section(".noinit")))
/* Before main(): the start-up code has to run constructors, as C++ also needs. */
#define SYS_INIT(function, level, priority)                                                                                     \
	__attribute__((constructor)) static void tg_init_##function(void)                                                       \
	{                                                                                                                       \
		(void)function();                                                                                               \
	}                                                                                                                       \
	_Static_assert(1, "")

/* 1 if a CONFIG_ symbol is defined as 1, and 0 if it isn't defined. */
#define IS_ENABLED(config)          TG_IS_ON(config)
#define TG_IS_ON(value)             TG_SECOND_OF(TG_VALUE_##value)
#define TG_VALUE_1                  unused,
#define TG_SECOND_OF(maybe)         TG_SECOND(maybe 1, 0)
#define TG_SECOND(first, second, ...) second

#define MSEC_PER_SEC 1000

static inline uint16_t sys_get_le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}

static inline uint32_t sys_get_le32(const uint8_t *p)
{
	return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void sys_put_le16(uint16_t value, uint8_t *p)
{
	p[0] = (uint8_t)value;
	p[1] = (uint8_t)(value >> 8);
}

static inline void sys_put_le32(uint32_t value, uint8_t *p)
{
	sys_put_le16((uint16_t)value, p);
	sys_put_le16((uint16_t)(value >> 16), &p[2]);
}

uint32_t crc32_ieee(const uint8_t *data, size_t len);
size_t bin2hex(const uint8_t *data, size_t len, char *text, size_t cap);
/** Refuses anything but whole, padded base64. @return 0, -EINVAL, or -ENOMEM if it doesn't fit. */
int base64_decode(uint8_t *out, size_t cap, size_t *len, const void *text, size_t text_len);

/* --- Time --- */

typedef struct {
	int64_t at;
} k_timepoint_t;

#define K_HOURS(v)    K_SECONDS((int64_t)(v) * 3600)
#define K_TICKS(v)    K_MSEC(v)

static inline int64_t k_uptime_get(void)
{
	return tg_port_uptime_ms();
}

static inline uint32_t k_uptime_get_32(void)
{
	return (uint32_t)tg_port_uptime_ms();
}

/* Only tests of how long a step takes ask for more than milliseconds. */
static inline uint32_t k_cycle_get_32(void)
{
	return (uint32_t)(tg_port_uptime_ms() * 1000);
}

#define k_cyc_to_us_ceil32(cycles) (cycles)

static inline void k_msleep(int32_t ms)
{
	if (ms > 0) {
		tg_port_sleep_ms((uint32_t)ms);
	}
}

static inline void k_sleep(k_timeout_t timeout)
{
	k_msleep((int32_t)timeout.ticks);
}

static inline k_timepoint_t sys_timepoint_calc(k_timeout_t timeout)
{
	return (k_timepoint_t){timeout.ticks < 0 ? -1 : tg_port_uptime_ms() + timeout.ticks};
}

static inline k_timeout_t sys_timepoint_timeout(k_timepoint_t point)
{
	return point.at < 0 ? K_FOREVER : K_MSEC(MAX(point.at - tg_port_uptime_ms(), 0));
}

static inline bool sys_timepoint_expired(k_timepoint_t point)
{
	return sys_timepoint_timeout(point).ticks == 0;
}

#define k_ticks_to_ms_ceil64(ticks) (ticks)

/* --- Threads and locks --- */

struct k_spinlock {
	char unused;
};
typedef unsigned int k_spinlock_key_t;

static inline k_spinlock_key_t k_spin_lock(struct k_spinlock *lock)
{
	ARG_UNUSED(lock);
	return tg_port_critical_begin();
}

static inline void k_spin_unlock(struct k_spinlock *lock, k_spinlock_key_t key)
{
	ARG_UNUSED(lock);
	tg_port_critical_end(key);
}

typedef long atomic_t;
typedef long atomic_val_t;
#define ATOMIC_INIT(v) (v)

static inline atomic_val_t atomic_get(const atomic_t *target)
{
	return *(const volatile atomic_t *)target;
}

static inline atomic_val_t atomic_set(atomic_t *target, atomic_val_t value)
{
	unsigned int state = tg_port_critical_begin();
	atomic_val_t was = *target;

	*target = value;
	tg_port_critical_end(state);
	return was;
}

static inline atomic_val_t atomic_add(atomic_t *target, atomic_val_t value)
{
	unsigned int state = tg_port_critical_begin();
	atomic_val_t was = *target;

	*target = was + value;
	tg_port_critical_end(state);
	return was;
}

static inline bool atomic_cas(atomic_t *target, atomic_val_t old_value, atomic_val_t new_value)
{
	unsigned int state = tg_port_critical_begin();
	bool same = *target == old_value;

	if (same) {
		*target = new_value;
	}
	tg_port_critical_end(state);
	return same;
}

#define atomic_inc(target)   atomic_add(target, 1)
#define atomic_dec(target)   atomic_add(target, -1)
#define atomic_clear(target) atomic_set(target, 0)

struct k_mutex {
	void *handle;
};
#define K_MUTEX_DEFINE(name) struct k_mutex name = {NULL}
typedef void *k_tid_t;

#if TRACEGALE_PORT_THREADS
static inline int k_mutex_lock(struct k_mutex *mutex, k_timeout_t timeout)
{
	return tg_port_mutex_lock(&mutex->handle, timeout.ticks);
}

static inline void k_mutex_unlock(struct k_mutex *mutex)
{
	tg_port_mutex_unlock(&mutex->handle);
}

static inline k_tid_t k_current_get(void)
{
	return tg_port_thread();
}
#else
/* All calls come from one place, so nobody else can have a mutex. */
static inline int k_mutex_lock(struct k_mutex *mutex, k_timeout_t timeout)
{
	ARG_UNUSED(mutex);
	ARG_UNUSED(timeout);
	return 0;
}

static inline void k_mutex_unlock(struct k_mutex *mutex)
{
	ARG_UNUSED(mutex);
}

static inline k_tid_t k_current_get(void)
{
	static char here;

	return &here;
}
#endif

struct k_sem {
	atomic_t count;
	long limit;
};
#define K_SEM_DEFINE(name, initial, most) struct k_sem name = {(initial), (most)}

static inline void k_sem_give(struct k_sem *sem)
{
	unsigned int state = tg_port_critical_begin();

	sem->count = MIN(sem->count + 1, sem->limit);
	tg_port_critical_end(state);
}

int k_sem_take(struct k_sem *sem, k_timeout_t timeout);

static inline bool k_is_in_isr(void)
{
	return false;
}

static inline bool k_is_pre_kernel(void)
{
	return false;
}

/* Work put off until later. Tracegale runs it itself, when the application next calls it: see tg_work_run(). */
struct k_work {
	void (*handler)(struct k_work *work);
};
struct k_work_delayable {
	struct k_work work;
	int64_t due;
	bool waiting;
	struct k_work_delayable *next;
};
#define K_WORK_DELAYABLE_DEFINE(name, function) struct k_work_delayable name = {.work = {.handler = (function)}}
int k_work_reschedule(struct k_work_delayable *work, k_timeout_t delay);

static inline struct k_work_delayable *k_work_delayable_from_work(struct k_work *work)
{
	return (struct k_work_delayable *)work;
}

/** Runs what is due of the work put off. @return milliseconds until more is, or UINT32_MAX. */
uint32_t tg_work_run(void);

/* --- The log --- */

/* Some C libraries for microcontrollers make uint32_t a long, and the compiler then warns about every %u for one, although both have
 * 32 bits. Builds for Zephyr and for 64-bit systems check these same formats.
 */
#if __SIZEOF_LONG__ == 4
#pragma GCC diagnostic ignored "-Wformat"
#endif

#ifndef CONFIG_TRACEGALE_LOG_LEVEL
#define CONFIG_TRACEGALE_LOG_LEVEL 3
#endif
#define LOG_MODULE_REGISTER(...) _Static_assert(1, "")
#define LOG_MODULE_DECLARE(...)  _Static_assert(1, "")
#define TG_LOG(level, ...)                                                                                                     \
	do {                                                                                                                    \
		if ((level) <= CONFIG_TRACEGALE_LOG_LEVEL) {                                                                    \
			tg_port_log(level, __VA_ARGS__);                                                                        \
		}                                                                                                               \
	} while (0)
#define LOG_ERR(...)     TG_LOG(1, __VA_ARGS__)
#define LOG_WRN(...)     TG_LOG(2, __VA_ARGS__)
#define LOG_INF(...)     TG_LOG(3, __VA_ARGS__)
#define LOG_DBG(...)     TG_LOG(4, __VA_ARGS__)
#define LOG_LEVEL_NONE   0
#define printk           printf
#define snprintk         snprintf
#define vsnprintk        vsnprintf

/* --- Random numbers, restarting --- */

#define sys_rand32_get()  tg_port_random()
void sys_rand_get(void *data, size_t len);
#define hwinfo_get_device_id(id, cap) tg_port_device_id(id, cap)
#define SYS_REBOOT_WARM   0
#define sys_reboot(type)  tg_port_restart()

/* --- Lists that the linker collects on Zephyr, and that fill themselves at start-up here: see tracegale/port.h --- */

#define TG_QUALIFIER_tg_service const
#define STRUCT_SECTION_ITERABLE(type, name)                                                                                     \
	struct type name;                                                                                                       \
	TG_PORT_LIST_ADD(type, name)                                                                                            \
	TG_QUALIFIER_##type struct type name
#define STRUCT_SECTION_FOREACH(type, entry)                                                                                     \
	for (struct type *entry = tg_port_list_next(tg_port_list_##type, NULL); entry != NULL;                                  \
	     entry = tg_port_list_next(tg_port_list_##type, entry))
/** The item after this one, or the first for NULL. @return NULL after the last. */
void *tg_port_list_next(const struct tg_port_item *list, const void *item);

/* --- Settings storage --- */

typedef ssize_t (*settings_read_cb)(void *arg, void *data, size_t len);
typedef int (*settings_load_direct_cb)(const char *key, size_t len, settings_read_cb read, void *arg, void *param);

#define settings_save_one(name, value, len) tg_port_storage_write(name, value, len)
#define settings_delete(name)               tg_port_storage_delete(name)
static inline int settings_subsys_init(void)
{
	return 0;
}
int settings_load_subtree(const char *subtree);
int settings_load_subtree_direct(const char *subtree, settings_load_direct_cb found, void *param);
int settings_name_steq(const char *name, const char *key, const char **next);
/* store.c has the only handler, for the values under "tracegale". */
#define SETTINGS_STATIC_HANDLER_DEFINE(name, subtree, get, set, commit, export)                                                 \
	int (*const tg_settings_set)(const char *key, size_t len, settings_read_cb read, void *arg) = (set)

/* --- The slots of an update --- */

struct flash_area {
	uint8_t slot;
	off_t fa_off;
	size_t fa_size;
};
struct device {
	uint8_t slot;
};
struct flash_pages_info {
	off_t start_offset;
	size_t size;
};
/* Enough for the names in ota.c and its tests. */
#define KERNEL_VERSION_NUMBER       0x040500
#define ZEPHYR_VERSION(a, b, c)     (((a) << 16) + ((b) << 8) + (c))
#define PARTITION_ID(label)         _CONCAT(TG_SLOT_, label)
#define TG_SLOT_slot0_partition     TG_PORT_SLOT_RUNNING
#define TG_SLOT_slot1_partition     TG_PORT_SLOT_UPDATE
#define BOOT_UPGRADE_TEST           0

int flash_area_open(uint8_t id, const struct flash_area **area);
#define flash_area_close(area)                  ARG_UNUSED(area)
#define flash_area_read(area, at, data, len)    tg_port_slot_read((enum tg_port_slot)(area)->slot, at, data, len)
#define flash_area_write(area, at, data, len)   tg_port_slot_write((enum tg_port_slot)(area)->slot, at, data, len)
#define flash_area_flatten(area, at, len)       tg_port_slot_erase((enum tg_port_slot)(area)->slot, at, len)
#define flash_area_erase(area, at, len)         tg_port_slot_erase((enum tg_port_slot)(area)->slot, at, len)
#define flash_area_align(area)                  ((uint32_t)tg_port_slot_align())
#define flash_area_erased_val(area)             ((uint8_t)0xff)
const struct device *flash_area_get_device(const struct flash_area *area);
int flash_get_page_info_by_offs(const struct device *slot, off_t at, struct flash_pages_info *page);
#define boot_request_upgrade(permanent) tg_port_install_request()
#define boot_is_img_confirmed()         tg_port_confirmed()
#define boot_write_img_confirmed()      tg_port_confirm()
#define BOOT_SWAP_TYPE_NONE             1
#define BOOT_SWAP_TYPE_REVERT           4
#define mcuboot_swap_type()             (tg_port_confirmed() ? BOOT_SWAP_TYPE_NONE : BOOT_SWAP_TYPE_REVERT)

/* --- Stored crashes --- */

enum {
	COREDUMP_QUERY_GET_STORED_DUMP_SIZE,
	COREDUMP_CMD_COPY_STORED_DUMP,
	COREDUMP_CMD_ERASE_STORED_DUMP,
};
struct coredump_cmd_copy_arg {
	off_t offset;
	uint8_t *buffer;
	size_t length;
};
int coredump_query(int query, void *arg);
int coredump_cmd(int command, void *arg);

#ifdef __cplusplus
}
#endif

#endif /* TG_NAMES_H_ */
