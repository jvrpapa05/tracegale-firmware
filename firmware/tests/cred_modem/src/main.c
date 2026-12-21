/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests the credentials backend for Nordic's modems (cred_nrf_modem.c) against a fake modem: the PEM it writes, that it writes
 * only when something changed, what happens when the modem refuses because its link is up, and erasing. And enrollment: the
 * key pair the modem makes, the claim's own slot, and taking LTE offline only when something must change.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/base64.h>
#include <zephyr/ztest.h>

#include <modem/modem_key_mgmt.h>
#include <nrf_modem_at.h>

#include "cred.h"

#define TYPES	   3
#define STORE_SIZE 1024

/* The fake modem: the device's slot and the claim's. */
struct fake_slot {
	char data[STORE_SIZE];
	size_t len;
	bool present;
};
static struct fake_slot slot[TYPES];
static struct fake_slot claim_slot[TYPES];
/* Its functional mode: 4 is offline, and 1 is LTE on, when it refuses credential changes. */
static int cfun;
static int cfun_sets;
static bool cfun_fails;
static int keygens;
static int writes;
static int deletes;
/* Returned by a write or delete once `allowed` more have succeeded, as a modem with its link up returns -EPERM. */
static int refusal;
static int allowed;

static struct fake_slot *pick(nrf_sec_tag_t sec_tag)
{
	zassert_true(sec_tag == CONFIG_TRACEGALE_SEC_TAG || sec_tag == CONFIG_TRACEGALE_CLAIM_SEC_TAG);
	return sec_tag == CONFIG_TRACEGALE_SEC_TAG ? slot : claim_slot;
}

static bool lte_on(void)
{
	return cfun == 1 || cfun == 2 || cfun == 21;
}

static int refused(void)
{
	if (lte_on()) {
		return -EPERM;
	}
	if (refusal != 0) {
		if (allowed == 0) {
			return refusal;
		}
		allowed--;
	}
	return 0;
}

int modem_key_mgmt_write(nrf_sec_tag_t sec_tag, enum modem_key_mgmt_cred_type cred_type, const void *buf, size_t len)
{
	int rc = refused();
	struct fake_slot *s = pick(sec_tag);

	zassert_true(cred_type < TYPES);
	if (rc != 0) {
		return rc;
	}
	zassert_true(len <= STORE_SIZE);
	memcpy(s[cred_type].data, buf, len);
	s[cred_type].len = len;
	s[cred_type].present = true;
	writes++;
	return 0;
}

int modem_key_mgmt_delete(nrf_sec_tag_t sec_tag, enum modem_key_mgmt_cred_type cred_type)
{
	int rc = refused();
	struct fake_slot *s = pick(sec_tag);

	if (rc != 0) {
		return rc;
	}
	if (!s[cred_type].present) {
		return -ENOENT;
	}
	s[cred_type].present = false;
	deletes++;
	return 0;
}

int modem_key_mgmt_exists(nrf_sec_tag_t sec_tag, enum modem_key_mgmt_cred_type cred_type, bool *exists)
{
	*exists = pick(sec_tag)[cred_type].present;
	return 0;
}

int nrf_modem_at_scanf(const char *cmd, const char *fmt, ...)
{
	va_list ap;

	zassert_str_equal(cmd, "AT+CFUN?");
	zassert_str_equal(fmt, "+CFUN: %d");
	va_start(ap, fmt);
	*va_arg(ap, int *) = cfun;
	va_end(ap);
	return 1;
}

int nrf_modem_at_printf(const char *fmt, ...)
{
	char cmd[32];
	va_list ap;

	va_start(ap, fmt);
	vsnprintk(cmd, sizeof(cmd), fmt, ap);
	va_end(ap);
	zassert_mem_equal(cmd, "AT+CFUN=", 8);
	if (cfun_fails) {
		/* The modem's own error, as the library returns it: a positive number. */
		return 65536 + 1;
	}
	cfun = (int)strtol(&cmd[8], NULL, 10);
	cfun_sets++;
	return 0;
}

/* The public key the fake modem makes: an uncompressed point. */
static uint8_t made_point[TG_CRED_POINT_LEN];

