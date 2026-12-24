/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tries the connection to the server step by step, and says what's wrong with it: for whoever writes one, such as for a modem, to run
 * on the device. It speaks to the real server, with messages that change nothing there: HELLO, which every check-in sends, and
 * messages of a type that no server knows, which it refuses by their number.
 */

#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include <tracegale/tracegale.h>

#include "core.h"
#include "store.h"
#include "transport.h"
#include "wire.h"

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

/* No message type of the protocol, so the server answers with ERR_UNKNOWN_TYPE and the message's ID. */
#define TYPE_NONE        99U
#define ERR_MALFORMED    1U
#define ERR_UNKNOWN_TYPE 3U

#define CONNECT_MAX_S 120
#define CALL_MAX_MS   1000
#define LOOK_MS       5
#define RECONNECTS    5
/* A small network stack gives a closed connection's memory back a little later. */
#define PAUSE_MS      3000
#define PAUSES        3
#define AT_ONCE       4

static struct {
	const struct tg_link *link;
	/* Its calls wait: a tg_transport. */
	bool waits;
	uint8_t *buf;
	size_t cap;
	int wrong;
	int detail;
	/* The call that took longest. */
	uint32_t longest_ms;
	const char *longest;
	/* How long the last connection took to open, and whether one opened only after a pause. */
	uint32_t opened_ms;
	bool late;
	void (*say)(bool wrong, const char *text);
	char line[200];
} c;

/* One finding, for whoever asked: the shell, or the log. */
static void say(bool wrong, const char *format, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 2, 3)))
#endif
	;

static void say(bool wrong, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	(void)vsnprintk(c.line, sizeof(c.line), format, args);
	va_end(args);
	c.say(wrong, c.line);
}

#define SAY(...)       say(false, __VA_ARGS__)
#define SAY_WRONG(...) say(true, __VA_ARGS__)
#define WRONG(...)                                                                                                              \
	do {                                                                                                                    \
		c.wrong++;                                                                                                      \
		SAY_WRONG("WRONG: " __VA_ARGS__);                                                                               \
	} while (0)

static void took(const char *call, uint32_t started)
{
	uint32_t ms = k_uptime_get_32() - started;

	if (ms >= c.longest_ms) {
		c.longest_ms = ms;
		c.longest = call;
	}
}

/* Each calls as the core does, again and again while it's busy. @return 0, or a negative tracegale_error. */

static int link_open(void)
{
	k_timepoint_t until = sys_timepoint_calc(K_SECONDS(CONNECT_MAX_S));
	uint32_t began = k_uptime_get_32();

	for (;;) {
		uint32_t started = k_uptime_get_32();

		c.detail = 0;
		int rc = c.link->open(&c.detail);

		took("open()", started);
		c.opened_ms = k_uptime_get_32() - began;
		if (rc != TG_LINK_BUSY) {
			return rc;
		}
		if (sys_timepoint_expired(until)) {
			c.link->close();
			return -TRACEGALE_ERR_TIMEOUT;
		}
		k_msleep(LOOK_MS);
	}
}

static void link_close(void)
{
	uint32_t started = k_uptime_get_32();

	c.link->close();
	took("close()", started);
}

static int link_send(size_t len)
{
	k_timepoint_t until = sys_timepoint_calc(K_MSEC(CONFIG_TRACEGALE_TIMEOUT_MS));

	for (;;) {
		uint32_t started = k_uptime_get_32();

		c.detail = 0;
		int rc = c.link->send(c.buf, len, &c.detail);

		took("send()", started);
		if (rc != TG_LINK_BUSY) {
			return rc;
		}
		if (sys_timepoint_expired(until)) {
			return -TRACEGALE_ERR_TIMEOUT;
		}
		k_msleep(LOOK_MS);
	}
}

/* The next reply's ID, and the server's error code in it, or 0. */
static int link_receive(uint32_t *id, uint32_t *code)
{
	k_timepoint_t until = sys_timepoint_calc(K_MSEC(CONFIG_TRACEGALE_TIMEOUT_MS));
	struct tg_message msg;
	size_t len = 0;

	for (;;) {
		uint32_t started = k_uptime_get_32();

		c.detail = 0;
		int rc = c.link->receive(c.buf, c.cap, &len, &c.detail);

		took("receive()", started);
		if (rc < 0) {
			return rc;
		}
		if (rc == 0) {
			break;
		}
		if (sys_timepoint_expired(until)) {
			return -TRACEGALE_ERR_TIMEOUT;
		}
		k_msleep(LOOK_MS);
	}
	c.detail = tg_read_message(c.buf, len, &msg);
	if (c.detail != 0) {
		return -TRACEGALE_ERR_BAD_REPLY;
	}
	*id = msg.id;
	*code = 0;
	if (msg.type == TG_ERROR) {
		(void)tg_read_uint(&msg, 0, code);
	}
	return 0;
}

