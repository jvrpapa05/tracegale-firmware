/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Credentials in the storage of Nordic's cellular modems, whose TLS reads them there. nRF Connect SDK only
 * (CONFIG_TRACEGALE_CRED_NRF_MODEM). Only the SDK's public modem_key_mgmt API and the modem library's AT commands are used.
 *
 * The modem takes PEM text, and accepts writes only while LTE is off, so each change is made in a moment offline
 * (tracegale_modem_offline), when LTE is on. A private key can't be read back, so to know what it already holds, this keeps a
 * SHA-256 of the set it last wrote in settings storage, and writes again only when that changes or a credential is missing. A
 * device that restarts with LTE already up then needs no write, and the modem's flash isn't rewritten at every boot.
 *
 * Once the modem holds the private key, the store's copy is replaced by a marker with only the key's hash
 * (tg_cred_forget_key), so the key isn't kept in plain flash or memory. The price: if the modem ever loses its credentials,
 * the device can't put the key back, and has to be provisioned again.
 *
 * Enrollment: the modem makes the device's key pair itself (AT%KEYGEN) in CONFIG_TRACEGALE_SEC_TAG, so no private key is ever
 * outside it, and the claim credentials go in CONFIG_TRACEGALE_CLAIM_SEC_TAG beside it for the enrollment connection. The
 * store keeps a marker for the generated key; the certificate the server issues is then written beside the key, and the
 * claim's slot emptied.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/base64.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>
#include <modem/modem_key_mgmt.h>
#include <nrf_modem_at.h>

#if defined(CONFIG_SETTINGS)
#include <zephyr/settings/settings.h>
#endif

#include "cred.h"
#include "sha256.h"

LOG_MODULE_DECLARE(tracegale, CONFIG_TRACEGALE_LOG_LEVEL);

#define MARK_NAME	"tracegale/modem"
#define CLAIM_MARK_NAME "tracegale/modem/claim"

#if defined(CONFIG_TRACEGALE_CLAIM_SEC_TAG)
#define CLAIM_TAG CONFIG_TRACEGALE_CLAIM_SEC_TAG
#else
#define CLAIM_TAG CONFIG_TRACEGALE_SEC_TAG
#endif

/* 48 bytes make one 64-character line of base64. */
#define PEM_LINE_BYTES 48
#define BASE64_LEN(n)  ((((n) + 2) / 3) * 4)
/* The base64, a newline per line, the longest header and footer (54 characters), and the terminator base64_encode writes. */
#define PEM_SIZE                                                                                                               \
	(BASE64_LEN(CONFIG_TRACEGALE_CRED_MAX_SIZE) + DIV_ROUND_UP(CONFIG_TRACEGALE_CRED_MAX_SIZE, PEM_LINE_BYTES) + 54 + 1)

static const enum modem_key_mgmt_cred_type types[TRACEGALE_CREDENTIAL_COUNT] = {
	MODEM_KEY_MGMT_CRED_TYPE_CA_CHAIN, MODEM_KEY_MGMT_CRED_TYPE_PUBLIC_CERT, MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT};
/* The server issues the key as PKCS#8, which PEM labels "PRIVATE KEY". */
static const char *const labels[TRACEGALE_CREDENTIAL_COUNT] = {"CERTIFICATE", "CERTIFICATE", "PRIVATE KEY"};
static const char *const names[TRACEGALE_CREDENTIAL_COUNT] = {"ca", "cert", "key"};

/* What the modem holds in a slot, as the hash of the set last written there. Used only with the store's lock held. */
struct slot_mark {
	const char *name;
	uint8_t hash[TG_SHA256_SIZE];
	bool known;
	bool loaded;
};

static char pem[PEM_SIZE];
static struct slot_mark device_mark = {.name = MARK_NAME};
static struct slot_mark claim_mark = {.name = CLAIM_MARK_NAME};
/* The tag TLS uses: the claim's from tg_cred_install_claim() until tg_cred_release(). */
static int current_tag = CONFIG_TRACEGALE_SEC_TAG;

