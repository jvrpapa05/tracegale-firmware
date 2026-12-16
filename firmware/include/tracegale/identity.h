/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Reads a device's identity from its certificate. Plain C that needs no operating system, for a custom transport
 * or a port of the device side to another platform.
 */

#ifndef TRACEGALE_IDENTITY_H_
#define TRACEGALE_IDENTITY_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The longest identity Tracegale's server issues: "enroll-" and 32 hexadecimal digits. */
#define TG_IDENTITY_MAX 39

/**
 * @brief A device's identity: the common name of its certificate's subject. Over MQTT, its topics are
 * tg/v1/<identity>/up and tg/v1/<identity>/down, and its client ID is the identity.
 *
 * @param der the certificate, from tg_store_credential(TRACEGALE_CREDENTIAL_DEVICE_CERT).
 * @param out gets the name, ended by a NUL, if it's 1 to cap - 1 letters, digits, '-' and '_'.
 * @return 0, or -1 if the certificate can't be read or names nothing usable.
 */
int tg_identity_from_cert(const uint8_t *der, size_t len, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* TRACEGALE_IDENTITY_H_ */
