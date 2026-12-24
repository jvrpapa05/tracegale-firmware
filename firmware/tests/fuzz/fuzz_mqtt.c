/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Fuzzes the firmware's MQTT client (src/transport_mqtt.c), built on the host. The fuzzer's input is everything the broker
 * sends: replies to connecting and subscribing, then any packets. The client connects, makes a few exchanges and closes, and must
 * never crash, read out of bounds, or hand back a reply larger than its buffer, and must give the same replies however the input
 * arrives. A broker could be compromised, and every device reads what it sends.
 */

#include "stream.h"

#include "identity.h"

/* What the binding takes from the rest of the firmware. */
const uint8_t *tg_store_credential(enum tracegale_credential type, size_t *len)
{
	static const uint8_t cert[] = {0x30, 0x00};

	(void)type;
	*len = sizeof(cert);
	return cert;
}

int tg_identity_from_cert(const uint8_t *der, size_t len, char *out, size_t cap)
{
	(void)der;
	(void)len;
	return snprintf(out, cap, "dev-0123456789abcdef") < (int)cap ? 0 : -EINVAL;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t len)
{
	both_ways(data, len);
	return 0;
}
