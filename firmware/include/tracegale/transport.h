/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief For a connection Tracegale doesn't provide: CONFIG_TRACEGALE_TRANSPORT_CUSTOM.
 *
 * Use it for a link Tracegale has no binding for, such as a cellular modem that runs TLS and MQTT itself on AT commands. The
 * application provides tg_transport_get(), whose calls may wait, or tg_link_get(), whose calls don't: for an application whose
 * own loop calls tracegale_run_engine(). This header is the whole contract: it stays stable between releases, and nothing else in
 * Tracegale's source is needed.
 *
 * Credentials. Provisioning and enrollment store the server's CA, the device certificate and its private key, in DER form,
 * and open() reads them with tg_store_credential(). A link that keeps credentials of its own, such as a modem's file system,
 * writes them there in open(), when they differ from what it holds, and removes them in erase(). Tracegale's own credential
 * backends, the tg_cred_*() functions in its source, are never called with a custom transport: an application that defines
 * them has them ignored. The private key also stays in Tracegale's settings storage, in plain flash unless the application
 * encrypts it, as with Zephyr's own TLS.
 *
 * Threads and stack. With CONFIG_TRACEGALE_AUTOSTART, every call to the transport comes from Tracegale's own thread, whose
 * stack is CONFIG_TRACEGALE_STACK_SIZE: 2048 bytes by default with a custom transport. A driver with line buffers, such as
 * one for AT commands, often needs more; tracegale_get_status() reports what's left in stack_free. Without AUTOSTART, the
 * calls come from the thread that calls tracegale_check_in() or tracegale_run_engine(), whose stack must hold them, and
 * CONFIG_TRACEGALE_STACK_SIZE doesn't exist. During an update the same thread also erases and writes flash and hashes the image,
 * so allow about 1.5 KB more than the transport needs by itself.
 *
 * Buffers. A message and its reply are up to CONFIG_TRACEGALE_MAX_MESSAGE bytes, whose default doubles from 512 to 1024
 * when updates are on (CONFIG_TRACEGALE_OTA). The transport's own buffers must follow it.
 *
 * Lifecycle. All calls come from one thread at a time: Tracegale's own, or the caller of tracegale_check_in() or
 * tracegale_run_engine() without CONFIG_TRACEGALE_AUTOSTART. Each attempt is:
 *
 *     open() -> exchange() ... exchange() -> close()
 *
 * - close() can come early, instead of the next exchange(): when the device is erased or provisioned while an attempt is under
 *   way, that ends it. If tracegale_run_engine() was running it, close() is called by the thread that erases or provisions.
 * - close() follows every open() that returned 0, even when an exchange() failed. It is NOT called after a failed open(),
 *   so open() cleans up after itself when it fails.
 * - exchange() sends one Tracegale message and returns the next reply. The core checks the reply's type and message ID, so a
 *   transport passes on whatever came back, and needn't read the messages. The bytes are binary CBOR: the link must carry
 *   every byte value. An MQTT stack that insists on UTF-8 payloads must have that check turned off.
 * - Each call returns 0 or a negative tracegale_error. *detail is free for the transport's own code, such as an errno, a
 *   modem's error code or the step that failed. It's shown in tracegale_status.last_error_detail and the shell, and
 *   nowhere else, so make it useful to whoever reads the device's log.
 * - Errors that matter to the core: TRACEGALE_ERR_TIMEOUT and TRACEGALE_ERR_CONNECT, TRACEGALE_ERR_DNS, TRACEGALE_ERR_TLS
 *   and TRACEGALE_ERR_REFUSED all just fail the attempt, and the core backs off. TRACEGALE_ERR_TOO_LARGE means the reply
 *   didn't fit rx_cap. None of them are retried within the attempt.
 * - exchange() may try again by itself when the connection failed before any of the message was sent. Once some of it may have
 *   reached the server, return the error, and the core sends what wasn't acknowledged at its next attempt. The server recognises
 *   a repeated message of almost every type, but a METRICS message whose reply was lost has its counters counted twice, and an
 *   IMG_RESULT that reports a failure counts as two failures, of which three end the update for that device.
 * - After a report of metrics or logs is lost, the core still asks for an update in the same attempt, so exchange() can be called
 *   again after it returned an error. On a link with one connection for the whole attempt, fail that call at once.
 *
 * The server must always be verified: its certificate chain and signature, against the CA from tg_store_credential(), and
 * the host name. A modem that can't check the name must at least refuse a certificate that isn't for server authentication,
 * since the same CA signs the devices' certificates: see "Your own connection" in docs/firmware/README.md. Checking expiry needs the time, which a device without a clock doesn't have before it connects. Tracegale's
 * own TLS on Zephyr checks expiry only if the application turns on CONFIG_MBEDTLS_HAVE_TIME_DATE and keeps the clock set.
 * The server's CA is private to one server, so an expired certificate isn't one a stranger could have obtained. A modem that
 * refuses to connect without a clock can be told the time, or have its expiry check turned off; the chain, signature and
 * name checks must stay on.
 *
 * If the link is usually off, as with a modem powered only for a moment, see tracegale_link_set() and tracegale_check_in()
 * in tracegale.h.
 */

#ifndef TRACEGALE_TRANSPORT_H_
#define TRACEGALE_TRANSPORT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <tracegale/identity.h>
#include <tracegale/tracegale.h>

