/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Where Tracegale's own TLS finds the device's credentials: Zephyr's TLS credentials by default (cred_tls.c), or the nRF91's
 * modem (cred_nrf_modem.c). Internal: the store calls these only for Tracegale's HTTPS and MQTT bindings, never for a custom
 * transport, which has erase() in include/tracegale/transport.h instead. The store calls them with its lock held.
 */

#ifndef TG_CRED_H_
#define TG_CRED_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <tracegale/tracegale.h>

/**
 * @brief Makes these credentials the ones the link uses. They stay at these addresses until tg_cred_release().
 *
 * It may be lazy: a modem that's off when the device is provisioned can keep the pointers, and write the credentials to the
 * modem in open(). Return an error only if they can never work, since it fails provisioning.
 *
 * @return 0, or a negative tracegale_error.
 */
int tg_cred_install(const uint8_t cred[TRACEGALE_CREDENTIAL_COUNT][CONFIG_TRACEGALE_CRED_MAX_SIZE],
		    const uint16_t len[TRACEGALE_CREDENTIAL_COUNT]);

/**
 * @brief Called after tg_cred_install() worked, with the store's copy of the private key.
 *
 * Where the link keeps the key for good, replace it with something that isn't the key, and set *len, so no copy stays in the
 * store's memory or settings storage. Zephyr's TLS credentials need the key itself, and leave it.
 */
void tg_cred_forget_key(uint8_t key[CONFIG_TRACEGALE_CRED_MAX_SIZE], uint16_t *len);

/** @brief Called before the installed credentials' memory changes, so the link stops reading it. */
void tg_cred_release(void);

/**
 * @brief Removes the credentials for good, when the device is erased.
 *
 * A link that's off may remove them at its next open() instead, before connecting: it must never connect with erased
 * credentials. @return 0, or a negative tracegale_error.
 */
int tg_cred_erase(void);

/**
 * @brief Makes an enrollment key's claim credentials the ones the link uses, for the enrollment connection only. Where the link
 * keeps credentials in slots, they go in a slot of their own, so the device's own key, made beside them, isn't replaced.
 * tg_cred_release() ends it. @return 0, or a negative tracegale_error.
 */
int tg_cred_install_claim(const uint8_t cred[TRACEGALE_CREDENTIAL_COUNT][CONFIG_TRACEGALE_CRED_MAX_SIZE],
			  const uint16_t len[TRACEGALE_CREDENTIAL_COUNT]);

/** @brief The security tag the link's TLS uses now: the claim's while enrolling, otherwise CONFIG_TRACEGALE_SEC_TAG. */
int tg_cred_sec_tag(void);

#if defined(CONFIG_TRACEGALE_CRED_NRF_MODEM)
/** The public key of a key pair the modem made, as an uncompressed P-256 point. */
#define TG_CRED_POINT_LEN 65
/** The length of what the store keeps in place of a key the modem holds. */
#define TG_CRED_KEY_MARK_LEN 36

/**
 * @brief Has the modem make the device's key pair in CONFIG_TRACEGALE_SEC_TAG, where its private key stays, and gives the
 * public key. @return 0, or a negative tracegale_error.
 */
int tg_cred_keygen(uint8_t point[TG_CRED_POINT_LEN]);

/** @brief Reads the public key from AT%KEYGEN's answer. For tests too. @return 0, or -EINVAL. */
int tg_cred_keygen_parse(const char *answer, uint8_t point[TG_CRED_POINT_LEN]);

/**
 * @brief What the store keeps as the device's key when the modem made it: a marker for that public key, never a private key.
 * tg_cred_install() then writes the CA and certificate beside the key the modem holds.
 */
void tg_cred_generated_key(const uint8_t point[TG_CRED_POINT_LEN], uint8_t key[TG_CRED_KEY_MARK_LEN]);

/**
 * @brief Groups changes to the modem's credentials, so a device that enrolls goes offline once for them, not for each. The modem
 * goes offline only when something is written, and comes back online when the outermost hold ends. Calls nest.
 */
void tg_cred_hold_offline(bool hold);

/** @brief Whether a stored key is a marker for a key the modem holds, rather than a key. */
bool tg_cred_key_is_marker(const uint8_t *key, size_t len);
#endif

#endif /* TG_CRED_H_ */