/* What %KEYGEN answers: the base64url of the key's SubjectPublicKeyInfo, a dot, and a signature, which isn't read. */
static void keygen_answer(char *out, size_t cap, const uint8_t *spki, size_t spki_len)
{
	char b64[200];
	size_t n = 0;

	zassert_ok(base64_encode((uint8_t *)b64, sizeof(b64), &n, spki, spki_len));
	while (n > 0 && b64[n - 1] == '=') {
		n--;
	}
	for (size_t i = 0; i < n; i++) {
		b64[i] = b64[i] == '+' ? '-' : (b64[i] == '/' ? '_' : b64[i]);
	}
	b64[n] = '\0';
	snprintk(out, cap, "%%KEYGEN: \"%s.0oRDoQEmoQRBIfZYQA\"\r\nOK\r\n", b64);
}

static const uint8_t spki_header[] = {0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
				      0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00};

static size_t spki_of(const uint8_t point[TG_CRED_POINT_LEN], uint8_t *out)
{
	memcpy(out, spki_header, sizeof(spki_header));
	memcpy(&out[sizeof(spki_header)], point, TG_CRED_POINT_LEN);
	return sizeof(spki_header) + TG_CRED_POINT_LEN;
}

int nrf_modem_at_cmd(void *buf, size_t len, const char *fmt, ...)
{
	char cmd[48];
	char want[48];
	uint8_t spki[100];
	va_list ap;

	va_start(ap, fmt);
	vsnprintk(cmd, sizeof(cmd), fmt, ap);
	va_end(ap);
	snprintk(want, sizeof(want), "AT%%KEYGEN=%u,2,1", (unsigned int)CONFIG_TRACEGALE_SEC_TAG);
	zassert_str_equal(cmd, want);
	if (lte_on()) {
		/* The modem refuses with error 518 while LTE is on. */
		return 65536 + 518;
	}
	keygens++;
	made_point[0] = 0x04;
	for (int i = 1; i < TG_CRED_POINT_LEN; i++) {
		made_point[i] = (uint8_t)(keygens * 13 + i);
	}
	slot[MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT].present = true;
	keygen_answer(buf, len, spki, spki_of(made_point, spki));
	return 0;
}

static uint8_t cred[TRACEGALE_CREDENTIAL_COUNT][CONFIG_TRACEGALE_CRED_MAX_SIZE];
static uint16_t len[TRACEGALE_CREDENTIAL_COUNT];

static void fill(uint8_t seed)
{
	static const uint16_t sizes[TRACEGALE_CREDENTIAL_COUNT] = {300, 301, 138};

	for (int i = 0; i < TRACEGALE_CREDENTIAL_COUNT; i++) {
		len[i] = sizes[i];
		for (int j = 0; j < sizes[i]; j++) {
			cred[i][j] = (uint8_t)(seed + i * 31 + j * 7);
		}
	}
}

static bool mark_found;

static int mark_read(const char *key, size_t size, settings_read_cb read_cb, void *cb_arg, void *param)
{
	ARG_UNUSED(read_cb);
	ARG_UNUSED(cb_arg);
	ARG_UNUSED(param);
	mark_found = key == NULL && size == 32;
	return 0;
}

static bool mark_stored(void)
{
	mark_found = false;
	zassert_ok(settings_load_subtree_direct("tracegale/modem", mark_read, NULL));
	return mark_found;
}

/* Checks that the modem holds `der` as PEM with this label, in lines of 64 characters. */
static void check_pem(int type, const char *label, const uint8_t *der, size_t der_len)
{
	char begin[40];
	char end[40];
	char body[STORE_SIZE];
	uint8_t decoded[STORE_SIZE];
	size_t body_len = 0;
	size_t decoded_len;
	const char *p = slot[type].data;
	const char *stop = slot[type].data + slot[type].len;

	zassert_true(slot[type].present);
	snprintk(begin, sizeof(begin), "-----BEGIN %s-----\n", label);
	snprintk(end, sizeof(end), "-----END %s-----\n", label);
	zassert_true(slot[type].len > strlen(begin) + strlen(end));
	zassert_mem_equal(p, begin, strlen(begin));
	zassert_mem_equal(stop - strlen(end), end, strlen(end));
	p += strlen(begin);
	stop -= strlen(end);
	while (p < stop) {
		const char *nl = memchr(p, '\n', stop - p);

		zassert_not_null(nl, "every line ends with a newline");
		zassert_true(nl - p <= 64, "lines are at most 64 characters");
		zassert_true(nl == stop - 1 || nl - p == 64, "only the last line is short");
		memcpy(&body[body_len], p, nl - p);
		body_len += nl - p;
		p = nl + 1;
	}
	zassert_ok(base64_decode(decoded, sizeof(decoded), &decoded_len, (const uint8_t *)body, body_len));
	zassert_equal(decoded_len, der_len);
	zassert_mem_equal(decoded, der, der_len);
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	refusal = 0;
	cfun = 4;
	cfun_fails = false;
	(void)tg_cred_erase();
	memset(slot, 0, sizeof(slot));
	memset(claim_slot, 0, sizeof(claim_slot));
	writes = 0;
	cfun_sets = 0;
	keygens = 0;
	deletes = 0;
	fill(1);
}

