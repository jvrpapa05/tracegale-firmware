/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * tracegale/port.h for Linux: the example to start a port from. Storage is a file for each value, in the folder that
 * TRACEGALE_PORT_FOLDER names, or the current one. There's no update slot here, since a program isn't installed by a bootloader;
 * port/test/port_sim.c has those functions.
 */

#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

#include <tracegale/port.h>

int64_t tg_port_uptime_ms(void)
{
	static int64_t started;
	struct timespec now;
	int64_t ms;

	clock_gettime(CLOCK_MONOTONIC, &now);
	ms = (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
	if (started == 0) {
		started = ms - 1;
	}
	return ms - started;
}

uint32_t tg_port_random(void)
{
	uint32_t value = 0;

	if (getrandom(&value, sizeof(value), 0) != sizeof(value)) {
		value = (uint32_t)tg_port_uptime_ms() * 2654435761U;
	}
	return value;
}

void tg_port_sleep_ms(uint32_t ms)
{
	struct timespec left = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000};

	while (nanosleep(&left, &left) != 0 && errno == EINTR) {
	}
}

/* Where a microcontroller turns interrupts off, a program keeps its other threads out. */
static pthread_mutex_t critical = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;

unsigned int tg_port_critical_begin(void)
{
	pthread_mutex_lock(&critical);
	return 0;
}

void tg_port_critical_end(unsigned int state)
{
	(void)state;
	pthread_mutex_unlock(&critical);
}

void tg_port_log(int level, const char *format, ...)
{
	static const char names[] = "?EWID";
	int64_t now = tg_port_uptime_ms();
	va_list args;

	fprintf(stderr, "[%lld.%03lld] <%c> tracegale: ", (long long)(now / 1000), (long long)(now % 1000), names[level]);
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	fputc('\n', stderr);
}

/* The program ends, and whatever started it starts it again. */
void tg_port_restart(void)
{
	exit(75);
}

uint32_t tg_port_reset_reason(void)
{
	return 0;
}

/* The program itself is the first object, and the linker's --build-id leaves a note in it. */
static int find_build_id(struct dl_phdr_info *object, size_t size, void *found)
{
	(void)size;
	for (int i = 0; i < object->dlpi_phnum; i++) {
		const ElfW(Phdr) *part = &object->dlpi_phdr[i];
		const uint8_t *at = (const uint8_t *)(object->dlpi_addr + part->p_vaddr), *end = at + part->p_memsz;

		while (part->p_type == PT_NOTE && at + sizeof(ElfW(Nhdr)) <= end) {
			const ElfW(Nhdr) *note = (const ElfW(Nhdr) *)at;
			const uint8_t *data = at + sizeof(*note) + ((note->n_namesz + 3) & ~3U);

			if (note->n_type == NT_GNU_BUILD_ID && note->n_namesz == 4) {
				((const uint8_t **)found)[0] = data;
				return (int)note->n_descsz;
			}
			at = data + ((note->n_descsz + 3) & ~3U);
		}
	}
	return -1;
}

size_t tg_port_build_id(const uint8_t **id)
{
	int len = dl_iterate_phdr(find_build_id, id);

	return len > 0 ? (size_t)len : 0;
}

/* A program has no hardware of its own, so Tracegale makes a random serial number and keeps it. */
int tg_port_device_id(uint8_t *id, size_t cap)
{
	(void)id;
	(void)cap;
	return -ENOTSUP;
}

int tg_port_mutex_lock(void **mutex, int64_t timeout_ms)
{
	pthread_mutex_t *made;

	tg_port_critical_begin();
	if (*mutex == NULL) {
		pthread_mutexattr_t recursive;

		made = malloc(sizeof(*made));
		if (made == NULL) {
			abort();
		}
		pthread_mutexattr_init(&recursive);
		pthread_mutexattr_settype(&recursive, PTHREAD_MUTEX_RECURSIVE);
		pthread_mutex_init(made, &recursive);
		pthread_mutexattr_destroy(&recursive);
		*mutex = made;
	}
	made = *mutex;
	tg_port_critical_end(0);
	if (timeout_ms < 0) {
		return -pthread_mutex_lock(made);
	}

	struct timespec until;

	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_sec += timeout_ms / 1000;
	until.tv_nsec += (timeout_ms % 1000) * 1000000;
	if (until.tv_nsec >= 1000000000) {
		until.tv_sec++;
		until.tv_nsec -= 1000000000;
	}
	return -pthread_mutex_timedlock(made, &until);
}

void tg_port_mutex_unlock(void **mutex)
{
	pthread_mutex_unlock(*mutex);
}

void *tg_port_thread(void)
{
	static __thread char here;

	return &here;
}

/* --- Storage: written beside the old value, and then put in its place, which is one step --- */

static void path_of(char *path, size_t cap, const char *name, const char *ending)
{
	const char *folder = getenv("TRACEGALE_PORT_FOLDER");
	int len = snprintf(path, cap, "%s/", folder != NULL ? folder : ".");

	for (const char *c = name; *c != '\0' && len < (int)cap - 1; c++) {
		path[len++] = *c == '/' ? '-' : *c;
	}
	snprintf(&path[len], cap - (size_t)len, "%s", ending);
}

int tg_port_storage_write(const char *name, const void *data, size_t len)
{
	char path[256], beside[256];
	int fd, rc = 0;

	path_of(path, sizeof(path), name, "");
	path_of(beside, sizeof(beside), name, ".new");
	/* It can be the device's private key, so it's for its owner only. */
	fd = open(beside, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0) {
		return -errno;
	}
	if (write(fd, data, len) != (ssize_t)len || fsync(fd) != 0) {
		rc = -EIO;
	}
	if (close(fd) != 0 || (rc == 0 && rename(beside, path) != 0)) {
		rc = -EIO;
	}
	return rc;
}

int tg_port_storage_read(const char *name, void *data, size_t cap)
{
	char path[256];
	off_t len;
	int fd;

	path_of(path, sizeof(path), name, "");
	fd = open(path, O_RDONLY);
	if (fd < 0) {
		return -errno;
	}
	len = lseek(fd, 0, SEEK_END);
	if (len > 0 && cap > 0) {
		size_t want = (size_t)len < cap ? (size_t)len : cap;

		lseek(fd, 0, SEEK_SET);
		if (read(fd, data, want) != (ssize_t)want) {
			len = -EIO;
		}
	}
	close(fd);
	return (int)len;
}

int tg_port_storage_delete(const char *name)
{
	char path[256];

	path_of(path, sizeof(path), name, "");
	return unlink(path) == 0 || errno == ENOENT ? 0 : -errno;
}