static int hello(uint32_t *code)
{
	const uint32_t want = 0x7e0000 + (k_uptime_get_32() & 0xffff);
	uint32_t id = 0;
	int rc = link_send(tg_core_write_hello(want));

	if (rc == 0) {
		rc = link_receive(&id, code);
	}
	return rc == 0 && id != want ? -TRACEGALE_ERR_BAD_REPLY : rc;
}

/* A message of a type that no server knows, with this many bytes in it. @return its length. */
static size_t write_unknown(uint32_t id, size_t bytes)
{
	/* What makes a modem in text mode, or one that reads commands, act on its own. */
	static const char tricky[] = "\r\nOK\r\n+++\x1a\x1b\r\nAT\r\n";
	struct tg_writer w;
	uint8_t *data;

	tg_write_begin(&w, c.buf, c.cap, TYPE_NONE, id, bytes > 0 ? 1 : 0);
	data = bytes > 0 ? tg_write_bytes_reserve(&w, 0, bytes) : NULL;
	for (size_t i = 0; data != NULL && i < bytes; i++) {
		data[i] = i < sizeof(tricky) ? (uint8_t)tricky[i] : (uint8_t)(i * 167 + 13);
	}
	return w.overflow ? 0 : w.len;
}

static bool connect_again(const char *before)
{
	int rc = link_open();

	for (int i = 0; i < PAUSES && rc != 0; i++) {
		k_msleep(PAUSE_MS);
		rc = link_open();
		c.late = c.late || rc == 0;
	}
	if (rc != 0) {
		WRONG("%s, it didn't connect: error %d (%s), detail %d", before, -rc, tg_error_name(rc), c.detail);
	}
	return rc == 0;
}

static bool check_hello(void)
{
	uint32_t code = 0, connected;
	int rc;

	if (!connect_again("At the start")) {
		return false;
	}
	connected = k_uptime_get_32();
	if (!c.waits) {
		size_t len = 0;

		rc = c.link->receive(c.buf, c.cap, &len, &c.detail);
		if (rc != TG_LINK_BUSY) {
			WRONG("receive() returned %d where nothing was sent, rather than TG_LINK_BUSY", rc);
		}
	}
	rc = hello(&code);
	link_close();
	if (rc != 0 || code != 0) {
		WRONG("a check-in got no good reply: error %d (%s), detail %d, the server's code %u", -rc, tg_error_name(rc), c.detail, code);
		return false;
	}
	SAY("it connected in %u ms, and a check-in took %u ms", c.opened_ms, k_uptime_get_32() - connected);
	return true;
}

/* The server repeats a message's ID in its reply, so 64 IDs of 4 bytes try every byte value, both ways. */
static void check_every_byte(void)
{
	uint32_t id = 0, code = 0;
	int damaged = 0, rc;

	if (!connect_again("After the first connection")) {
		return;
	}
	for (uint32_t i = 0; i < 256; i += 4) {
		uint32_t want = (i << 24) | ((i + 1) << 16) | ((i + 2) << 8) | (i + 3);

		rc = link_send(write_unknown(want, 0));
		if (rc == 0) {
			rc = link_receive(&id, &code);
		}
		if (rc != 0 && rc != -TRACEGALE_ERR_BAD_REPLY) {
			WRONG("a small message with the bytes %02x to %02x got no reply: error %d (%s), detail %d", i, i + 3, -rc,
			      tg_error_name(rc), c.detail);
			link_close();
			return;
		}
		if (rc != 0 || id != want) {
			damaged++;
			if (damaged == 1) {
				WRONG("the bytes %02x to %02x don't pass unchanged. The link has to carry every byte value: turn off text modes",
				      i, i + 3);
			}
		}
	}
	link_close();
	if (damaged == 0) {
		SAY("every byte value passes, both ways");
	}
}

static void check_largest(void)
{
	const uint32_t want = 0x7d000001;
	/* A message's own fields take up to 14 bytes around the data. */
	size_t len = write_unknown(want, c.cap - 14);
	uint32_t id = 0, code = 0;
	int rc;

	if (!connect_again("Before the largest message")) {
		return;
	}
	/* Again, since connecting may have used the buffer. */
	len = write_unknown(want, c.cap - 14);
	rc = link_send(len);
	if (rc == 0) {
		rc = link_receive(&id, &code);
	}
	link_close();
	if (rc != 0) {
		WRONG("a message of %u bytes got no reply: error %d (%s), detail %d", (unsigned int)len, -rc, tg_error_name(rc), c.detail);
	} else if (id != want || code != ERR_UNKNOWN_TYPE) {
		WRONG("a message of %u bytes arrived damaged: the server's code was %u%s", (unsigned int)len, code,
		      code == ERR_MALFORMED ? ", malformed" : "");
	} else {
		SAY("a message of %u bytes arrives whole", (unsigned int)len);
	}
}

