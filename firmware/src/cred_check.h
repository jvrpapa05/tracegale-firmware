/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TG_CRED_CHECK_H_
#define TG_CRED_CHECK_H_

#include <stddef.h>
#include <stdint.h>

/**
 * Loads the credentials the way TLS will, with Mbed TLS, so a set it can't use is refused at commit, not at the first
 * connection. Any of them may be absent (NULL). @return 0, or Mbed TLS's negative error code, and which one failed.
 */
int tg_cred_check_tls(const uint8_t *ca, size_t ca_len, const uint8_t *cert, size_t cert_len, const uint8_t *key, size_t key_len,
		      const char **which);

#endif /* TG_CRED_CHECK_H_ */