static void *setup(void)
{
	zassert_ok(settings_subsys_init());
	return NULL;
}

ZTEST(cred_modem, test_writes_pem_of_each_type)
{
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 3);
	check_pem(MODEM_KEY_MGMT_CRED_TYPE_CA_CHAIN, "CERTIFICATE", cred[TRACEGALE_CREDENTIAL_CA], len[TRACEGALE_CREDENTIAL_CA]);
	check_pem(MODEM_KEY_MGMT_CRED_TYPE_PUBLIC_CERT, "CERTIFICATE", cred[TRACEGALE_CREDENTIAL_DEVICE_CERT],
		  len[TRACEGALE_CREDENTIAL_DEVICE_CERT]);
	check_pem(MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT, "PRIVATE KEY", cred[TRACEGALE_CREDENTIAL_DEVICE_KEY],
		  len[TRACEGALE_CREDENTIAL_DEVICE_KEY]);
	zassert_true(mark_stored());
}

ZTEST(cred_modem, test_largest_credentials_fit)
{
	for (int i = 0; i < TRACEGALE_CREDENTIAL_COUNT; i++) {
		len[i] = CONFIG_TRACEGALE_CRED_MAX_SIZE;
		memset(cred[i], 0xa5 + i, CONFIG_TRACEGALE_CRED_MAX_SIZE);
	}
	zassert_ok(tg_cred_install(cred, len));
	check_pem(MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT, "PRIVATE KEY", cred[TRACEGALE_CREDENTIAL_DEVICE_KEY],
		  CONFIG_TRACEGALE_CRED_MAX_SIZE);
}

ZTEST(cred_modem, test_same_credentials_are_not_written_again)
{
	zassert_ok(tg_cred_install(cred, len));
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 3, "a restart with the same credentials writes nothing");
	/* Nor does it need the link down: the modem would refuse a write now. */
	refusal = -EPERM;
	zassert_ok(tg_cred_install(cred, len));
}

ZTEST(cred_modem, test_changed_credentials_are_written)
{
	zassert_ok(tg_cred_install(cred, len));
	fill(2);
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 6);
	check_pem(MODEM_KEY_MGMT_CRED_TYPE_CA_CHAIN, "CERTIFICATE", cred[TRACEGALE_CREDENTIAL_CA], len[TRACEGALE_CREDENTIAL_CA]);
}

ZTEST(cred_modem, test_a_missing_credential_is_written_again)
{
	zassert_ok(tg_cred_install(cred, len));
	slot[MODEM_KEY_MGMT_CRED_TYPE_PUBLIC_CERT].present = false;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 6);
}

ZTEST(cred_modem, test_a_refusal_part_way_leaves_nothing_trusted)
{
	zassert_ok(tg_cred_install(cred, len));
	fill(3);
	/* The modem takes the first credential, then its link comes up. */
	refusal = -EPERM;
	allowed = 1;
	zassert_equal(tg_cred_install(cred, len), -TRACEGALE_ERR_STORAGE);
	zassert_false(mark_stored(), "a mixed set isn't remembered as written");
	/* Back to the first set, which the modem no longer fully holds: it has to be written again. */
	refusal = 0;
	fill(1);
	writes = 0;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 3);
	zassert_true(mark_stored());
}

ZTEST(cred_modem, test_erase_removes_everything)
{
	zassert_ok(tg_cred_install(cred, len));
	zassert_ok(tg_cred_erase());
	zassert_equal(deletes, 3);
	for (int i = 0; i < TYPES; i++) {
		zassert_false(slot[i].present);
	}
	zassert_false(mark_stored());
	zassert_ok(tg_cred_erase(), "erasing again finds nothing, which is fine");
}

ZTEST(cred_modem, test_erase_reports_a_refusal)
{
	zassert_ok(tg_cred_install(cred, len));
	refusal = -EPERM;
	zassert_equal(tg_cred_erase(), -TRACEGALE_ERR_STORAGE);
	zassert_false(mark_stored(), "the credentials are written again at the next install");
	refusal = 0;
	writes = 0;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 3);
}

