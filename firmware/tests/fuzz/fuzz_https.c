/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Fuzzes the firmware's reader of HTTP responses (src/transport_https.c), built on the host. The fuzzer's input is everything the
 * server sends. The binding makes a few exchanges and closes, and must never crash, read out of bounds, or hand back a reply
 * larger than its buffer, and must give the same replies however the input arrives. A server could be compromised, and every
 * device reads what it sends.
 */

#include "stream.h"

const char *tg_store_host(void)
{
	return "server.example.com";
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t len)
{
	both_ways(data, len);
	return 0;
}
