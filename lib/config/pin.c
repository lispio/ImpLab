/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * PIN: salted hash in flash, limited wrong attempts (see include/implab/pin.h).
 * Keys: "implab/pin/hash" (struct stored), "implab/pin/fails" (uint16_t).
 */

#include <errno.h>
#include <string.h>

#include <psa/crypto.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <implab/errors.h>
#include <implab/events.h>
#include <implab/pin.h>

LOG_MODULE_REGISTER(implab_pin, LOG_LEVEL_INF);

#define SALT_LEN       16
#define HASH_LEN       32
#define FAILS_PER_STEP 3
#define FIRST_WAIT_S   30
#define MAX_WAIT_S     3600

/* The iteration count is stored with the hash, so it can be raised later without losing the PIN. */
struct stored {
	uint32_t iterations;
	uint8_t salt[SALT_LEN];
	uint8_t hash[HASH_LEN];
};

static struct stored pin;
static bool pin_set;
static uint16_t fails;
static int64_t locked_until; /* uptime in ms */
static K_MUTEX_DEFINE(lock);

static uint32_t wait_for(uint16_t n)
{
	uint32_t wait = FIRST_WAIT_S;

	for (uint16_t step = FAILS_PER_STEP; step < n && wait < MAX_WAIT_S; step += FAILS_PER_STEP) {
		wait *= 2;
	}
	return MIN(wait, MAX_WAIT_S);
}

/* After every FAILS_PER_STEP wrong attempts the next one waits; also after a start (count in flash). */
static void start_wait(void)
{
	if (fails >= FAILS_PER_STEP && fails % FAILS_PER_STEP == 0) {
		locked_until = k_uptime_get() + (int64_t)wait_for(fails) * 1000;
	} else {
		locked_until = 0;
	}
}

static int on_load(const char *key, size_t len, settings_read_cb read, void *arg)
{
	const char *next;

	if (settings_name_steq(key, "hash", &next) && next == NULL) {
		struct stored value;

		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len && value.iterations > 0) {
			pin = value;
			pin_set = true;
		} else if (len == 0) {
			pin_set = false; /* removed */
		} else {
			LOG_WRN("stored PIN not valid, ignored");
		}
		return 0;
	}
	if (settings_name_steq(key, "fails", &next) && next == NULL) {
		uint16_t value;

		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len) {
			fails = value;
			start_wait();
		}
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(implab_pin, "implab/pin", NULL, on_load, NULL, NULL);

bool implab_pin_is_valid(const char *p)
{
	size_t len = 0;

	if (p == NULL) {
		return false;
	}
	for (; p[len] != '\0'; len++) {
		if (len == IMPLAB_PIN_MAX || p[len] < '0' || p[len] > '9') {
			return false;
		}
	}
	return len >= IMPLAB_PIN_MIN;
}

static int derive(const char *p, const uint8_t *salt, uint32_t iterations, uint8_t *hash)
{
	psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
	psa_status_t st = psa_crypto_init();

	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_setup(&op, PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256));
	}
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_input_integer(&op, PSA_KEY_DERIVATION_INPUT_COST, iterations);
	}
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT, salt, SALT_LEN);
	}
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_PASSWORD, (const uint8_t *)p,
						    strlen(p));
	}
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_output_bytes(&op, hash, HASH_LEN);
	}
	psa_key_derivation_abort(&op);
	if (st != PSA_SUCCESS) {
		LOG_ERR("PBKDF2 failed (%d)", (int)st);
		return -EIO;
	}
	return 0;
}

/* Constant time, so the time taken does not tell how many bytes matched. */
static bool same(const uint8_t *a, const uint8_t *b, size_t n)
{
	uint8_t diff = 0;

	for (size_t i = 0; i < n; i++) {
		diff |= a[i] ^ b[i];
	}
	return diff == 0;
}

static void save_fails(void)
{
	int err = settings_save_one("implab/pin/fails", &fails, sizeof(fails));

	if (err != 0) {
		LOG_ERR("PIN attempts not saved (%d)", err);
	}
}