/* @return the PEM text's length, or 0 if it doesn't fit, which the store's size limit prevents. */
static size_t to_pem(const char *label, const uint8_t *der, size_t len)
{
	char *p = pem;
	char *end = pem + sizeof(pem);
	int n = snprintk(p, end - p, "-----BEGIN %s-----\n", label);

	if (n < 0 || n >= end - p) {
		return 0;
	}
	p += n;
	for (size_t off = 0; off < len; off += PEM_LINE_BYTES) {
		size_t written;

		if (base64_encode((uint8_t *)p, end - p, &written, der + off, MIN(PEM_LINE_BYTES, len - off)) != 0 ||
		    written + 1 >= (size_t)(end - p)) {
			return 0;
		}
		p += written;
		*p++ = '\n';
	}
	n = snprintk(p, end - p, "-----END %s-----\n", label);
	if (n < 0 || n >= end - p) {
		return 0;
	}
	return (p - pem) + n;
}

/* What replaces the key once the modem holds it: these 4 bytes, then the key's SHA-256. A PKCS#8 key starts with 0x30. */
static const uint8_t key_mark_tag[4] = {'T', 'G', 'K', '1'};
/* What stands for a key the modem made itself: these 4 bytes, then its public key's SHA-256. */
static const uint8_t generated_mark_tag[4] = {'T', 'G', 'K', 'G'};
#define KEY_MARK_LEN (sizeof(key_mark_tag) + TG_SHA256_SIZE)
BUILD_ASSERT(KEY_MARK_LEN == TG_CRED_KEY_MARK_LEN);

static bool is_key_mark(const uint8_t *key, size_t len)
{
	return len == KEY_MARK_LEN && memcmp(key, key_mark_tag, sizeof(key_mark_tag)) == 0;
}

/* Only enrollment makes keys in the modem, so without it this is false and its code is left out. */
static bool is_generated_mark(const uint8_t *key, size_t len)
{
	return IS_ENABLED(CONFIG_TRACEGALE_ENROLL) && len == KEY_MARK_LEN &&
	       memcmp(key, generated_mark_tag, sizeof(generated_mark_tag)) == 0;
}

static void sha256_of(const uint8_t *data, size_t len, uint8_t out[TG_SHA256_SIZE])
{
	struct tg_sha256 ctx;

	tg_sha256_init(&ctx);
	tg_sha256_update(&ctx, data, len);
	tg_sha256_final(&ctx, out);
}

/* The record of a set: the security tag and each credential's hash, the key's taken from its marker once it's forgotten. */
static void digest(int tag, const uint8_t cred[][CONFIG_TRACEGALE_CRED_MAX_SIZE], const uint16_t len[],
		   uint8_t out[TG_SHA256_SIZE])
{
	struct tg_sha256 ctx;
	uint8_t field[4];
	uint8_t hash[TG_SHA256_SIZE];

	tg_sha256_init(&ctx);
	sys_put_le32(tag, field);
	tg_sha256_update(&ctx, field, sizeof(field));
	for (int i = 0; i < TRACEGALE_CREDENTIAL_COUNT; i++) {
		if (i == TRACEGALE_CREDENTIAL_DEVICE_KEY &&
		    (is_key_mark(cred[i], len[i]) || is_generated_mark(cred[i], len[i]))) {
			memcpy(hash, &cred[i][sizeof(key_mark_tag)], sizeof(hash));
		} else {
			sha256_of(cred[i], len[i], hash);
		}
		tg_sha256_update(&ctx, hash, sizeof(hash));
	}
	tg_sha256_final(&ctx, out);
}

#if defined(CONFIG_SETTINGS)
static int mark_read(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg, void *param)
{
	struct slot_mark *m = param;

	if (key == NULL && len == sizeof(m->hash) && read_cb(cb_arg, m->hash, sizeof(m->hash)) == sizeof(m->hash)) {
		m->known = true;
	}
	return 0;
}

static void mark_load(struct slot_mark *m)
{
	if (!m->loaded) {
		m->loaded = true;
		(void)settings_load_subtree_direct(m->name, mark_read, m);
	}
}

static int mark_save(struct slot_mark *m)
{
	return settings_save_one(m->name, m->hash, sizeof(m->hash));
}

static void mark_forget(struct slot_mark *m)
{
	m->known = false;
	(void)settings_delete(m->name);
}
#else
/* Without settings storage the mark lasts until a restart, so credentials provisioned at each boot are written each time. */
static void mark_load(struct slot_mark *m)
{
	ARG_UNUSED(m);
}

static int mark_save(struct slot_mark *m)
{
	ARG_UNUSED(m);
	return 0;
}

