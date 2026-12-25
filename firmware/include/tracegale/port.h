/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief What Tracegale needs of the system it runs on, where that isn't Zephyr.
 *
 * On Zephyr none of this is used: Tracegale is a module there, and one line of Kconfig turns it on. Anywhere else, a project builds
 * the files in firmware/port/src, and provides the functions below. The guide is firmware/port/README.md, and
 * firmware/port/posix has all of it for Linux, as the example to start from.
 *
 * The connection is one over TLS that the port opens, on which Tracegale speaks HTTPS or MQTT, or a tg_link of the application's
 * own, from tracegale/transport.h. Tracegale runs from the application's loop, with tracegale_run_engine().
 *
 * Unless they say otherwise, functions return 0 for success, or something negative.
 */

#ifndef TRACEGALE_PORT_H_
#define TRACEGALE_PORT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The project's own choices: a copy of firmware/port/tracegale_config.example.h. */
#include "tracegale_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @name How long tracegale_check_in() may take, as Zephyr writes it
 * @{
 */

/** A tick is a millisecond here, and a negative number is forever. */
typedef struct {
	int64_t ticks;
} k_timeout_t;

#ifdef __cplusplus
#define K_MSEC(time) (k_timeout_t{(int64_t)(time)})
#else
#define K_MSEC(time) ((k_timeout_t){(int64_t)(time)})
#endif
#define K_SECONDS(time) K_MSEC((int64_t)(time) * 1000)
#define K_NO_WAIT       K_MSEC(0)
#define K_FOREVER       K_MSEC(-1)

/** @} */

/** @name Always needed
 * @{
 */

/** Milliseconds since the device started. It never goes back, and doesn't wrap. */
int64_t tg_port_uptime_ms(void);

/** A random number, different on each device and each start. It spreads a fleet's check-ins, and isn't used for keys. */
uint32_t tg_port_random(void);

/** Waits. Only tracegale_check_in() does, never tracegale_run_engine(). */
void tg_port_sleep_ms(uint32_t ms);

/**
 * Begins and ends a few instructions that nothing may interrupt: turn interrupts off and on again. They nest, so begin returns
 * what end needs to put things back as they were.
 */
unsigned int tg_port_critical_begin(void);
void tg_port_critical_end(unsigned int state);

/** A line for the device's own log, printf style, without a line end. Levels: 1 error, 2 warning, 3 information, 4 debug. */
void tg_port_log(int level, const char *format, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 2, 3)))
#endif
	;

/** Restarts the device, to install an update or bring the previous image back. */
void tg_port_restart(void);

/** Why the device last restarted, as docs/protocol/README.md numbers the reasons, or 0 if it isn't known. */
uint32_t tg_port_reset_reason(void);

/**
 * The running image's build ID, by which the server finds its symbol file: the linker's, from --build-id. @return its length, up
 * to 32 bytes, or 0 if there's none.
 */
size_t tg_port_build_id(const uint8_t **id);

/**
 * The hardware's own number, such as the chip's or its network interface's, for CONFIG_TRACEGALE_ENROLL: a device enrolls with it.
 *
 * @return how many bytes, or a negative number if there's none. Tracegale then makes a random one, and keeps it in storage.
 */
int tg_port_device_id(uint8_t *id, size_t cap);

/** @} */

/** @name With threads
 *
 * Only if more than one thread calls Tracegale: define TRACEGALE_PORT_THREADS=1 for the build. Without it, all calls come from one
 * thread or main loop, except the few that tracegale.h allows from an interrupt.
 * @{
 */

/** Locks a mutex, made at its first use, when *mutex is NULL. The thread that has it may lock it again. Waits up to timeout_ms, or
 *  forever if that's negative. */
int tg_port_mutex_lock(void **mutex, int64_t timeout_ms);
void tg_port_mutex_unlock(void **mutex);
/** Anything that tells this thread from the others, not NULL. */
void *tg_port_thread(void);

/** @} */

/**
 * @name A TLS connection
 *
 * For Tracegale's own HTTPS or MQTT binding (CONFIG_TRACEGALE_TRANSPORT_HTTPS or CONFIG_TRACEGALE_TRANSPORT_MQTT). There's one connection
 * at a time. None of these waits: they return -EAGAIN, or TG_LINK_BUSY from the first, to be called again.
 * firmware/port/posix/tls_mbedtls.c has them for Mbed TLS over ordinary sockets, as lwIP has them too.
 * @{
 */

/**
 * Connects to this server, with the device's credentials from tg_store_credential(). The server must always be verified: its
 * certificate's chain, against the CA from there, and its name, which is host.
 *
 * @return 0 once connected, TG_LINK_BUSY to be called again, or a negative tracegale_error, with the port's own code in *detail and
 *         everything closed.
 */
