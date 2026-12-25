/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The MQTT binding from docs/protocol/README.md: MQTT 3.1.1 over TLS, publishing each message to tg/v1/<identity>/up and
 * reading the reply from tg/v1/<identity>/down, at QoS 1. Nothing else in Tracegale depends on this file.
 *
 * Only what the binding needs is here: connect, subscribe, publish and acknowledge. A check-in connects, sends its messages one
 * at a time, and disconnects, as over HTTPS. The payload is read straight into the caller's buffer, so the binding needs no
 * buffer the size of a message. Once connected, no call waits: it takes what has come, and the next goes on from there.
 *
 * MQTT lets a client go on without waiting for the broker's answers to CONNECT and SUBSCRIBE, so the first message follows them at once, and
 * their answers are read on the way to its reply. That saves each check-in two round trips. It also lets many devices enroll at the same
 * time: they share their enrollment key's identity, of which the broker keeps only the newest connection, and the request of one that's
 * pushed off has long been answered.
 */

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <tracegale/tracegale.h>

#include "connect.h"
#include "identity.h"
#include "store.h"
#include "tls_socket.h"
#include "transport.h"

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

/* Packet types, in the high four bits of the first byte. */
#define CONNECT     0x10
#define CONNACK     0x20
#define PUBLISH     0x30
#define PUBACK      0x40
#define SUBSCRIBE   0x82
#define SUBACK      0x90
#define DISCONNECT  0xe0

/* Long enough for a check-in, whose messages keep the connection alive anyway, and short enough that the broker soon
 * forgets a device that vanished.
 */
#define KEEPALIVE_S 120

/* "tg/v1/" + the identity + "/down". */
#define TOPIC_MAX (6 + TG_IDENTITY_MAX + 5)

static int sock = -1;
static char identity[TG_IDENTITY_MAX + 1];
static char up[TOPIC_MAX + 1];
static char down[TOPIC_MAX + 1];
static uint16_t packet_id;

/* Whether the broker has accepted the connection. Nothing else may come before that. */
static bool accepted;

/* How much of the message under way has gone. Its packet ID stays the same until all of it has. */
static size_t sent;
static bool sending;

/* What this call may still read: see TG_TLS_BESIDE_REPLY. */
static size_t budget;

/* Which part of an incoming packet comes next. */
enum part {
	PART_FIRST,
	PART_LENGTH,
	PART_TOPIC_LEN,
	PART_TOPIC,
	PART_ID,
	PART_PAYLOAD,
	PART_ACK,
	/* The body of the broker's answer to CONNECT or SUBSCRIBE. */
	PART_ANSWER,
	/* A packet that isn't a reply, such as a PUBACK. A reply proves that the server has the message anyway. */
	PART_REST,
};

/* The packet being read. */
static struct {
	uint8_t part;
	uint8_t first;
	uint8_t length_bytes;
	/* It's on the down topic, and its payload fits the reply's buffer. */
	bool mine;
	bool too_large;
	/* What's left of the packet after what has been read. */
	uint32_t left;
	size_t payload;
	uint16_t topic_len;
	uint8_t id[2];
	/* How much of the part has come, and where the short ones go. */
	size_t have;
	uint8_t bytes[TOPIC_MAX];
} packet;

static void forget_input(void)
{
	sent = 0;
	sending = false;
	memset(&packet, 0, sizeof(packet));
}

/* Reads the part of the packet under way, len bytes into data, or nowhere when it's NULL. @return 0 once all of it has come, or a
 * negative errno.
 */
static int read_part(uint8_t *data, size_t len)
{
	uint8_t sink[32];

	while (packet.have < len) {
		size_t want = MIN(len - packet.have, budget);
		ssize_t got;

		if (want == 0) {
			return -EAGAIN;
		}
		got = data != NULL ? tg_tls_receive(sock, &data[packet.have], want) : tg_tls_receive(sock, sink, MIN(want, sizeof(sink)));
		if (got < 0) {
			return (int)got;
		}
		packet.have += got;
		budget -= got;
	}
	packet.have = 0;
	return 0;
}

/* Reads a packet's fixed header: its first byte, and the length of the rest. */
static int read_header(void)
{
	int rc = 0;

	if (packet.part == PART_FIRST) {
		rc = read_part(&packet.first, 1);
		if (rc != 0) {
			return rc;
		}
		packet.part = PART_LENGTH;
		packet.length_bytes = 0;
		packet.left = 0;
	}
	for (;;) {
		rc = read_part(packet.bytes, 1);
		if (rc != 0) {
			return rc;
		}
		packet.left |= (uint32_t)(packet.bytes[0] & 0x7f) << (7 * packet.length_bytes++);
		if ((packet.bytes[0] & 0x80) == 0) {
			return 0;
		}
		if (packet.length_bytes == 4) {
			return -EBADMSG;
		}
	}
}

