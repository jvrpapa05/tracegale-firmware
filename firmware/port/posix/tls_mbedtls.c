/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The TLS connection of tracegale/port.h, with Mbed TLS 3.6 or 4 over ordinary sockets. It's an example to start from, and written
 * for a device: nothing here waits but the lookup of the server's name, which a network stack such as lwIP can also do in the
 * background.
 */

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
#include <psa/crypto.h>
#if MBEDTLS_VERSION_MAJOR < 4
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#endif

#include <tracegale/port.h>
#include <tracegale/transport.h>

static enum { CLOSED, CONNECTING, HANDSHAKE, OPEN } state;
static int sock = -1;
static mbedtls_ssl_context ssl;
static mbedtls_ssl_config config;
static mbedtls_x509_crt ca, cert;
static mbedtls_pk_context key;
#if MBEDTLS_VERSION_MAJOR < 4
static mbedtls_ctr_drbg_context random_source;
static mbedtls_entropy_context entropy;
#define RANDOM , mbedtls_ctr_drbg_random, &random_source
#else
#define RANDOM
#endif

static int socket_send(void *context, const unsigned char *data, size_t len)
{
	ssize_t n = send(sock, data, len, MSG_NOSIGNAL);

	(void)context;
	if (n >= 0) {
		return (int)n;
	}
	return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_CONN_EOF;
}

static int socket_receive(void *context, unsigned char *data, size_t cap)
{
	ssize_t n = recv(sock, data, cap, 0);

	(void)context;
	if (n >= 0) {
		return (int)n;
	}
	return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_CONN_EOF;
}

/* The device's credentials, and the rule that the server is always verified: its chain here, and its name below. */
static int set_up_tls(const char *host)
{
	size_t ca_len, cert_len, key_len;
	const uint8_t *ca_der = tg_store_credential(TRACEGALE_CREDENTIAL_CA, &ca_len);
	const uint8_t *cert_der = tg_store_credential(TRACEGALE_CREDENTIAL_DEVICE_CERT, &cert_len);
	const uint8_t *key_der = tg_store_credential(TRACEGALE_CREDENTIAL_DEVICE_KEY, &key_len);
	int rc;

	if (psa_crypto_init() != PSA_SUCCESS) {
		return -1;
	}
	mbedtls_ssl_init(&ssl);
	mbedtls_ssl_config_init(&config);
	mbedtls_x509_crt_init(&ca);
	mbedtls_x509_crt_init(&cert);
	mbedtls_pk_init(&key);
#if MBEDTLS_VERSION_MAJOR < 4
	mbedtls_entropy_init(&entropy);
	mbedtls_ctr_drbg_init(&random_source);
	rc = mbedtls_ctr_drbg_seed(&random_source, mbedtls_entropy_func, &entropy, NULL, 0);
	if (rc != 0) {
		return rc;
	}
#endif
	if ((rc = mbedtls_x509_crt_parse_der(&ca, ca_der, ca_len)) != 0 || (rc = mbedtls_x509_crt_parse_der(&cert, cert_der, cert_len)) != 0 ||
	    (rc = mbedtls_pk_parse_key(&key, key_der, key_len, NULL, 0 RANDOM)) != 0 ||
	    (rc = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) != 0) {
		return rc;
	}
	mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
	mbedtls_ssl_conf_ca_chain(&config, &ca, NULL);
#if MBEDTLS_VERSION_MAJOR < 4
	mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random_source);
#endif
	if ((rc = mbedtls_ssl_conf_own_cert(&config, &cert, &key)) != 0 || (rc = mbedtls_ssl_setup(&ssl, &config)) != 0 ||
	    (rc = mbedtls_ssl_set_hostname(&ssl, host)) != 0) {
		return rc;
	}
	mbedtls_ssl_set_bio(&ssl, NULL, socket_send, socket_receive, NULL);
	return 0;
}

