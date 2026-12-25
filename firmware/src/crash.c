/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Sends a stored coredump using "Device to server" in docs/protocol/README.md. It uses only Zephyr's backend-neutral
 * coredump calls, so it works with any backend that stores a dump.
 *
 * The device keeps no transfer state: the server finds an upload by its SHA-256, so after a dropped connection or a reboot
 * sending XFER_START again resumes it.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/debug/coredump.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <tracegale/tracegale.h>

#include "build_id.h"
#include "crash.h"
#include "event.h"
#include "service.h"
#include "sha256.h"
#include "wire.h"

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

/* The most an XFER_CHUNK adds around its data, from "Cost per message" in docs/protocol/README.md. */
#define CHUNK_OVERHEAD 25
/* Give up on a dump the server keeps refusing as damaged, rather than send it forever. */
#define MAX_HASH_MISMATCHES 3
/* The most chunks one upload takes, so that a server that's been broken into can't keep a device sending: it has to take this much of
 * each, and a few more are for chunks whose reply was lost.
 */
#define CHUNK_LEAST 64
#define CHUNKS_SPARE 8

static uint8_t hash_mismatches;

struct xfer_status {
	uint32_t xfer_id;
	uint32_t next_offset;
	uint32_t chunk_max;
	bool complete;
};

size_t tg_crash_pending(void)
{
	int size = coredump_query(COREDUMP_QUERY_GET_STORED_DUMP_SIZE, NULL);

	return size > 0 ? (size_t)size : 0;
}

static void erase(void)
{
	(void)coredump_cmd(COREDUMP_CMD_ERASE_STORED_DUMP, NULL);
	hash_mismatches = 0;
#if defined(CONFIG_TRACEGALE_CRASH_KEEP)
	tg_crash_kept_next();
#endif
}

#if !defined(__ZEPHYR__)
/* A port knows itself which image crashed. */
size_t tg_crash_stored_build_id(uint8_t *out, size_t cap)
{
	return tg_port_crash_build_id(out, cap);
}

uint8_t tg_crash_stored_flags(void)
{
	return 0;
}
#elif !defined(CONFIG_TRACEGALE_CRASH_RAM)
/*
 * With one of Zephyr's own backends, nothing recorded which image crashed. The running image is the best answer, and is
 * wrong only when the image was replaced between the crash and its upload. The server then can't find the right symbols.
 */
size_t tg_crash_stored_build_id(uint8_t *out, size_t cap)
{
	const uint8_t *id;
	size_t len = MIN(tg_build_id(&id), cap);

	memcpy(out, id, len);
	return len;
}

uint8_t tg_crash_stored_flags(void)
{
	return 0;
}
#endif

static int copy(size_t offset, uint8_t *out, size_t len)
{
	struct coredump_cmd_copy_arg arg = {.offset = offset, .buffer = out, .length = len};
	int rc = coredump_cmd(COREDUMP_CMD_COPY_STORED_DUMP, &arg);

	return rc == (int)len ? 0 : -TRACEGALE_ERR_STORAGE;
}

/* The upload under way. */
static struct {
	size_t size;
	/* Its SHA-256, taken a part at a time before the first message: how far it is, and then the hash. */
	size_t hashed;
	uint8_t digest[TG_SHA256_SIZE];
	uint32_t id;
	/* The chunk that was sent, once the server has said where to start. */
	bool sending;
	uint32_t offset;
	uint32_t chunks;
	uint8_t stalled;
	bool restarted;
	/* Uploads finished on this connection. */
	uint8_t finished;
} up;

/* Hashing gives the application its turn this often. */
#define HASH_STEP_BYTES 4096

/* Reads the XFER_STATUS a message should get back. Bad data can only fail this attempt. */
static int read_status(struct tg_session *session, struct xfer_status *status)
{
	struct tg_message reply;
	uint32_t code = 0;

	if (tg_read_message(session->buf, session->len, &reply) != 0 || reply.id != up.id) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	if (reply.type == TG_ERROR) {
		(void)tg_read_uint(&reply, 0, &code);
		session->detail = code;
		return -TRACEGALE_ERR_SERVER;
	}
	if (reply.type != TG_XFER_STATUS || !tg_read_uint(&reply, 0, &status->xfer_id) ||
	    !tg_read_uint(&reply, 1, &status->next_offset) || !tg_read_uint(&reply, 2, &status->chunk_max) ||
	    !tg_read_bool(&reply, 3, &status->complete)) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	return 0;
}

/* The message that starts the upload, or continues one the server has part of. */
static int write_start(struct tg_session *session)
{
	uint8_t build_id[TG_BUILD_ID_MAX];
	size_t build_id_len = tg_crash_stored_build_id(build_id, sizeof(build_id));
	uint8_t flags = tg_crash_stored_flags();
	struct tg_writer w;

	up.id = session->new_id();
	up.sending = false;
	up.chunks = 0;
	tg_write_begin(&w, session->buf, session->cap, TG_XFER_START, up.id, 3 + (build_id_len > 0) + (flags != 0));
	tg_write_uint(&w, 0, TG_XFER_KIND_COREDUMP);
	tg_write_uint(&w, 1, up.size);
	tg_write_bytes(&w, 2, up.digest, TG_SHA256_SIZE);
	if (build_id_len > 0) {
		tg_write_bytes(&w, 3, build_id, build_id_len);
	}
	if (flags != 0) {
		tg_write_uint(&w, 4, flags);
	}
	session->len = w.len;
	return w.overflow ? -TRACEGALE_ERR_TOO_LARGE : TG_STEP_SEND;
}

