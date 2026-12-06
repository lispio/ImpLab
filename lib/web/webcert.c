/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Key and self-signed certificate of the local page (see include/implab/webcert.h). The key is made with
 * PSA (random from the hardware entropy source), the certificate is signed with it by mbedTLS; both are
 * kept in DER in flash. The key is never logged.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/util.h>

#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/webcert.h>

LOG_MODULE_REGISTER(implab_webcert, LOG_LEVEL_INF);

#define KEY_MAX    160 /* a P-256 key in DER with its public part: about 121 B */
#define CERT_MAX   640 /* the certificate in DER: about 400 B */
#define SERIAL_LEN 16
/* Fixed: the clock may not be set when the certificate is made; the browser asks about it anyway. */
#define NOT_BEFORE "20260101000000"
#define NOT_AFTER  "20991231235959"

static uint8_t key_der[KEY_MAX];
static size_t key_len;
static uint8_t cert_der[CERT_MAX];
static size_t cert_len;

static int on_load(const char *name, size_t len, settings_read_cb read, void *arg)
{
	const char *next;

	if (settings_name_steq(name, "key", &next) && next == NULL) {
		key_len = len <= sizeof(key_der) && read(arg, key_der, len) == (ssize_t)len ? len : 0;
		return 0;
	}
	if (settings_name_steq(name, "crt", &next) && next == NULL) {
		cert_len = len <= sizeof(cert_der) && read(arg, cert_der, len) == (ssize_t)len ? len : 0;
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(implab_web, "implab/web", NULL, on_load, NULL, NULL);

/* "CN=implab-1a2b,O=Imp Lab": the end of the board id tells nexuss apart in the browser's list. */
static void subject_name(char *buf, size_t size)
{
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];

	implab_config_device_name(name, sizeof(name)); /* also the name in the network (mDNS, own network) */
	snprintf(buf, size, "CN=%s,O=Imp Lab", name);
}

/* DER written by mbedTLS at the end of @p buf (@p len bytes) to the start of @p out. */
static int take_der(int len, const uint8_t *buf, size_t size, uint8_t *out, size_t *out_len)
{
	if (len <= 0) {
		return len < 0 ? -EIO : -EINVAL;
	}
	memcpy(out, &buf[size - (size_t)len], (size_t)len);
	*out_len = (size_t)len;
	return 0;
}

/* The certificate of @p pk (its own key signs it) into @p out. */
static int write_cert(mbedtls_pk_context *pk, uint8_t *work, size_t size, uint8_t *out, size_t *out_len)
{
	mbedtls_x509write_cert crt;
	uint8_t serial[SERIAL_LEN];
	char subject[40];
	int ret;

	if (psa_generate_random(serial, sizeof(serial)) != PSA_SUCCESS) {
		return -EIO;
	}
	serial[0] = (serial[0] & 0x7f) | 0x40; /* positive, and no leading zero byte */
	subject_name(subject, sizeof(subject));

	mbedtls_x509write_crt_init(&crt);
	mbedtls_x509write_crt_set_version(&crt, MBEDTLS_X509_CRT_VERSION_3);
	mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
	mbedtls_x509write_crt_set_subject_key(&crt, pk);
	mbedtls_x509write_crt_set_issuer_key(&crt, pk);
	ret = mbedtls_x509write_crt_set_subject_name(&crt, subject);
	if (ret == 0) {
		ret = mbedtls_x509write_crt_set_issuer_name(&crt, subject);
	}
	if (ret == 0) {
		ret = mbedtls_x509write_crt_set_serial_raw(&crt, serial, sizeof(serial));
	}
	if (ret == 0) {
		ret = mbedtls_x509write_crt_set_validity(&crt, NOT_BEFORE, NOT_AFTER);
	}
	if (ret == 0) {
		ret = mbedtls_x509write_crt_set_basic_constraints(&crt, 0, -1); /* not a CA */
	}
	if (ret == 0) {
		ret = take_der(mbedtls_x509write_crt_der(&crt, work, size), work, size, out, out_len);
	} else {
		ret = -EINVAL;
	}
	mbedtls_x509write_crt_free(&crt);
	return ret;
}

/* A new key and certificate, stored, then used. */
static int make(void)
{
	static uint8_t work[CERT_MAX];
	static uint8_t new_key[KEY_MAX];
	static uint8_t new_cert[CERT_MAX];
	size_t new_key_len = 0;
	size_t new_cert_len = 0;
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
	mbedtls_pk_context pk;
	int64_t start = k_uptime_get();
	int ret;

	if (psa_crypto_init() != PSA_SUCCESS) {
		return -EIO;
	}
	psa_set_key_type(&attr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
	psa_set_key_bits(&attr, 256);
	psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_EXPORT);
	psa_set_key_algorithm(&attr, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
	if (psa_generate_key(&attr, &id) != PSA_SUCCESS) {
		return -EIO;
	}
	mbedtls_pk_init(&pk);
	ret = mbedtls_pk_copy_from_psa(id, &pk) == 0 ? 0 : -EIO;
	psa_destroy_key(id);
	if (ret == 0) {
		ret = take_der(mbedtls_pk_write_key_der(&pk, work, sizeof(work)), work, sizeof(work), new_key,
			       &new_key_len);
	}
	if (ret == 0) {
		ret = write_cert(&pk, work, sizeof(work), new_cert, &new_cert_len);
	}
	mbedtls_pk_free(&pk);
	memset(work, 0, sizeof(work)); /* held the key */
	if (ret == 0) {
		ret = settings_save_one("implab/web/key", new_key, new_key_len);
	}
	if (ret == 0) {
		ret = settings_save_one("implab/web/crt", new_cert, new_cert_len);
	}
	if (ret == 0) {
		memcpy(key_der, new_key, new_key_len);
		key_len = new_key_len;
		memcpy(cert_der, new_cert, new_cert_len);
		cert_len = new_cert_len;
		LOG_INF("new key and certificate for the local page (%d ms)", (int)(k_uptime_get() - start));
#if defined(CONFIG_IMPLAB_EVENTS)
		/* A new fingerprint: the browser warns again, so it is in the history (and later at the server). */
		implab_event_code(IMPLAB_EVENT_WEB_CERTIFICATE, IMPLAB_SUCCESS_CERTIFICATE, NULL);
#endif
	} else {
		LOG_ERR("no certificate for the local page (%d)", ret);
	}
	memset(new_key, 0, sizeof(new_key));
	return ret;
}

int implab_webcert_init(void)
{
	key_len = 0;
	cert_len = 0;
	int err = settings_load_subtree("implab/web");

	if (err != 0) {
		return err;
	}
	if (key_len > 0 && cert_len > 0) {
		return 0;
	}
	return make();
}

int implab_webcert_renew(void)
{
	return make();
}

const uint8_t *implab_webcert_cert(size_t *len)
{
	*len = cert_len;
	return cert_len > 0 ? cert_der : NULL;
}

const uint8_t *implab_webcert_key(size_t *len)
{
	*len = key_len;
	return key_len > 0 ? key_der : NULL;
}

int implab_webcert_fingerprint(uint8_t out[IMPLAB_WEBCERT_FINGERPRINT_LEN])
{
	size_t n = 0;

	if (cert_len == 0) {
		return -ENOENT;
	}
	if (psa_crypto_init() != PSA_SUCCESS ||
	    psa_hash_compute(PSA_ALG_SHA_256, cert_der, cert_len, out, IMPLAB_WEBCERT_FINGERPRINT_LEN, &n) !=
		    PSA_SUCCESS ||
	    n != IMPLAB_WEBCERT_FINGERPRINT_LEN) {
		return -EIO;
	}
	return 0;
}

void implab_webcert_fingerprint_text(char *buf, size_t size)
{
	uint8_t fp[IMPLAB_WEBCERT_FINGERPRINT_LEN];

	if (size == 0) {
		return;
	}
	buf[0] = '\0';
	if (size < IMPLAB_WEBCERT_FINGERPRINT_TEXT || implab_webcert_fingerprint(fp) != 0) {
		return;
	}
	for (size_t i = 0; i < sizeof(fp); i++) {
		snprintf(&buf[i * 3], 4, i + 1 < sizeof(fp) ? "%02X:" : "%02X", fp[i]);
	}
}
