/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Commit's last check, for builds whose TLS is Mbed TLS: the DER checks in der.c say a credential is whole, and this says
 * Mbed TLS can read it. On Zephyr main, a 512-byte Mbed TLS heap made every credential unreadable, while commit said
 * "provisioned" and connections failed with only "error 3, detail 22" (found 2026-11-23).
 */

#include <string.h>
#include <zephyr/random/random.h>

#include <mbedtls/build_info.h>
#include <mbedtls/pk.h>
#include <mbedtls/platform.h>
#include <mbedtls/x509_crt.h>
#if MBEDTLS_VERSION_MAJOR >= 4
#include <psa/crypto.h>
#endif

#include "cred_check.h"

#if MBEDTLS_VERSION_MAJOR < 4
static int random_bytes(void *ctx, unsigned char *buf, size_t len)
{
	(void)ctx;
	return sys_csrand_get(buf, len) == 0 ? 0 : -1;
}
#endif

/*
 * From Mbed TLS's own allocator, as its parsing is: a certificate's structure is large for a shell thread's stack, and static
 * it cost the 64 KB QEMU target more RAM than it had. If it can't be had, nor can a connection's.
 */
static int parse_cert(const uint8_t *der, size_t len)
{
	mbedtls_x509_crt *crt = mbedtls_calloc(1, sizeof(*crt));

	if (crt == NULL) {
		return MBEDTLS_ERR_X509_ALLOC_FAILED;
	}
	mbedtls_x509_crt_init(crt);
	int rc = mbedtls_x509_crt_parse_der(crt, der, len);

	mbedtls_x509_crt_free(crt);
	mbedtls_free(crt);
	return rc;
}

int tg_cred_check_tls(const uint8_t *ca, size_t ca_len, const uint8_t *cert, size_t cert_len, const uint8_t *key, size_t key_len,
		      const char **which)
{
	int rc = 0;

	if (ca != NULL && (rc = parse_cert(ca, ca_len)) != 0) {
		*which = "CA certificate";
		return rc;
	}
	if (cert != NULL && (rc = parse_cert(cert, cert_len)) != 0) {
		*which = "device certificate";
		return rc;
	}
	if (key != NULL) {
		mbedtls_pk_context pk;

		mbedtls_pk_init(&pk);
#if MBEDTLS_VERSION_MAJOR >= 4
		/* Parsing a key goes through PSA, which Zephyr starts at boot; again here is harmless. */
		(void)psa_crypto_init();
		rc = mbedtls_pk_parse_key(&pk, key, key_len, NULL, 0);
#else
		rc = mbedtls_pk_parse_key(&pk, key, key_len, NULL, 0, random_bytes, NULL);
#endif
		mbedtls_pk_free(&pk);
		if (rc != 0) {
			*which = "private key";
		}
	}
	return rc;
}