static void mark_forget(struct slot_mark *m)
{
	m->known = false;
}
#endif

static bool all_present(int tag)
{
	for (int i = 0; i < TRACEGALE_CREDENTIAL_COUNT; i++) {
		bool exists = false;

		if (modem_key_mgmt_exists(tag, types[i], &exists) != 0 || !exists) {
			return false;
		}
	}
	return true;
}

static void explain(int rc)
{
	if (rc == -EPERM) {
		LOG_ERR("The modem changes credentials only while LTE is off, and it was on");
	}
}

/* Offline moments. depth counts the holds; went_offline says whether this code took the modem offline, to bring it back. */
static int depth;
static bool went_offline;

/* LTE is on in functional modes 1 (normal), 2 (receive only) and 21 (LTE on): the modes the modem refuses changes in. */
static bool lte_on(void)
{
	int mode = 0;

	if (nrf_modem_at_scanf("AT+CFUN?", "+CFUN: %d", &mode) != 1) {
		/* Not knowing, try the change; the modem refuses it if LTE is on, and the error says so. */
		return false;
	}
	return mode == 1 || mode == 2 || mode == 21;
}

__weak int tracegale_modem_offline(bool offline)
{
	static int before = 1;
	int mode = 0;
	int rc;

	if (offline) {
		if (nrf_modem_at_scanf("AT+CFUN?", "+CFUN: %d", &mode) == 1) {
			before = mode;
		}
		rc = nrf_modem_at_printf("AT+CFUN=4");
	} else {
		rc = nrf_modem_at_printf("AT+CFUN=%d", before);
	}
	/* A positive answer is the modem's own error code. */
	return rc == 0 ? 0 : (rc < 0 ? rc : -EIO);
}

void tg_cred_hold_offline(bool hold)
{
	if (hold) {
		depth++;
		return;
	}
	if (depth == 0 || --depth > 0 || !went_offline) {
		return;
	}
	went_offline = false;
	int rc = tracegale_modem_offline(false);

	if (rc != 0) {
		LOG_ERR("Can't bring the modem back online: %d", rc);
	}
}

/* Takes the modem offline, if LTE is on, until the outermost hold ends. Only when something is about to change. */
static int go_offline(void)
{
	if (went_offline || !lte_on()) {
		return 0;
	}
	LOG_INF("Taking the modem offline for a moment, to change its credentials");
	int rc = tracegale_modem_offline(true);

	if (rc != 0) {
		LOG_ERR("Can't take the modem offline: %d", rc);
		return -TRACEGALE_ERR_STORAGE;
	}
	went_offline = true;
	return 0;
}

bool tg_cred_key_is_marker(const uint8_t *key, size_t len)
{
	return is_key_mark(key, len) || is_generated_mark(key, len);
}

/*
 * Writes a set to a slot, unless the slot already holds it. A generated key isn't written: the modem made it there. Called with
 * the modem held offline when anything is written.
 */
static int write_set(int tag, struct slot_mark *m, const uint8_t cred[TRACEGALE_CREDENTIAL_COUNT][CONFIG_TRACEGALE_CRED_MAX_SIZE],
		     const uint16_t len[TRACEGALE_CREDENTIAL_COUNT])
{
	bool generated = is_generated_mark(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], len[TRACEGALE_CREDENTIAL_DEVICE_KEY]);
	uint8_t wanted[TG_SHA256_SIZE];
	int rc;

	digest(tag, cred, len, wanted);
	mark_load(m);
	if (m->known && memcmp(m->hash, wanted, sizeof(wanted)) == 0 && all_present(tag)) {
		return 0;
	}
	if (is_key_mark(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], len[TRACEGALE_CREDENTIAL_DEVICE_KEY])) {
		LOG_ERR("The modem no longer holds this device's credentials, and the device keeps no copy of its private key. "
			"Provision it again");
		return -TRACEGALE_ERR_STORAGE;
	}
	if (generated) {
		bool exists = false;

		if (modem_key_mgmt_exists(tag, types[TRACEGALE_CREDENTIAL_DEVICE_KEY], &exists) != 0 || !exists) {
			LOG_ERR("The modem no longer holds the key it made for this device. Enroll it again");
			return -TRACEGALE_ERR_STORAGE;
		}
	}
	tg_cred_hold_offline(true);
	rc = go_offline();
	if (rc != 0) {
		tg_cred_hold_offline(false);
		return rc;
	}
	/* Forgotten first, so that a power loss part way through means writing them all again, not trusting a mixed set. */
	mark_forget(m);
	for (int i = 0; i < TRACEGALE_CREDENTIAL_COUNT && rc == 0; i++) {
		if (i == TRACEGALE_CREDENTIAL_DEVICE_KEY && generated) {
			continue;
		}
		size_t n = to_pem(labels[i], cred[i], len[i]);

		rc = n == 0 ? -ENOMEM : modem_key_mgmt_write(tag, types[i], pem, n);
		if (rc != 0) {
			LOG_ERR("Can't write credential %s to the modem: %d", names[i], rc);
			explain(rc);
			rc = -TRACEGALE_ERR_STORAGE;
		}
	}
	tg_cred_hold_offline(false);
	if (rc != 0) {
		return rc;
	}
	memcpy(m->hash, wanted, sizeof(wanted));
	m->known = true;
	if (mark_save(m) != 0) {
		/* The credentials work. Without the mark, the next boot writes them again. */
		LOG_WRN("Can't remember what the modem holds");
	}
	return 0;
}