bool implab_pin_is_set(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool set = pin_set;

	k_mutex_unlock(&lock);
	return set;
}

uint32_t implab_pin_wait_s(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	int64_t left = locked_until - k_uptime_get();

	k_mutex_unlock(&lock);
	return left > 0 ? (uint32_t)((left + 999) / 1000) : 0;
}

static uint32_t generation;

uint32_t implab_pin_generation(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	uint32_t g = generation;

	k_mutex_unlock(&lock);
	return g;
}

int implab_pin_check(const char *p)
{
	return implab_pin_check_by(p, NULL);
}

int implab_pin_check_by(const char *p, const char *by)
{
	uint8_t hash[HASH_LEN];
	int ret;

	k_mutex_lock(&lock, K_FOREVER);
	if (!pin_set) {
		k_mutex_unlock(&lock);
		return 0;
	}
	if (locked_until > k_uptime_get()) {
		k_mutex_unlock(&lock);
		return -EBUSY;
	}
	int64_t start = k_uptime_get();

	if (implab_pin_is_valid(p) && derive(p, pin.salt, pin.iterations, hash) == 0 &&
	    same(hash, pin.hash, HASH_LEN)) {
		ret = 0;
		if (fails != 0) {
			fails = 0;
			locked_until = 0;
			save_fails();
		}
	} else {
		ret = -EACCES;
		fails++;
		save_fails();
		implab_event_code(IMPLAB_EVENT_PIN_WRONG, IMPLAB_ERROR_PIN_WRONG, "attempt=%u%s%s", fails,
				  by != NULL ? " " : "", by != NULL ? by : "");
		start_wait();
		if (locked_until != 0) {
			implab_event_code(IMPLAB_EVENT_PIN_LOCKED, IMPLAB_ERROR_PIN_LOCKED, "wait=%u%s%s", wait_for(fails),
					  by != NULL ? " " : "", by != NULL ? by : "");
		}
	}
	LOG_DBG("PIN check %lld ms", k_uptime_get() - start);
	memset(hash, 0, sizeof(hash));
	k_mutex_unlock(&lock);
	return ret;
}

int implab_pin_set(const char *p)
{
	struct stored value = {.iterations = CONFIG_IMPLAB_PIN_ITERATIONS};
	int err;

	if (!implab_pin_is_valid(p)) {
		return -EINVAL;
	}
	if (psa_crypto_init() != PSA_SUCCESS || psa_generate_random(value.salt, SALT_LEN) != PSA_SUCCESS) {
		return -EIO;
	}
	int64_t start = k_uptime_get();

	err = derive(p, value.salt, value.iterations, value.hash);
	if (err != 0) {
		return err;
	}
	LOG_INF("PIN hash: %u iterations, %lld ms", value.iterations, k_uptime_get() - start);

	k_mutex_lock(&lock, K_FOREVER);
	err = settings_save_one("implab/pin/hash", &value, sizeof(value));
	if (err == 0) {
		pin = value;
		pin_set = true;
		fails = 0;
		locked_until = 0;
		generation++;
		save_fails();
		implab_event_code(IMPLAB_EVENT_PIN_SET, IMPLAB_SUCCESS_PIN_SET, NULL);
	} else {
		LOG_ERR("PIN not saved (%d)", err);
	}
	k_mutex_unlock(&lock);
	memset(&value, 0, sizeof(value));
	return err;
}

int implab_pin_remove(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	int err = settings_delete("implab/pin/hash");

	if (err == 0) {
		memset(&pin, 0, sizeof(pin));
		pin_set = false;
		fails = 0;
		locked_until = 0;
		generation++;
		save_fails();
		implab_event_code(IMPLAB_EVENT_PIN_REMOVED, IMPLAB_SUCCESS_PIN_REMOVED, NULL);
	} else {
		LOG_ERR("PIN not removed (%d)", err);
	}
	k_mutex_unlock(&lock);
	return err;
}