static void check_several_at_once(void)
{
	const uint32_t first = 0x7c000000;
	uint32_t seen = 0, id = 0, code = 0;
	int rc = 0;

	if (!connect_again("Before several messages at once")) {
		return;
	}
	tg_link_pipeline(true);
	for (uint32_t i = 0; i < AT_ONCE && rc == 0; i++) {
		rc = link_send(write_unknown(first + i, 40));
	}
	for (uint32_t i = 0; i < AT_ONCE && rc == 0; i++) {
		rc = link_receive(&id, &code);
		if (rc == 0 && id - first < AT_ONCE) {
			seen |= BIT(id - first);
		}
	}
	tg_link_pipeline(false);
	link_close();
	if (rc != 0 || seen != BIT_MASK(AT_ONCE)) {
		WRONG("of %d messages on their way at once, not each got its reply: error %d (%s), detail %d", AT_ONCE, -rc, tg_error_name(rc),
		      c.detail);
	} else {
		SAY("%d messages on their way at once each get their reply", AT_ONCE);
	}
}

static void check_reconnecting(void)
{
	uint32_t code = 0;

	for (int i = 0; i < RECONNECTS; i++) {
		if (!connect_again("Connecting again and again")) {
			return;
		}
		int rc = hello(&code);

		link_close();
		if (rc != 0 || code != 0) {
			WRONG("connection %d of %d in a row got no good reply: error %d (%s), detail %d", i + 1, RECONNECTS, -rc,
			      tg_error_name(rc), c.detail);
			return;
		}
	}
	SAY("%d connections in a row work", RECONNECTS);
}

/* As when the device is erased while it connects. */
static void check_stopping(void)
{
	uint32_t code = 0;
	int rc = c.link->open(&c.detail);

	if (rc != TG_LINK_BUSY) {
		if (rc == 0) {
			link_close();
		}
		return;
	}
	link_close();
	if (!connect_again("After close() while it was connecting")) {
		return;
	}
	rc = hello(&code);
	link_close();
	if (rc != 0 || code != 0) {
		WRONG("after close() while it was connecting, a check-in got no good reply: error %d (%s), detail %d", -rc, tg_error_name(rc),
		      c.detail);
	} else {
		SAY("close() stops it while it connects, and it connects again");
	}
}

/* The one mistake that everything else seems to work with. */
static void check_wrong_server(void)
{
	uint32_t code = 0;
	int rc = tg_store_switch_ca();

	if (rc == -ENOTSUP) {
		SAY("whether it verifies the server wasn't checked, since its CA can't be changed here");
		return;
	}
	if (rc == 0) {
		rc = link_open();
		if (rc == 0) {
			/* A link can connect only when there's something to send. */
			rc = hello(&code);
			link_close();
		}
		if (rc == 0) {
			WRONG("IT DOESN'T VERIFY THE SERVER. With a CA that isn't the server's, it connected all the same, so anyone could "
			      "pose as the server");
		} else {
			SAY("a server that isn't from the device's CA is refused: error %d (%s), detail %d", -rc, tg_error_name(rc), c.detail);
		}
	}
	/* The CA is the server's again. */
	if (tg_store_switch_ca() == 0 && connect_again("With the server's CA back in place")) {
		link_close();
	}
}

int tg_link_check(void (*to)(bool wrong, const char *text))
{
	memset(&c, 0, sizeof(c));
	c.say = to;
	if (!tg_store_ready()) {
		SAY_WRONG("the device has no server and credentials to try it with");
		return -TRACEGALE_ERR_NOT_PROVISIONED;
	}
	tg_core_exclusive_begin();
	c.link = tg_link_get();
	c.waits = tg_link_waits();
	c.buf = tg_core_buffer(&c.cap);
	if (check_hello()) {
		check_every_byte();
		check_largest();
		if (c.link->pipeline) {
			check_several_at_once();
		}
		check_reconnecting();
		if (!c.waits) {
			check_stopping();
		}
		check_wrong_server();
	}
	/* Tracegale's own thread and tracegale_check_in() may wait, and then connecting does. */
	if (IS_ENABLED(CONFIG_TRACEGALE_TRANSPORT_CUSTOM) && !c.waits && c.longest_ms > CALL_MAX_MS) {
		WRONG("%s took %u ms. A tg_link's calls have to return, and be called again", c.longest, c.longest_ms);
	}
	tg_core_exclusive_end();
	if (c.late) {
		SAY("some connections opened only after a pause of %d s: a closed one's memory is given back late", PAUSE_MS / 1000);
	}
	if (c.wrong == 0) {
		SAY("it passed. Its longest call took %u ms, in %s. Not checked: whether it refuses a wrong server name", c.longest_ms, c.longest);
	} else {
		SAY_WRONG("%d checks failed", c.wrong);
	}
	return c.wrong;
}

static void to_log(bool wrong, const char *text)
{
	if (wrong) {
		LOG_ERR("Connection: %s", text);
	} else {
		LOG_INF("Connection: %s", text);
	}
}

int tracegale_check_link(void)
{
	return tg_core_check_link(to_log);
}
