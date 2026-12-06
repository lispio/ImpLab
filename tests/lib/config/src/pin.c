/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * PIN (include/implab/pin.h): form, hash in flash without the digits, right and wrong PINs, waiting after
 * 3 wrong PINs (doubling), the count of wrong PINs kept over a restart, events without the digits.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/ztest.h>

#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/pin.h>

static uint8_t raw[64];
static ssize_t raw_len;

static int read_raw(const char *key, size_t len, settings_read_cb read, void *arg, void *param)
{
	ARG_UNUSED(key);
	ARG_UNUSED(param);
	raw_len = len <= sizeof(raw) ? read(arg, raw, len) : -1;
	return 0;
}

/* Take the waiting events; fail if any of them contains @p digits; return the last code + detail. */
/* The code of the event whose detail was taken last. */
static uint16_t last_result;

static int last_event(const char *digits, char *detail, size_t size)
{
	struct implab_event_rec ev;
	int code = -1;

	while (implab_events_peek(&ev)) {
		zassert_is_null(strstr(ev.detail, digits), "PIN in an event: %s", ev.detail);
		code = ev.code;
		last_result = ev.result;
		strncpy(detail, ev.detail, size - 1);
		detail[size - 1] = '\0';
		implab_events_commit();
	}
	return code;
}

void test_config_start(void);

static void *setup(void)
{
	test_config_start();
	return NULL;
}

/* Every test starts without a PIN and without wrong attempts. */
static void before(void *f)
{
	ARG_UNUSED(f);
	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
}

ZTEST(implab_pin, test_1_form)
{
	static const char *const bad[] = {"", "123", "123456789", "12a4", "12 34", "-1234"};

	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		zassert_false(implab_pin_is_valid(bad[i]), "\"%s\" accepted", bad[i]);
	}
	zassert_false(implab_pin_is_valid(NULL));
	zassert_true(implab_pin_is_valid("0000"));
	zassert_true(implab_pin_is_valid("12345678"));
	zassert_equal(implab_pin_set("12a4"), -EINVAL);
}

ZTEST(implab_pin, test_2_no_pin_by_default)
{
	zassert_false(implab_pin_is_set(), "no default PIN");
	zassert_ok(implab_pin_check("0000"), "nothing to check without a PIN");
}

ZTEST(implab_pin, test_3_set_and_check)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	int64_t start = k_uptime_get();

	zassert_ok(implab_pin_set("482913"));
	TC_PRINT("PIN set in %lld ms (simulated time)\n", k_uptime_get() - start);
	zassert_true(implab_pin_is_set());
	zassert_equal(last_event("482913", detail, sizeof(detail)), IMPLAB_EVENT_PIN_SET);

	/* Only salt and hash in flash, not the digits. */
	settings_load_subtree_direct("implab/pin/hash", read_raw, NULL);
	zassert_equal(raw_len, 4 + 16 + 32, "stored %d B", (int)raw_len);
	for (ssize_t i = 0; i + 6 <= raw_len; i++) {
		zassert_false(memcmp(&raw[i], "482913", 6) == 0, "PIN in flash");
	}

	zassert_ok(implab_pin_check("482913"));
	zassert_equal(implab_pin_check("482914"), -EACCES);
	zassert_equal(last_event("482914", detail, sizeof(detail)), IMPLAB_EVENT_PIN_WRONG);
	zassert_str_equal(detail, "attempt=1");
	zassert_equal(last_result, IMPLAB_ERROR_PIN_WRONG, "the security code in its column");
	zassert_equal(implab_pin_check("48291"), -EACCES, "a PIN of the wrong form is a wrong PIN");
	zassert_ok(implab_pin_check("482913"), "a right PIN clears the count");
	zassert_equal(implab_pin_wait_s(), 0);
}

ZTEST(implab_pin, test_4_wait_after_three_wrong)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	zassert_ok(implab_pin_set("4829"));
	for (int i = 0; i < 3; i++) {
		zassert_equal(implab_pin_check("1111"), -EACCES);
	}
	zassert_equal(last_event("1111", detail, sizeof(detail)), IMPLAB_EVENT_PIN_LOCKED);
	zassert_str_equal(detail, "wait=30");
	zassert_equal(last_result, IMPLAB_ERROR_PIN_LOCKED);
	zassert_equal(implab_pin_wait_s(), 30);
	zassert_equal(implab_pin_check("4829"), -EBUSY, "even the right PIN waits");

	/* Wrong again after the wait: 3 more wrong PINs wait twice as long. */
	k_sleep(K_SECONDS(30));
	zassert_equal(implab_pin_wait_s(), 0);
	for (int i = 0; i < 3; i++) {
		zassert_equal(implab_pin_check("2222"), -EACCES);
	}
	zassert_equal(implab_pin_wait_s(), 60, "wait %u s", implab_pin_wait_s());

	/* As after a reset: the count is read from flash and the wait begins again. */
	k_sleep(K_SECONDS(20));
	zassert_ok(implab_config_init());
	zassert_equal(implab_pin_wait_s(), 60, "a reset does not end the wait");

	k_sleep(K_SECONDS(60));
	zassert_ok(implab_pin_check("4829"));
	zassert_equal(implab_pin_check("3333"), -EACCES);
	zassert_str_equal((last_event("3333", detail, sizeof(detail)), detail), "attempt=1", "count cleared");
	zassert_ok(implab_pin_check("4829"));
}

ZTEST(implab_pin, test_5_longest_wait_is_one_hour)
{
	zassert_ok(implab_pin_set("4829"));
	for (int round = 0; round < 10; round++) {
		for (int i = 0; i < 3; i++) {
			zassert_equal(implab_pin_check("1111"), -EACCES);
		}
		uint32_t wait = implab_pin_wait_s();

		zassert_true(wait <= 3600, "wait %u s", wait);
		k_sleep(K_SECONDS(wait));
	}
	for (int i = 0; i < 3; i++) {
		implab_pin_check_by("1111", "by=web ip=192.168.100.100");
	}
	zassert_equal(implab_pin_wait_s(), 3600);
	/* The longest detail (one hour, the longest address) fits whole: nothing of the address is cut. */
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	zassert_equal(last_event("1111", detail, sizeof(detail)), IMPLAB_EVENT_PIN_LOCKED);
	zassert_str_equal(detail, "wait=3600 by=web ip=192.168.100.100");
	k_sleep(K_SECONDS(3600));
	zassert_ok(implab_pin_check("4829"));
}

ZTEST(implab_pin, test_6_remove)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	zassert_ok(implab_pin_set("4829"));
	zassert_ok(implab_pin_remove());
	zassert_false(implab_pin_is_set());
	zassert_equal(last_event("4829", detail, sizeof(detail)), IMPLAB_EVENT_PIN_REMOVED);
	zassert_ok(implab_config_init());
	zassert_false(implab_pin_is_set(), "still removed after a restart");
	zassert_ok(implab_pin_check("1111"));
}

ZTEST_SUITE(implab_pin, NULL, setup, before, NULL, NULL);
