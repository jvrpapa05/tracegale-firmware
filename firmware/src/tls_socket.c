/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>

#include <tracegale/tracegale.h>

#include "compat.h"
#include "cred.h"
#include "store.h"
#include "tls_socket.h"

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

/*
 * Whether the device has no address to reach this one from, such as while a modem still looks for its network. Zephyr's connect() then
 * says EINVAL, as it does for credentials that TLS can't load, or in v4.1 ENOTCONN, or in v3.7 ECONNABORTED, as for a failed handshake.
 * Only Zephyr's own network stack can be asked.
 */
static bool no_address_yet(const struct zsock_addrinfo *to)
{
#if defined(CONFIG_NET_NATIVE_IPV4) && !defined(CONFIG_NET_SOCKETS_OFFLOAD)
	if (to->ai_family == TG_AF_INET) {
		return net_ipv4_is_addr_unspecified(
			net_if_ipv4_select_src_addr(NULL, &((const struct tg_sockaddr_in *)to->ai_addr)->sin_addr));
	}
#endif
#if defined(CONFIG_NET_NATIVE_IPV6) && !defined(CONFIG_NET_SOCKETS_OFFLOAD)
	if (to->ai_family != TG_AF_INET) {
		return net_ipv6_is_addr_unspecified(
			net_if_ipv6_select_src_addr(NULL, &((const struct tg_sockaddr_in6 *)to->ai_addr)->sin6_addr));
	}
#endif
	ARG_UNUSED(to);
	return false;
}

/* Tries one address. @return 0, or a negative tracegale_error. */
static int connect_to(int *out, const struct zsock_addrinfo *addr, const char *host, int *detail)
{
	/* The claim's tag while the device enrolls, otherwise its own. */
	sec_tag_t tags[1] = {tg_cred_sec_tag()};
	int verify = TG_TLS_PEER_VERIFY_REQUIRED;
	int on = 1;
	int sock = zsock_socket(addr->ai_family, TG_SOCK_STREAM, TG_PROTO_TLS);

	if (sock < 0) {
		*detail = errno;
		return -TRACEGALE_ERR_CONNECT;
	}
	/* The server's certificate and name are always verified. There is no way to turn this off. */
	if (zsock_setsockopt(sock, TG_SOL_TLS, TG_TLS_SEC_TAG_LIST, tags, sizeof(tags)) != 0 ||
	    zsock_setsockopt(sock, TG_SOL_TLS, TG_TLS_PEER_VERIFY, &verify, sizeof(verify)) != 0 ||
	    zsock_setsockopt(sock, TG_SOL_TLS, TG_TLS_HOSTNAME, host, strlen(host) + 1) != 0) {
		*detail = errno;
		LOG_ERR("Can't set up TLS: %d", *detail);
		zsock_close(sock);
		return -TRACEGALE_ERR_TLS;
	}
	/* Each exchange was measured to get faster with TCP batching off. It isn't required, so a failure doesn't matter. */
	(void)zsock_setsockopt(sock, TG_PROTO_TCP, TG_TCP_NODELAY, &on, sizeof(on));
	if (zsock_connect(sock, addr->ai_addr, addr->ai_addrlen) == 0) {
		*out = sock;
		return 0;
	}
	*detail = errno;
	if (no_address_yet(addr)) {
		*detail = ENETUNREACH;
	}
	/* The check-in's own message says so, with the error. */
	LOG_DBG("Can't connect to %s: %d", host, *detail);
	zsock_close(sock);
	/* Zephyr's TLS layer reports a failed handshake, including a certificate it refused, as ECONNABORTED on connect. */
	return *detail == ECONNABORTED ? -TRACEGALE_ERR_TLS : -TRACEGALE_ERR_CONNECT;
}

int tg_tls_open(int *out, int *detail)
{
	struct zsock_addrinfo hints = {.ai_family = TG_AF_UNSPEC, .ai_socktype = TG_SOCK_STREAM};
	struct zsock_addrinfo *found = NULL;
	char port[6];
	const char *host = tg_store_host();
	int rc;

	*out = -1;
	snprintf(port, sizeof(port), "%u", tg_store_port());
	rc = zsock_getaddrinfo(host, port, &hints, &found);
	if (rc != 0) {
		*detail = rc;
		return -TRACEGALE_ERR_DNS;
	}
	/*
	 * A name can have both IPv4 and IPv6 addresses, and only some may work from here. Every address gets tried, because Zephyr
	 * v3.7 can report a refused connection the same way as a failed handshake. A TLS failure is the more useful one to report.
	 */
	rc = -TRACEGALE_ERR_CONNECT;
	for (const struct zsock_addrinfo *addr = found; addr != NULL; addr = addr->ai_next) {
		int attempt_detail = 0;
		int attempt = connect_to(out, addr, host, &attempt_detail);

		if (attempt == 0) {
			rc = 0;
			break;
		}
		if (rc != -TRACEGALE_ERR_TLS) {
			rc = attempt;
			*detail = attempt_detail;
		}
	}
	zsock_freeaddrinfo(found);
	return rc;
}

int tg_tls_send(int sock, const void *head, size_t head_len, const void *body, size_t body_len, size_t *sent)
{
	while (*sent < head_len + body_len) {
		bool in_head = *sent < head_len;
		const uint8_t *from = in_head ? (const uint8_t *)head + *sent : (const uint8_t *)body + (*sent - head_len);
		ssize_t n = zsock_send(sock, from, in_head ? head_len - *sent : head_len + body_len - *sent, ZSOCK_MSG_DONTWAIT);

		if (n < 0) {
			int err = errno == EWOULDBLOCK ? EAGAIN : errno;

			if (err != EAGAIN) {
				*sent = 0;
			}
			return -err;
		}
		*sent += n;
	}
	*sent = 0;
	return 0;
}

ssize_t tg_tls_receive(int sock, uint8_t *data, size_t cap)
{
	ssize_t got = zsock_recv(sock, data, cap, ZSOCK_MSG_DONTWAIT);

	if (got < 0) {
		return errno == EWOULDBLOCK ? -EAGAIN : -errno;
	}
	return got == 0 ? -ECONNRESET : got;
}

void tg_tls_close(int sock)
{
	(void)zsock_close(sock);
}

int tg_tls_failed(int err, int *detail)
{
	*detail = err;
	return err == -ETIMEDOUT ? -TRACEGALE_ERR_TIMEOUT : -TRACEGALE_ERR_SEND;
}
