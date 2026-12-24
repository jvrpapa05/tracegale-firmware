/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The socket calls the bindings still make themselves, served by stream.h.
 */

#ifndef TG_FUZZ_SHIM_SOCKET_H_
#define TG_FUZZ_SHIM_SOCKET_H_

#include <stddef.h>
#include <sys/types.h>

#define ZSOCK_MSG_DONTWAIT 0x40

ssize_t zsock_send(int sock, const void *buf, size_t len, int flags);
int zsock_close(int sock);

#endif /* TG_FUZZ_SHIM_SOCKET_H_ */