int tg_port_tls_open(const char *host, uint16_t port, int *detail);
/** @return how many bytes went, or a negative errno: -EAGAIN if none can now. */
int tg_port_tls_send(const void *data, size_t len);
/** @return how many bytes came, or a negative errno: -EAGAIN if none have, -ECONNRESET if the server closed the connection. */
int tg_port_tls_receive(void *data, size_t cap);
/** Closes the connection, also one that's still being opened. */
void tg_port_tls_close(void);

/** @} */

/** @name Settings storage
 *
 * Values by name, kept through restarts and power cuts: a write either happens or doesn't. Names are up to 24 characters, such as
 * "tracegale/ota_wait". Without it (CONFIG_SETTINGS), the device is provisioned again at every start, and has no updates.
 * @{
 */

int tg_port_storage_write(const char *name, const void *data, size_t len);
/** @return the value's length, which may be more than cap, of which cap bytes are read; or negative if there's none. */
int tg_port_storage_read(const char *name, void *data, size_t cap);
/** Also 0 if there's nothing to delete. */
int tg_port_storage_delete(const char *name);

/** @} */

/** @name Updates
 *
 * For CONFIG_TRACEGALE_OTA: MCUboot, or a bootloader that keeps its rules. It checks the image's signature, tries a new image
 * once, and brings the previous one back at the next restart unless the image was confirmed.
 * @{
 */

enum tg_port_slot {
	/** The image that runs. */
	TG_PORT_SLOT_RUNNING = 0,
	/** Where an update goes. */
	TG_PORT_SLOT_UPDATE = 1,
};

/** The slot's size in bytes. */
size_t tg_port_slot_size(enum tg_port_slot slot);
/** What the length and the place of every write are a multiple of. */
size_t tg_port_slot_align(void);
/** Finds the page that a place in the slot is in. */
int tg_port_slot_page(enum tg_port_slot slot, size_t at, size_t *start, size_t *size);
int tg_port_slot_read(enum tg_port_slot slot, size_t at, void *data, size_t len);
int tg_port_slot_write(enum tg_port_slot slot, size_t at, const void *data, size_t len);
/** Erases whole pages, to 0xff. */
int tg_port_slot_erase(enum tg_port_slot slot, size_t at, size_t len);
/** Has the bootloader try the image in the update slot at the next restart. */
int tg_port_install_request(void);
/**
 * Whether the running image stays after a restart. That's also so for one that was never on trial, such as the first. Any other is on
 * trial, whoever installed it, and Tracegale looks after it: it's confirmed after a check-in that works, or the device restarts.
 */
bool tg_port_confirmed(void);
int tg_port_confirm(void);

/** @} */

/** @name Crash reports
 *
 * For CONFIG_TRACEGALE_CRASH: a crash that was kept through the restart, in the format of Zephyr's coredumps, which is what the
 * server decodes. Two crashes have to differ somewhere, or the server takes the second for the first: end each with a memory
 * block of 8 random bytes.
 * @{
 */

/** Its size, or 0 for none. */
size_t tg_port_crash_size(void);
int tg_port_crash_read(size_t at, void *data, size_t len);
void tg_port_crash_erase(void);
/** The build ID of the image that crashed. @return its length, or 0 if it isn't known. */
size_t tg_port_crash_build_id(uint8_t *id, size_t cap);

/** @} */

/** @cond INTERNAL_HIDDEN */

/* What's defined at file scope, such as a metric, enters itself in a list before main(). So no linker script has to change; the
 * start-up code has to run constructors, as it does for C++.
 */
struct tg_port_item {
	void *item;
	struct tg_port_item *next;
};
extern struct tg_port_item *tg_port_list_tracegale_metric;
extern struct tg_port_item *tg_port_list_tg_service;
void tg_port_list_add(struct tg_port_item **list, struct tg_port_item *entry);

#ifdef __cplusplus
#define TG_PORT_ASSERT(condition, text) static_assert(condition, text)
#else
#define TG_PORT_ASSERT(condition, text) _Static_assert(condition, text)
#endif
#define TG_PORT_LIST_ADD(type, name)                                                                                            \
	__attribute__((constructor)) static void tg_port_add_##name(void)                                                       \
	{                                                                                                                       \
		static struct tg_port_item entry = {(void *)&name, NULL};                                                       \
                                                                                                                                \
		tg_port_list_add(&tg_port_list_##type, &entry);                                                                 \
	}

/** @endcond */

/** @name Checking a port
 * @{
 */

/**
 * Tries the functions above on the device, and says with tg_port_log() what's wrong. In firmware/port/check/tg_port_check.c, which a
 * build for testing adds. It writes to storage, under names of its own, and to the last page of the update slot, so not while
 * an update is under way.
 *
 * @return how many checks failed.
 */
int tg_port_check(void);

/** @} */

/** @name What a port tells Tracegale
 * @{
 */

/** Adds a line to the logs sent to the server, with CONFIG_TRACEGALE_LOGS: call it from the application's own logging. Never from
 *  tg_port_log(), whose lines would then make more lines. */
void tracegale_log(int level, const char *module, const char *text, size_t len);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* TRACEGALE_PORT_H_ */