/* Empties a slot. @return 0, or a negative tracegale_error. */
static int delete_set(int tag, struct slot_mark *m)
{
	int result = go_offline();

	if (result != 0) {
		return result;
	}
	mark_forget(m);
	for (int i = 0; i < TRACEGALE_CREDENTIAL_COUNT; i++) {
		int rc = modem_key_mgmt_delete(tag, types[i]);

		if (rc != 0 && rc != -ENOENT) {
			LOG_ERR("Can't delete credential %s from the modem: %d", names[i], rc);
			explain(rc);
			result = -TRACEGALE_ERR_STORAGE;
		}
	}
	return result;
}

int tg_cred_install(const uint8_t cred[TRACEGALE_CREDENTIAL_COUNT][CONFIG_TRACEGALE_CRED_MAX_SIZE],
		    const uint16_t len[TRACEGALE_CREDENTIAL_COUNT])
{
	int rc;

	current_tag = CONFIG_TRACEGALE_SEC_TAG;
	if (CLAIM_TAG == CONFIG_TRACEGALE_SEC_TAG) {
		return write_set(CONFIG_TRACEGALE_SEC_TAG, &device_mark, cred, len);
	}
	/* One moment offline for the device's set and for emptying the claim's slot, which enrollment leaves behind. */
	mark_load(&claim_mark);
	tg_cred_hold_offline(true);
	rc = write_set(CONFIG_TRACEGALE_SEC_TAG, &device_mark, cred, len);
	if (rc == 0 && claim_mark.known) {
		/* It held the enrollment key's claim; the device doesn't need it any more. */
		(void)delete_set(CLAIM_TAG, &claim_mark);
	}
	tg_cred_hold_offline(false);
	return rc;
}

int tg_cred_install_claim(const uint8_t cred[TRACEGALE_CREDENTIAL_COUNT][CONFIG_TRACEGALE_CRED_MAX_SIZE],
			  const uint16_t len[TRACEGALE_CREDENTIAL_COUNT])
{
	int rc = write_set(CLAIM_TAG, CLAIM_TAG == CONFIG_TRACEGALE_SEC_TAG ? &device_mark : &claim_mark, cred, len);

	if (rc == 0) {
		current_tag = CLAIM_TAG;
	}
	return rc;
}

int tg_cred_sec_tag(void)
{
#if defined(CONFIG_TRACEGALE_ENROLL)
	return current_tag;
#else
	return CONFIG_TRACEGALE_SEC_TAG;
#endif
}

void tg_cred_forget_key(uint8_t key[CONFIG_TRACEGALE_CRED_MAX_SIZE], uint16_t *len)
{
	uint8_t hash[TG_SHA256_SIZE];

	if (is_key_mark(key, *len) || is_generated_mark(key, *len)) {
		return;
	}
	sha256_of(key, *len, hash);
	/* The whole buffer is cleared, not just the key's length. It's the store's static memory, so this isn't optimised away. */
	memset(key, 0, CONFIG_TRACEGALE_CRED_MAX_SIZE);
	memcpy(key, key_mark_tag, sizeof(key_mark_tag));
	memcpy(&key[sizeof(key_mark_tag)], hash, sizeof(hash));
	*len = KEY_MARK_LEN;
}