#ifdef __cplusplus
extern "C" {
#endif

struct tg_transport {
	/** Connects to the provisioned server: tg_store_host() and tg_store_port(). */
	int (*open)(int *detail);
	/** Sends one message of tx_len bytes, and waits for the reply, which goes in rx, up to rx_cap bytes. */
	int (*exchange)(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail);
	/** Disconnects, after an open() that worked. */
	void (*close)(void);
	/**
	 * Optional, NULL if not needed. Removes the credentials the link keeps of its own, such as files in a modem, when the
	 * device is erased with tracegale_provision_erase() or `tracegale erase`. Called on the caller's thread, never during
	 * an attempt. A link that's off may remember to remove them when it next can, before anything else: Tracegale won't call
	 * open() on a device that isn't provisioned. @return 0, or a negative tracegale_error, which the erase returns.
	 */
	int (*erase)(void);
	/**
	 * Optional, both or neither. send() sends one message without waiting for its reply, and receive() waits for the next
	 * reply to any message sent, up to CONFIG_TRACEGALE_TIMEOUT_MS, in whatever order the replies come. With them, an
	 * update's download keeps several requests in flight (CONFIG_TRACEGALE_OTA_WINDOW), which on a slow link makes it
	 * several times faster. Without them, exchange() is used for everything. Only a download uses them, between exchange()
	 * calls, on the same thread; replies are told apart by their message ID, so the transport passes them on as they come.
	 */
	int (*send)(const uint8_t *tx, size_t tx_len, int *detail);
	int (*receive)(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail);
};

/** Provided by the application with CONFIG_TRACEGALE_TRANSPORT_CUSTOM, unless it provides tg_link_get(). */
const struct tg_transport *tg_transport_get(void);

/** What a tg_link's calls return while there's nothing to do but wait. Not an error: those are negative. */
#define TG_LINK_BUSY 1

/**
 * A connection whose calls never wait, for tracegale_run_engine(): the application's loop gets its turn back after every
 * call. Provide tg_link_get() instead of tg_transport_get(). A tg_transport keeps working, and its calls then hold up
 * tracegale_run_engine() for as long as they take. What this file says of credentials, buffers and verifying the server holds
 * for both.
 *
 *     open() until it isn't TG_LINK_BUSY -> send() likewise -> receive() likewise -> ... -> close()
 *
 * open(), send() and receive() are called again while they return TG_LINK_BUSY, a few milliseconds apart, from one thread at a
 * time but not always the same one. Each returns 0 once it's done, or a negative tracegale_error, with the link's own code in
 * *detail. Tracegale counts the time: when a message or its reply takes longer than CONFIG_TRACEGALE_TIMEOUT_MS, or connecting
 * longer than two minutes, it calls close().
 */
struct tg_link {
	/** Connects to the provisioned server. After an error the link is closed, and close() isn't called. */
	int (*open)(int *detail);
	/** Sends one message. While it returns TG_LINK_BUSY it's called again with the same message. */
	int (*send)(const uint8_t *tx, size_t tx_len, int *detail);
	/**
	 * The next reply, up to rx_cap bytes, once all of it has come. While it returns TG_LINK_BUSY it's called again with the
	 * same rx, so it may keep the part that has come there. A reply that doesn't fit is TRACEGALE_ERR_TOO_LARGE.
	 */
	int (*receive)(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail);
	/** Disconnects, or stops connecting while open() returns TG_LINK_BUSY. */
	void (*close)(void);
	/** Optional, as in tg_transport: removes the credentials the link keeps of its own. */
	int (*erase)(void);
	/**
	 * Optional: waits until receive() may have something, or send() room, up to this many milliseconds. Used only where
	 * waiting is fine, in tracegale_check_in() and Tracegale's own thread, which without it look every few milliseconds.
	 */
	void (*wait)(uint32_t ms);
	/** Whether several messages can be on their way at once, as with send() and receive() in tg_transport. */
	bool pipeline;
};

/** Provided by the application with CONFIG_TRACEGALE_TRANSPORT_CUSTOM, unless it provides tg_transport_get(). */
const struct tg_link *tg_link_get(void);

/**
 * @brief A credential in use, in DER form: the server's CA, the device certificate, or the device's private key.
 *
 * Valid only during an attempt, from open() to close(). The key is NULL with *len 0 where a credential backend has taken it,
 * see tg_cred_forget_key().
 */
const uint8_t *tg_store_credential(enum tracegale_credential type, size_t *len);

/** The server's host name, valid during an attempt. Check it against the server's certificate. */
const char *tg_store_host(void);

/** The server's port, valid during an attempt. */
uint16_t tg_store_port(void);

/**
 * @brief Try the connection step by step, and log what's wrong with it. Needs CONFIG_TRACEGALE_LINK_CHECK, which is for testing.
 *
 * For whoever writes a connection, to run on the device: `tracegale test link` in the shell does. The device must be provisioned
 * for a server that's running. It tries every byte value both ways, the largest message, several connections in a row, stopping
 * while it connects, and that a server which isn't from the device's CA is refused. Nothing changes on the server.
 *
 * Call it from a thread that may wait for a minute or two, one call at a time. An attempt under way ends first. Tracegale's own thread does the work if there
 * is one. Otherwise the calling thread does, and needs the stack that tracegale_check_in() needs.
 *
 * @return how many checks failed, so 0 if all passed, or -TRACEGALE_ERR_NOT_PROVISIONED.
 */
int tracegale_check_link(void);

#ifdef __cplusplus
}
#endif

#endif /* TRACEGALE_TRANSPORT_H_ */