/* A name can have several addresses, of which only some may work from here, so each gets its turn. */
static struct addrinfo *found, *address;

static int try_next_address(int *detail)
{
	const int on = 1;

	for (; address != NULL; address = address->ai_next) {
		if (sock >= 0) {
			close(sock);
		}
		sock = socket(address->ai_family, SOCK_STREAM, 0);
		if (sock < 0) {
			*detail = errno;
			continue;
		}
		(void)fcntl(sock, F_SETFL, O_NONBLOCK);
		(void)setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
		if (connect(sock, address->ai_addr, address->ai_addrlen) == 0 || errno == EINPROGRESS) {
			address = address->ai_next;
			state = CONNECTING;
			return TG_LINK_BUSY;
		}
		*detail = errno;
	}
	return -TRACEGALE_ERR_CONNECT;
}

static int start(const char *host, uint16_t port, int *detail)
{
	struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
	char service[6];
	int rc;

	snprintf(service, sizeof(service), "%u", port);
	rc = getaddrinfo(host, service, &hints, &found);
	if (rc != 0) {
		found = NULL;
		*detail = rc;
		return -TRACEGALE_ERR_DNS;
	}
	address = found;
	return try_next_address(detail);
}

/* Whether the connection has opened. @return as tg_port_tls_open(). */
static int connected(const char *host, int *detail)
{
	struct pollfd fd = {.fd = sock, .events = POLLOUT};
	socklen_t len = sizeof(*detail);

	if (poll(&fd, 1, 0) == 0) {
		return TG_LINK_BUSY;
	}
	if (getsockopt(sock, SOL_SOCKET, SO_ERROR, detail, &len) != 0 || *detail != 0) {
		return try_next_address(detail);
	}
	state = HANDSHAKE;
	*detail = set_up_tls(host);
	return *detail == 0 ? TG_LINK_BUSY : -TRACEGALE_ERR_TLS;
}

static int handshake(int *detail)
{
	int rc = mbedtls_ssl_handshake(&ssl);

	if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
		return TG_LINK_BUSY;
	}
	if (rc != 0) {
		*detail = rc;
		return -TRACEGALE_ERR_TLS;
	}
	state = OPEN;
	return 0;
}

int tg_port_tls_open(const char *host, uint16_t port, int *detail)
{
	int rc;

	switch (state) {
	case CLOSED:
		rc = start(host, port, detail);
		break;
	case CONNECTING:
		rc = connected(host, detail);
		break;
	default:
		rc = handshake(detail);
		break;
	}
	if (rc < 0) {
		tg_port_tls_close();
	}
	return rc;
}

/* Mbed TLS's answer as an errno. */
static int as_errno(int rc)
{
	if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
		return -EAGAIN;
	}
#if defined(MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
	if (rc == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
		return -EAGAIN;
	}
#endif
	return rc > 0 ? rc : -ECONNRESET;
}

int tg_port_tls_send(const void *data, size_t len)
{
	return as_errno(mbedtls_ssl_write(&ssl, data, len));
}

int tg_port_tls_receive(void *data, size_t cap)
{
	return as_errno(mbedtls_ssl_read(&ssl, data, cap));
}

void tg_port_tls_close(void)
{
	if (state >= HANDSHAKE) {
		if (state == OPEN) {
			(void)mbedtls_ssl_close_notify(&ssl);
		}
		mbedtls_ssl_free(&ssl);
		mbedtls_ssl_config_free(&config);
		mbedtls_x509_crt_free(&ca);
		mbedtls_x509_crt_free(&cert);
		mbedtls_pk_free(&key);
#if MBEDTLS_VERSION_MAJOR < 4
		mbedtls_ctr_drbg_free(&random_source);
		mbedtls_entropy_free(&entropy);
#endif
	}
	if (sock >= 0) {
		close(sock);
		sock = -1;
	}
	if (found != NULL) {
		freeaddrinfo(found);
		found = NULL;
	}
	state = CLOSED;
}
