/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A TLS connection to the provisioned server, which every binding uses.
 */

#ifndef TG_TLS_SOCKET_H_
#define TG_TLS_SOCKET_H_

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/**
 * Connects to the provisioned server and port over TLS, with the device's credentials, always verifying the server.
 *
 * @param out gets the socket.
 * @return 0, or a negative tracegale_error, with *detail set if useful.
 */
int tg_tls_open(int *out, int *detail);

/**
 * Sends a message in two parts, a head and a body, as much of it as can go without waiting.
 *
 * @param sent how much of both has gone, 0 at first. Kept between calls, and set back to 0 once all of it has.
 * @return 0 once all of it has gone, or a negative errno: -EAGAIN to be called again with the same message.
 */
int tg_tls_send(int sock, const void *head, size_t head_len, const void *body, size_t body_len, size_t *sent);

/** Reads what has come, up to cap bytes. @return how many, or a negative errno: -EAGAIN if nothing has. */
ssize_t tg_tls_receive(int sock, uint8_t *data, size_t cap);

/**
 * What a link's receive() reads in one call, beside the largest reply that fits the buffer: a reply's head, and whatever small things
 * come with it. Then it gives the turn back, even if more has come. Otherwise a server that never stops sending, such as one that's been
 * broken into, would hold up the application that runs the engine, and nothing would look at the reply's deadline.
 */
#define TG_TLS_BESIDE_REPLY 512

/**
 * How long a wait for something to read sleeps before it looks again, in milliseconds. Never zsock_poll(): on a TLS socket it goes round
 * and round, without giving any other thread a turn, once the other end has closed the connection without a goodbye, unless the socket
 * below reports that by itself. Zephyr's own TCP does. Sockets of a network module, or the simulator's, may not (v4.5, 2026-12-25).
 */
#define TG_TLS_LOOK_MS 5

void tg_tls_close(int sock);

/** A failure of either, as a negative tracegale_error, with *detail set. */
int tg_tls_failed(int err, int *detail);

#endif /* TG_TLS_SOCKET_H_ */