ZTEST(cred_modem, test_the_key_is_forgotten_once_the_modem_has_it)
{
	uint8_t original[CONFIG_TRACEGALE_CRED_MAX_SIZE];
	uint16_t original_len = len[TRACEGALE_CREDENTIAL_DEVICE_KEY];

	memcpy(original, cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], sizeof(original));
	zassert_ok(tg_cred_install(cred, len));
	tg_cred_forget_key(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], &len[TRACEGALE_CREDENTIAL_DEVICE_KEY]);
	zassert_equal(len[TRACEGALE_CREDENTIAL_DEVICE_KEY], 36, "a marker of a tag and a hash");
	zassert_mem_equal(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], "TGK1", 4);
	for (size_t i = 4; i + 8 <= original_len; i++) {
		zassert_true(memcmp(&cred[TRACEGALE_CREDENTIAL_DEVICE_KEY][i], &original[i], 8) != 0,
			     "no part of the key may remain");
	}
	/* Forgetting again changes nothing, and a restart with the marker needs no write. */
	tg_cred_forget_key(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], &len[TRACEGALE_CREDENTIAL_DEVICE_KEY]);
	zassert_equal(len[TRACEGALE_CREDENTIAL_DEVICE_KEY], 36);
	writes = 0;
	refusal = -EPERM;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 0);
}

ZTEST(cred_modem, test_a_modem_that_lost_the_key_needs_provisioning)
{
	zassert_ok(tg_cred_install(cred, len));
	tg_cred_forget_key(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], &len[TRACEGALE_CREDENTIAL_DEVICE_KEY]);
	slot[MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT].present = false;
	writes = 0;
	zassert_equal(tg_cred_install(cred, len), -TRACEGALE_ERR_STORAGE, "the device has no key to write back");
	zassert_equal(writes, 0, "and must not write the marker as a key");
}

ZTEST(cred_modem, test_lte_goes_offline_for_a_change_and_comes_back)
{
	cfun = 1;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 3);
	zassert_equal(cfun, 1, "back in the mode it was in");
	zassert_equal(cfun_sets, 2, "offline once, then back");
	/* Nothing to change: LTE is left alone. */
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(cfun_sets, 2);
}

ZTEST(cred_modem, test_lte_comes_back_to_the_mode_it_was_in)
{
	cfun = 21;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(cfun, 21);
}

ZTEST(cred_modem, test_no_write_when_lte_cant_go_offline)
{
	cfun = 1;
	cfun_fails = true;
	zassert_equal(tg_cred_install(cred, len), -TRACEGALE_ERR_STORAGE);
	zassert_equal(writes, 0);
	zassert_false(mark_stored());
	cfun_fails = false;
	zassert_ok(tg_cred_install(cred, len), "the next attempt tries again");
	zassert_equal(cfun, 1);
}

ZTEST(cred_modem, test_keygen_gives_the_modems_public_key)
{
	uint8_t point[TG_CRED_POINT_LEN];

	zassert_ok(tg_cred_keygen(point));
	zassert_equal(keygens, 1);
	zassert_mem_equal(point, made_point, sizeof(point));
	zassert_true(slot[MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT].present);
	zassert_equal(cfun_sets, 0, "already offline");
	cfun = 1;
	zassert_ok(tg_cred_keygen(point));
	zassert_equal(cfun, 1);
	zassert_equal(cfun_sets, 2);
	zassert_mem_equal(point, made_point, sizeof(point));
}

ZTEST(cred_modem, test_keygen_answers_that_arent_a_p256_key_are_refused)
{
	uint8_t point[TG_CRED_POINT_LEN];
	uint8_t spki[100];
	char answer[300];
	size_t n;

	made_point[0] = 0x04;
	memset(&made_point[1], 0x5a, TG_CRED_POINT_LEN - 1);
	n = spki_of(made_point, spki);
	keygen_answer(answer, sizeof(answer), spki, n);
	zassert_ok(tg_cred_keygen_parse(answer, point));
	zassert_mem_equal(point, made_point, sizeof(point));

	zassert_equal(tg_cred_keygen_parse("OK", point), -EINVAL, "no quoted key");
	zassert_equal(tg_cred_keygen_parse("%KEYGEN: \"\"", point), -EINVAL, "empty");
	zassert_equal(tg_cred_keygen_parse("%KEYGEN: \"****\"", point), -EINVAL, "not base64url");
	keygen_answer(answer, sizeof(answer), spki, n - 1);
	zassert_equal(tg_cred_keygen_parse(answer, point), -EINVAL, "a byte short");
	spki[3] ^= 1;
	keygen_answer(answer, sizeof(answer), spki, n);
	zassert_equal(tg_cred_keygen_parse(answer, point), -EINVAL, "another key type");
	spki[3] ^= 1;
	spki[sizeof(spki_header)] = 0x02;
	keygen_answer(answer, sizeof(answer), spki, n);
	zassert_equal(tg_cred_keygen_parse(answer, point), -EINVAL, "a compressed point");
}