/* Writes a fixed header. @return its length. */
static size_t put_header(uint8_t *out, uint8_t first, size_t remaining)
{
	size_t n = 0;

	out[n++] = first;
	do {
		uint8_t b = remaining & 0x7f;

		remaining >>= 7;
		out[n++] = b | (remaining > 0 ? 0x80 : 0);
	} while (remaining > 0);
	return n;
}

static size_t put_string(uint8_t *out, const char *s, size_t len)
{
	out[0] = len >> 8;
	out[1] = len & 0xff;
	memcpy(&out[2], s, len);
	return 2 + len;
}

static int as_error(int rc, int *detail)
{
	*detail = -rc;
	return rc == -ETIMEDOUT ? -TRACEGALE_ERR_TIMEOUT : -TRACEGALE_ERR_SEND;
}

static void mqtt_disconnect_now(void)
{
	if (sock >= 0) {
		tg_tls_close(sock);
		sock = -1;
	}
}

/* While connecting, which may wait: sends a small packet. */
static int send_packet(const uint8_t *data, size_t len, k_timepoint_t deadline)
{
	int rc;

	while ((rc = tg_tls_send(sock, data, len, NULL, 0, &sent)) == -EAGAIN) {
		if (sys_timepoint_expired(deadline)) {
			return -ETIMEDOUT;
		}
		k_msleep(10);
	}
	return rc;
}

/* Connects over TLS, then sends CONNECT and SUBSCRIBE. It waits: see connect.h. */
static int mqtt_connect_now(int *detail)
{
	uint8_t out[32 + TOPIC_MAX + TG_IDENTITY_MAX];
	k_timepoint_t deadline;
	size_t cert_len, id_len, n, var;
	const uint8_t *cert = tg_store_credential(TRACEGALE_CREDENTIAL_DEVICE_CERT, &cert_len);
	int rc;

	/* The broker takes the identity from the certificate too, and allows this device only its own topics. */
	if (tg_identity_from_cert(cert, cert_len, identity, sizeof(identity)) != 0) {
		LOG_ERR("The device certificate names no identity");
		return -TRACEGALE_ERR_IDENTITY;
	}
	id_len = strlen(identity);
	snprintk(up, sizeof(up), "tg/v1/%s/up", identity);
	snprintk(down, sizeof(down), "tg/v1/%s/down", identity);
	rc = tg_tls_open(&sock, detail);
	if (rc != 0) {
		return rc;
	}
	forget_input();
	accepted = false;
	/* From here, since the handshake alone can take that long on a small chip. */
	deadline = sys_timepoint_calc(K_MSEC(CONFIG_TRACEGALE_TIMEOUT_MS));

	/* CONNECT: MQTT 3.1.1, a clean session, and the identity as the client ID. */
	var = 10 + 2 + id_len;
	n = put_header(out, CONNECT, var);
	n += put_string(&out[n], "MQTT", 4);
	out[n++] = 4;
	out[n++] = 0x02;
	out[n++] = KEEPALIVE_S >> 8;
	out[n++] = KEEPALIVE_S & 0xff;
	n += put_string(&out[n], identity, id_len);
	/* SUBSCRIBE to the replies, at QoS 1. */
	n += put_header(&out[n], SUBSCRIBE, 2 + 2 + strlen(down) + 1);
	out[n++] = 0;
	out[n++] = 1;
	n += put_string(&out[n], down, strlen(down));
	out[n++] = 1;
	rc = send_packet(out, n, deadline);
	if (rc != 0) {
		mqtt_disconnect_now();
		return as_error(rc, detail);
	}
	packet_id = 1;
	return 0;
}

/* Publishes one message on the up topic, at QoS 1, without waiting for the broker to acknowledge it. */
static int mqtt_send(const uint8_t *tx, size_t tx_len, int *detail)
{
	uint8_t head[8 + TOPIC_MAX];
	size_t n, topic_len = strlen(up);
	int rc;

	if (sock < 0) {
		return -TRACEGALE_ERR_SEND;
	}
	if (!sending) {
		sending = true;
		packet_id = packet_id == UINT16_MAX ? 1 : packet_id + 1;
	}
	n = put_header(head, PUBLISH | (1 << 1), 2 + topic_len + 2 + tx_len);
	n += put_string(&head[n], up, topic_len);
	head[n++] = packet_id >> 8;
	head[n++] = packet_id & 0xff;
	rc = tg_tls_send(sock, head, n, tx, tx_len, &sent);
	if (rc == -EAGAIN) {
		return TG_LINK_BUSY;
	}
	sending = false;
	return rc == 0 ? 0 : as_error(rc, detail);
}

/* What reading a part comes to: the packet is whole, more of it follows, or it says that the broker refuses this device. */
enum { WHOLE, MORE, REFUSED };

