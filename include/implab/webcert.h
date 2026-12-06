/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The key and certificate of the nexus's local page (HTTPS). The nexus makes them itself the first time
 * they are needed: an ECDSA P-256 key and a self-signed certificate, kept in flash (lib/config, keys
 * implab/web/key and implab/web/crt). The browser cannot check a self-signed certificate, so the screen
 * shows its SHA-256 fingerprint to compare with the one the browser shows. The key never goes to a log,
 * an event or the card; the fingerprint is not a secret.
 */

#ifndef IMPLAB_WEBCERT_H_
#define IMPLAB_WEBCERT_H_

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

/** SHA-256 fingerprint of the certificate. */
#define IMPLAB_WEBCERT_FINGERPRINT_LEN 32

/** The fingerprint as text, "AB:CD:...": 32 x 2 hex digits, 31 colons and the end. */
#define IMPLAB_WEBCERT_FINGERPRINT_TEXT (IMPLAB_WEBCERT_FINGERPRINT_LEN * 3)

#if defined(CONFIG_IMPLAB_WEBCERT)
/**
 * Load the key and the certificate from flash, or make and store new ones if there are none (the first
 * start; takes a moment). Call after implab_config_init().
 * @return 0, or a negative error (then there is no certificate).
 */
int implab_webcert_init(void);

/** Make a new key and certificate and store them (the old ones are gone). @return 0 or a negative error. */
int implab_webcert_renew(void);

/** The certificate (DER) after implab_webcert_init(), for the TLS credentials. @return NULL if none. */
const uint8_t *implab_webcert_cert(size_t *len);

/** The private key (DER) after implab_webcert_init(), for the TLS credentials. @return NULL if none. */
const uint8_t *implab_webcert_key(size_t *len);

/** The SHA-256 fingerprint of the certificate into @p out. @return 0, or -ENOENT without a certificate. */
int implab_webcert_fingerprint(uint8_t out[IMPLAB_WEBCERT_FINGERPRINT_LEN]);

/** The fingerprint as "AB:CD:..." into @p buf (at least IMPLAB_WEBCERT_FINGERPRINT_TEXT); "" without one. */
void implab_webcert_fingerprint_text(char *buf, size_t size);
#else
/* No local page on this build: no certificate. */
static inline void implab_webcert_fingerprint_text(char *buf, size_t size)
{
	if (size > 0) {
		buf[0] = '\0';
	}
}
#endif

#endif /* IMPLAB_WEBCERT_H_ */