ZTEST(cred_modem, test_enrollment_goes_offline_twice_and_leaves_no_claim)
{
	uint8_t point[TG_CRED_POINT_LEN];
	uint8_t marker[TG_CRED_KEY_MARK_LEN];

	cfun = 1;
	/* First the key pair and the claim, in one moment offline. */
	tg_cred_hold_offline(true);
	zassert_ok(tg_cred_keygen(point));
	fill(7);
	zassert_ok(tg_cred_install_claim(cred, len));
	tg_cred_hold_offline(false);
	zassert_equal(cfun_sets, 2, "one moment offline for both");
	zassert_equal(cfun, 1);
	zassert_equal(tg_cred_sec_tag(), CONFIG_TRACEGALE_CLAIM_SEC_TAG, "TLS uses the claim");
	zassert_true(claim_slot[MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT].present);
	zassert_true(slot[MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT].present, "the claim doesn't replace the modem's key");
	/* An attempt again after a lost reply writes nothing and leaves LTE alone. */
	zassert_ok(tg_cred_install_claim(cred, len));
	zassert_equal(cfun_sets, 2);
	tg_cred_release();
	zassert_equal(tg_cred_sec_tag(), CONFIG_TRACEGALE_SEC_TAG);

	/* Then the certificate, beside the key the modem made, in a second moment. */
	fill(8);
	tg_cred_generated_key(point, marker);
	zassert_true(tg_cred_key_is_marker(marker, sizeof(marker)));
	memcpy(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], marker, sizeof(marker));
	len[TRACEGALE_CREDENTIAL_DEVICE_KEY] = sizeof(marker);
	writes = 0;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 2, "the CA and certificate; the key is the modem's own");
	zassert_equal(cfun_sets, 4);
	zassert_equal(cfun, 1);
	check_pem(MODEM_KEY_MGMT_CRED_TYPE_PUBLIC_CERT, "CERTIFICATE", cred[TRACEGALE_CREDENTIAL_DEVICE_CERT],
		  len[TRACEGALE_CREDENTIAL_DEVICE_CERT]);
	for (int i = 0; i < TYPES; i++) {
		zassert_false(claim_slot[i].present, "the claim is gone");
	}
	/* The forgetting step keeps the marker, and a restart writes nothing. */
	tg_cred_forget_key(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], &len[TRACEGALE_CREDENTIAL_DEVICE_KEY]);
	zassert_mem_equal(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], marker, sizeof(marker));
	writes = 0;
	zassert_ok(tg_cred_install(cred, len));
	zassert_equal(writes, 0);
	zassert_equal(cfun_sets, 4);
}

ZTEST(cred_modem, test_a_modem_that_lost_its_own_key_needs_enrolling)
{
	uint8_t point[TG_CRED_POINT_LEN];
	uint8_t marker[TG_CRED_KEY_MARK_LEN];

	zassert_ok(tg_cred_keygen(point));
	tg_cred_generated_key(point, marker);
	memcpy(cred[TRACEGALE_CREDENTIAL_DEVICE_KEY], marker, sizeof(marker));
	len[TRACEGALE_CREDENTIAL_DEVICE_KEY] = sizeof(marker);
	slot[MODEM_KEY_MGMT_CRED_TYPE_PRIVATE_CERT].present = false;
	writes = 0;
	zassert_equal(tg_cred_install(cred, len), -TRACEGALE_ERR_STORAGE);
	zassert_equal(writes, 0, "and must not write the marker as a key");
}

ZTEST(cred_modem, test_erase_empties_the_claim_too)
{
	fill(7);
	zassert_ok(tg_cred_install_claim(cred, len));
	tg_cred_release();
	fill(1);
	zassert_ok(tg_cred_install(cred, len));
	cfun = 1;
	zassert_ok(tg_cred_erase());
	for (int i = 0; i < TYPES; i++) {
		zassert_false(slot[i].present);
		zassert_false(claim_slot[i].present);
	}
	zassert_equal(cfun, 1);
}

ZTEST_SUITE(cred_modem, NULL, setup, before, NULL, NULL);