/* Reads the next part of a packet. @return one of the above, or a negative errno. */
static int next_part(uint8_t *rx, size_t rx_cap)
{
	uint8_t qos = (packet.first >> 1) & 0x03;
	int rc;

	switch (packet.part) {
	case PART_TOPIC_LEN:
		rc = read_part(packet.bytes, 2);
		if (rc != 0) {
			return rc;
		}
		packet.topic_len = (packet.bytes[0] << 8) | packet.bytes[1];
		if (packet.topic_len + 2U + (qos != 0 ? 2U : 0U) > packet.left) {
			return -EBADMSG;
		}
		packet.payload = packet.left - 2 - packet.topic_len - (qos != 0 ? 2 : 0);
		packet.part = PART_TOPIC;
		return MORE;
	case PART_TOPIC: {
		bool fits = packet.topic_len <= sizeof(packet.bytes);

		rc = read_part(fits ? packet.bytes : NULL, packet.topic_len);
		if (rc != 0) {
			return rc;
		}
		bool ours = fits && packet.topic_len == strlen(down) && memcmp(packet.bytes, down, packet.topic_len) == 0;

		packet.mine = ours && packet.payload <= rx_cap;
		packet.too_large = ours && !packet.mine;
		packet.part = qos != 0 ? PART_ID : PART_PAYLOAD;
		return MORE;
	}
	case PART_ID:
		rc = read_part(packet.id, 2);
		packet.part = rc == 0 ? PART_PAYLOAD : PART_ID;
		return rc == 0 ? MORE : rc;
	case PART_PAYLOAD:
		rc = read_part(packet.mine ? rx : NULL, packet.payload);
		if (rc != 0) {
			return rc;
		}
		packet.part = PART_ACK;
		return qos == 1 ? MORE : WHOLE;
	case PART_ACK: {
		uint8_t puback[4] = {PUBACK, 2, packet.id[0], packet.id[1]};

		/* No message is being sent while a reply is read, so this has "sent" to itself. */
		return tg_tls_send(sock, puback, sizeof(puback), NULL, 0, &sent);
	}
	case PART_ANSWER:
		rc = read_part(packet.bytes, packet.left);
		if (rc != 0) {
			return rc;
		}
		/* Its last byte says how it went: 0 for a connection, and for a subscription the QoS, or 0x80. */
		if (packet.bytes[packet.left - 1] > (accepted ? 2 : 0)) {
			return REFUSED;
		}
		accepted = true;
		return WHOLE;
	case PART_REST:
		return read_part(NULL, packet.left);
	default:
		rc = read_header();
		if (rc != 0) {
			return rc;
		}
		packet.mine = false;
		packet.too_large = false;
		if (packet.first == (accepted ? SUBACK : CONNACK)) {
			packet.part = PART_ANSWER;
			return packet.left == (accepted ? 3 : 2) ? MORE : -EBADMSG;
		}
		packet.part = (packet.first & 0xf0) == PUBLISH ? PART_TOPIC_LEN : PART_REST;
		return accepted ? MORE : -EBADMSG;
	}
}

/* The next reply on the down topic, if it has come. */
static int mqtt_receive(uint8_t *rx, size_t rx_cap, size_t *rx_len, int *detail)
{
	if (sock < 0) {
		return -TRACEGALE_ERR_SEND;
	}
	budget = rx_cap + TG_TLS_BESIDE_REPLY;
	for (;;) {
		int rc = next_part(rx, rx_cap);

		if (rc == -EAGAIN) {
			return TG_LINK_BUSY;
		}
		if (rc == -EBADMSG) {
			return -TRACEGALE_ERR_BAD_REPLY;
		}
		if (rc == REFUSED) {
			*detail = packet.bytes[packet.left - 1];
			LOG_WRN("The broker refused the connection: %d", *detail);
			return -TRACEGALE_ERR_REFUSED;
		}
		if (rc < 0) {
			return as_error(rc, detail);
		}
		if (rc == WHOLE) {
			/* The next packet starts from here. */
			packet.part = PART_FIRST;
			if (packet.too_large) {
				return -TRACEGALE_ERR_TOO_LARGE;
			}
			if (packet.mine) {
				*rx_len = packet.payload;
				return 0;
			}
		}
	}
}

static int mqtt_open(int *detail)
{
	static const struct tg_connector connector = {.connect = mqtt_connect_now, .disconnect = mqtt_disconnect_now};

	return tg_connect(&connector, detail);
}

static void mqtt_close(void)
{
	static const uint8_t bye[] = {DISCONNECT, 0};

	if (tg_connect_stop() || sock < 0) {
		return;
	}
	/* If it can't go at once, the broker finds the connection closed, which does as well. */
	sent = 0;
	(void)tg_tls_send(sock, bye, sizeof(bye), NULL, 0, &sent);
	mqtt_disconnect_now();
}

const struct tg_link *tg_link_get(void)
{
	static const struct tg_link mqtt = {.open = mqtt_open,
					    .send = mqtt_send,
					    .receive = mqtt_receive,
					    .close = mqtt_close,
					    .pipeline = true};

	return &mqtt;
}