void tg_cred_generated_key(const uint8_t point[TG_CRED_POINT_LEN], uint8_t key[TG_CRED_KEY_MARK_LEN])
{
	memcpy(key, generated_mark_tag, sizeof(generated_mark_tag));
	sha256_of(point, TG_CRED_POINT_LEN, &key[sizeof(generated_mark_tag)]);
}

void tg_cred_release(void)
{
	/* The modem keeps its own copy, so the store's memory can change freely. */
	current_tag = CONFIG_TRACEGALE_SEC_TAG;
}

int tg_cred_erase(void)
{
	int rc;

	tg_cred_hold_offline(true);
	current_tag = CONFIG_TRACEGALE_SEC_TAG;
	rc = delete_set(CONFIG_TRACEGALE_SEC_TAG, &device_mark);
	if (CLAIM_TAG != CONFIG_TRACEGALE_SEC_TAG) {
		int claim_rc = delete_set(CLAIM_TAG, &claim_mark);

		rc = rc != 0 ? rc : claim_rc;
	}
	tg_cred_hold_offline(false);
	return rc;
}

/*
 * The public key in AT%KEYGEN's answer: %KEYGEN: "<base64url of the DER SubjectPublicKeyInfo>.<base64url of a COSE
 * signature>". A P-256 key's SubjectPublicKeyInfo is this fixed header, then the uncompressed point.
 */
static const uint8_t p256_spki_header[] = {0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
					   0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00};

int tg_cred_keygen_parse(const char *answer, uint8_t point[TG_CRED_POINT_LEN])
{
	char b64[BASE64_LEN(sizeof(p256_spki_header) + TG_CRED_POINT_LEN) + 1];
	uint8_t der[sizeof(p256_spki_header) + TG_CRED_POINT_LEN + 2];
	const char *start = strchr(answer, '"');
	size_t n = 0;
	size_t der_len = 0;

	if (start == NULL) {
		return -EINVAL;
	}
	/* base64url to base64, padded, as base64_decode wants it. */
	for (const char *p = start + 1; *p != '.' && *p != '"' && *p != '\0'; p++) {
		if (n + 1 >= sizeof(b64)) {
			return -EINVAL;
		}
		b64[n++] = *p == '-' ? '+' : (*p == '_' ? '/' : *p);
	}
	while (n % 4 != 0 && n + 1 < sizeof(b64)) {
		b64[n++] = '=';
	}
	if (n % 4 != 0 || base64_decode(der, sizeof(der), &der_len, (const uint8_t *)b64, n) != 0 ||
	    der_len != sizeof(p256_spki_header) + TG_CRED_POINT_LEN ||
	    memcmp(der, p256_spki_header, sizeof(p256_spki_header)) != 0 || der[sizeof(p256_spki_header)] != 0x04) {
		return -EINVAL;
	}
	memcpy(point, &der[sizeof(p256_spki_header)], TG_CRED_POINT_LEN);
	return 0;
}

int tg_cred_keygen(uint8_t point[TG_CRED_POINT_LEN])
{
	/* The base64url of the key, the COSE signature's, and the framing. */
	static char answer[512];
	int rc;

	tg_cred_hold_offline(true);
	rc = go_offline();
	if (rc != 0) {
		tg_cred_hold_offline(false);
		return rc;
	}
	/* What the device's slot held is about to change, so its record goes first. */
	mark_forget(&device_mark);
	(void)modem_key_mgmt_delete(CONFIG_TRACEGALE_SEC_TAG, types[TRACEGALE_CREDENTIAL_DEVICE_KEY]);
	/* Key type 2, a client private key; answer 1, its public key. */
	rc = nrf_modem_at_cmd(answer, sizeof(answer), "AT%%KEYGEN=%d,2,1", CONFIG_TRACEGALE_SEC_TAG);
	tg_cred_hold_offline(false);
	if (rc != 0) {
		LOG_ERR("The modem couldn't make a key pair: %d", rc);
		return -TRACEGALE_ERR_STORAGE;
	}
	if (tg_cred_keygen_parse(answer, point) != 0) {
		LOG_ERR("The modem's AT%%KEYGEN answer isn't a P-256 public key");
		return -TRACEGALE_ERR_STORAGE;
	}
	return 0;
}
