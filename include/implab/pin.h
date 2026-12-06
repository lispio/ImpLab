/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * PIN protecting the settings (doc/security.en.md): 4 to 8 digits, optional (no default PIN).
 *
 * Only a salted hash is kept in flash (PBKDF2-HMAC-SHA256, random 16-byte salt), never the PIN. A short
 * PIN can still be found by trying all of them by someone who reads the flash; on the device, wrong
 * attempts are limited instead: after every 3 wrong PINs the next attempt waits 30 s, doubling with every
 * further 3 up to 1 h. The count of wrong attempts is kept in flash, so a reset does not clear it (after
 * start the wait begins again).
 *
 * Events: pin_set, pin_removed, pin_wrong (attempt number), pin_locked (wait); never the digits.
 * Thread-safe; loaded by implab_config_init().
 */

#ifndef IMPLAB_PIN_H_
#define IMPLAB_PIN_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMPLAB_PIN_MIN 4
#define IMPLAB_PIN_MAX 8

/** @return true if @p pin has the right form (IMPLAB_PIN_MIN..IMPLAB_PIN_MAX digits). */
bool implab_pin_is_valid(const char *pin);

/** @return true if a PIN is set. */
bool implab_pin_is_set(void);

/**
 * Check a PIN. Takes some time on purpose (PBKDF2), call it from a thread that may wait (not an interrupt).
 * @return 0 if it is right (or no PIN is set), -EACCES if it is wrong, -EBUSY while attempts are locked.
 */
int implab_pin_check(const char *pin);

/**
 * implab_pin_check() with @p by added to the details of the pin_wrong and pin_locked events (e.g.
 * "by=web ip=192.168.0.23"; NULL: none), so the events show where a wrong PIN came from.
 */
int implab_pin_check_by(const char *pin, const char *by);

/** A number that changes whenever the PIN is set, changed or removed (e.g. to end logins made before). */
uint32_t implab_pin_generation(void);

/** @return seconds until the next attempt is allowed, 0 if it is allowed now. */
uint32_t implab_pin_wait_s(void);

/**
 * Set a new PIN (the caller has checked the old one). @return 0, -EINVAL for a PIN of the wrong form, or a
 * negative error code (crypto or flash).
 */
int implab_pin_set(const char *pin);

/** Remove the PIN (the caller has checked it). @return 0 or a negative error code. */
int implab_pin_remove(void);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_PIN_H_ */