static int write_chunk(struct tg_session *session, const struct xfer_status *status)
{
	uint32_t offset = status->next_offset;
	struct tg_writer w;

	if (offset >= up.size || status->chunk_max == 0 || up.stalled > 2 || up.chunks >= up.size / CHUNK_LEAST + CHUNKS_SPARE) {
		/* The server has all of it but hasn't accepted it, or isn't making progress, or hardly any. */
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	size_t len = MIN(MIN((size_t)status->chunk_max, session->cap - CHUNK_OVERHEAD), up.size - offset);

	up.id = session->new_id();
	up.sending = true;
	up.offset = offset;
	up.chunks++;
	tg_write_begin(&w, session->buf, session->cap, TG_XFER_CHUNK, up.id, 3);
	tg_write_uint(&w, 0, status->xfer_id);
	tg_write_uint(&w, 1, offset);
	uint8_t *data = tg_write_bytes_reserve(&w, 2, len);

	if (data == NULL) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	int rc = copy(offset, data, len);

	if (rc != 0) {
		return rc;
	}
	LOG_DBG("Sending bytes %u to %u, message %u", offset, (unsigned int)(offset + len), up.id);
	session->len = w.len;
	return TG_STEP_SEND;
}

/* What to do with the stored dump after the server refused it. */
static void refused(uint32_t code)
{
	switch (code) {
	case TG_WIRE_ERR_HASH_MISMATCH:
		if (++hash_mismatches >= MAX_HASH_MISMATCHES) {
			LOG_ERR("Server keeps finding the crash damaged, so it's erased");
			erase();
		}
		break;
	case TG_WIRE_ERR_TOO_LARGE:
	case TG_WIRE_ERR_UNSUPPORTED_KIND:
		/* This server will never take it. */
		LOG_WRN("Server doesn't accept this crash (error %u), so it's erased", code);
		erase();
		break;
	default:
		break;
	}
}

/* Crashes sent since boot, for status. */
static uint32_t crashes_sent;

uint32_t tg_crash_sent(void)
{
	return crashes_sent;
}

/* Hashes the next part of the dump, and once all of it is hashed, starts the upload. */
static int hash_step(struct tg_session *session)
{
	size_t stop = MIN(up.size, up.hashed + HASH_STEP_BYTES);
	size_t scratch;
	struct tg_sha256 *sha = tg_session_hash(session, &scratch);

	while (up.hashed < stop) {
		size_t len = MIN(scratch, stop - up.hashed);
		int rc = copy(up.hashed, session->buf, len);

		if (rc != 0) {
			return rc;
		}
		tg_sha256_update(sha, session->buf, len);
		up.hashed += len;
	}
	if (up.hashed < up.size) {
		return TG_STEP_AGAIN;
	}
	tg_sha256_final(sha, up.digest);

	int next = write_start(session);

	LOG_INF("Sending a crash of %u bytes, message %u", (unsigned int)up.size, up.id);
	return next;
}

/* Takes up the stored crash, if there is one. There can be two: the newest in RAM, then an older one that was kept in flash. */
static int next_crash(struct tg_session *session)
{
	size_t scratch;

	up.size = tg_crash_pending();
	if (up.size == 0 || up.finished == 2) {
		return TG_STEP_DONE;
	}
	if (session->cap <= CHUNK_OVERHEAD + 16) {
		return -TRACEGALE_ERR_TOO_LARGE;
	}
	up.hashed = 0;
	up.stalled = 0;
	up.restarted = false;
	tg_sha256_init(tg_session_hash(session, &scratch));
	return hash_step(session);
}

static int reply_step(struct tg_session *session)
{
	struct xfer_status status;
	int rc = read_status(session, &status);

	if (rc == -TRACEGALE_ERR_SERVER && session->detail == TG_WIRE_ERR_UNKNOWN_TRANSFER && up.sending && !up.restarted) {
		/* The server dropped it, for example after it expired: start again, once. */
		up.restarted = true;
		return write_start(session);
	}
	if (rc == -TRACEGALE_ERR_SERVER) {
		LOG_WRN("Server refused the crash: error %d", session->detail);
		refused(session->detail);
	}
	if (rc != 0) {
		return rc;
	}
	if (up.sending) {
		up.stalled = status.next_offset <= up.offset ? up.stalled + 1 : 0;
	}
	if (!status.complete) {
		return write_chunk(session, &status);
	}
	LOG_INF("Crash sent, message %u", up.id);
	erase();
	crashes_sent++;
	tg_event(TRACEGALE_EVENT_CRASH_SENT, 0, 0);
	up.finished++;
	return next_crash(session);
}

static int crash_step(struct tg_session *session, enum tg_event event)
{
	switch (event) {
	case TG_EVENT_START:
		up.finished = 0;
		return next_crash(session);
	case TG_EVENT_NEXT:
		return hash_step(session);
	case TG_EVENT_REPLY:
		return reply_step(session);
	default:
		return session->rc;
	}
}

TG_SERVICE_DEFINE(10, crash, .name = "Crash", .priority = TRACEGALE_PRIORITY_HIGH,
		  .flags = TG_SERVICE_REPORT | TG_SERVICE_SHOWS_ID, .step = crash_step);
