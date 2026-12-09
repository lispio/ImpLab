/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Tests for lib/clock. On native_sim the RTC path runs on the emulated RTC (alias "rtc"); on a board
 * without an RTC the same tests check that the time is not kept across a (simulated) restart.
 */

#include <errno.h>
#include <time.h>

#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/timeutil.h>
#include <zephyr/ztest.h>

#include <implab/clock.h>

#define HAS_RTC DT_HAS_ALIAS(rtc)

static enum implab_clock_source source_at_first_start;

static struct implab_datetime dt(uint16_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s)
{
	return (struct implab_datetime){y, mo, d, h, mi, s};
}

ZTEST(implab_clock, test_days_in_month)
{
	zassert_equal(implab_days_in_month(2024, 2), 29, "2024 is a leap year");
	zassert_equal(implab_days_in_month(2023, 2), 28);
	zassert_equal(implab_days_in_month(2000, 2), 29, "divisible by 400: leap year");
	zassert_equal(implab_days_in_month(2100, 2), 28, "divisible by 100: not a leap year");
	zassert_equal(implab_days_in_month(2025, 4), 30);
	zassert_equal(implab_days_in_month(2025, 12), 31);
	zassert_equal(implab_days_in_month(2025, 0), 0);
	zassert_equal(implab_days_in_month(2025, 13), 0);
}

ZTEST(implab_clock, test_datetime_valid)
{
	struct implab_datetime ok[] = {
		dt(2000, 1, 1, 0, 0, 0),
		dt(2099, 12, 31, 23, 59, 59),
		dt(2024, 2, 29, 12, 30, 0),
	};

	for (size_t i = 0; i < ARRAY_SIZE(ok); i++) {
		zassert_true(implab_datetime_is_valid(&ok[i]), "case %zu", i);
	}
}

ZTEST(implab_clock, test_datetime_invalid)
{
	struct implab_datetime bad[] = {
		dt(1999, 12, 31, 23, 59, 59), /* before the supported range */
		dt(2100, 1, 1, 0, 0, 0),      /* after the supported range */
		dt(2025, 0, 1, 0, 0, 0),      /* month 0 */
		dt(2025, 13, 1, 0, 0, 0),     /* month 13 */
		dt(2025, 1, 0, 0, 0, 0),      /* day 0 */
		dt(2025, 4, 31, 0, 0, 0),     /* April has 30 days */
		dt(2023, 2, 29, 0, 0, 0),     /* not a leap year */
		dt(2025, 1, 1, 24, 0, 0),
		dt(2025, 1, 1, 0, 60, 0),
		dt(2025, 1, 1, 0, 0, 60),
	};

	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		zassert_false(implab_datetime_is_valid(&bad[i]), "case %zu", i);
	}
	zassert_false(implab_datetime_is_valid(NULL));
}

ZTEST(implab_clock, test_first_start_is_unset)
{
	/* Measured in the suite setup, before any test set the time (the emulated RTC starts empty). */
	zassert_equal(source_at_first_start, IMPLAB_CLOCK_UNSET);
}

ZTEST(implab_clock, test_set_invalid_changes_nothing)
{
	struct implab_datetime good = dt(2026, 5, 10, 8, 0, 0);
	struct implab_datetime bad = dt(2026, 2, 30, 8, 0, 0);
	struct implab_datetime now;

	zassert_ok(implab_clock_set(&good));
	zassert_equal(implab_clock_set(&bad), -EINVAL);
	zassert_equal(implab_clock_set(NULL), -EINVAL);
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_USER);
	zassert_ok(implab_clock_get(&now));
	zassert_equal(now.month, 5);
	zassert_equal(now.day, 10);
}

ZTEST(implab_clock, test_set_and_get)
{
	struct implab_datetime set = dt(2026, 11, 20, 14, 35, 10);
	struct implab_datetime now;

	zassert_ok(implab_clock_set(&set));
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_USER);
	zassert_true(implab_clock_is_set());
	zassert_ok(implab_clock_get(&now));
	zassert_equal(now.year, 2026);
	zassert_equal(now.month, 11);
	zassert_equal(now.day, 20);
	zassert_equal(now.hour, 14);
	zassert_equal(now.minute, 35);
	zassert_true(now.second == 10 || now.second == 11);
}

ZTEST(implab_clock, test_time_at_uptime)
{
	struct implab_datetime set = dt(2026, 11, 23, 14, 35, 0);
	struct implab_datetime at;
	uint16_t ms;

	zassert_ok(implab_clock_set(&set));
	int64_t now = k_uptime_get();

	/* A log message from 2.5 s ago. */
	zassert_true(implab_clock_at_uptime(now - 2500, &at, &ms));
	zassert_true(at.hour == 14 && at.minute == 34 && at.second == 57, "%02u:%02u:%02u", at.hour, at.minute,
		     at.second);
	zassert_true(ms >= 400 && ms <= 600, "%u ms", ms);
	zassert_true(implab_clock_at_uptime(now, &at, NULL));
	zassert_true(at.minute == 35 && at.second == 0);
}

ZTEST(implab_clock, test_time_advances_across_midnight)
{
	struct implab_datetime set = dt(2024, 2, 28, 23, 59, 59);
	struct implab_datetime now;

	zassert_ok(implab_clock_set(&set));
	k_sleep(K_MSEC(1100));
	zassert_ok(implab_clock_get(&now));
	/* 2024 is a leap year: the next day is February 29. */
	zassert_equal(now.month, 2);
	zassert_equal(now.day, 29);
	zassert_equal(now.hour, 0);
	zassert_equal(now.minute, 0);
}

ZTEST(implab_clock, test_restart)
{
	struct implab_datetime set = dt(2026, 7, 1, 6, 0, 0);
	struct implab_datetime now;

	zassert_ok(implab_clock_set(&set));
	/* Simulated restart: the clock starts again from the RTC, if there is one. */
	zassert_ok(implab_clock_init());
	zassert_ok(implab_clock_get(&now));
#if HAS_RTC
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_RTC, "time restored from the RTC");
	zassert_equal(now.year, 2026);
	zassert_equal(now.month, 7);
	zassert_equal(now.day, 1);
	zassert_equal(now.hour, 6);
#else
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_UNSET, "no RTC: the time is lost");
	zassert_false(implab_clock_is_set());
	zassert_equal(now.year, 2000, "unset time counts from 2000-01-01");
#endif
}

static void *suite_setup(void)
{
	implab_clock_init();
	source_at_first_start = implab_clock_source();
	return NULL;
}

/* Seconds since 1970 UTC. */
static int64_t utc(int y, int mo, int d, int h, int mi, int sec)
{
	struct tm tm = {.tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = sec};

	return timeutil_timegm64(&tm);
}

/* Set the clock to a UTC moment and check the local time read back. */
static void expect_local(int64_t at, int h, int mi, int sec, int offset)
{
	struct implab_datetime now;

	zassert_ok(implab_clock_set_utc(at, IMPLAB_CLOCK_SNTP));
	zassert_ok(implab_clock_get(&now));
	zassert_true(now.zoned);
	zassert_true(now.hour == h && now.minute == mi && now.second == sec && now.utc_offset == offset,
		     "got %02u:%02u:%02u %+d, expected %02d:%02d:%02d %+d", now.hour, now.minute, now.second,
		     now.utc_offset, h, mi, sec, offset);
}

ZTEST(implab_clock, test_zone_eu)
{
	zassert_ok(implab_clock_set_zone(60, IMPLAB_DST_EU));
	/* 2026: summer time from 29 March 01:00 UTC to 25 October 01:00 UTC. */
	expect_local(utc(2026, 3, 29, 0, 59, 59), 1, 59, 59, 60);
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_SNTP);
	expect_local(utc(2026, 3, 29, 1, 0, 0), 3, 0, 0, 120);
	expect_local(utc(2026, 10, 25, 0, 59, 59), 2, 59, 59, 120);
	expect_local(utc(2026, 10, 25, 1, 0, 0), 2, 0, 0, 60);
	expect_local(utc(2026, 11, 23, 15, 0, 0), 16, 0, 0, 60);
}

/* A UTC moment from the user (the page: the browser's clock): source user; a source other than the two refused. */
ZTEST(implab_clock, test_set_utc_source)
{
	zassert_ok(implab_clock_set_zone(0, IMPLAB_DST_NONE));
	zassert_ok(implab_clock_set_utc(utc(2026, 12, 8, 15, 4, 5), IMPLAB_CLOCK_USER));
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_USER);
	zassert_equal(implab_clock_set_utc(utc(2026, 12, 8, 16, 0, 0), IMPLAB_CLOCK_RTC), -EINVAL);
	zassert_equal(implab_clock_set_utc(utc(2026, 12, 8, 16, 0, 0), IMPLAB_CLOCK_UNSET), -EINVAL);
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_USER, "nothing changed");
	zassert_true(implab_clock_utc() - utc(2026, 12, 8, 15, 4, 5) < 5, "nothing changed");
	zassert_equal(implab_clock_set_utc(0, IMPLAB_CLOCK_USER), -EINVAL, "1970: before the supported years");
}

ZTEST(implab_clock, test_zone_us)
{
	/* US Eastern, 2026: from 8 March 02:00 EST (07:00 UTC) to 1 November 02:00 EDT (06:00 UTC). */
	zassert_ok(implab_clock_set_zone(-300, IMPLAB_DST_US));
	expect_local(utc(2026, 3, 8, 6, 59, 59), 1, 59, 59, -300);
	expect_local(utc(2026, 3, 8, 7, 0, 0), 3, 0, 0, -240);
	expect_local(utc(2026, 11, 1, 5, 59, 59), 1, 59, 59, -240);
	expect_local(utc(2026, 11, 1, 6, 0, 0), 1, 0, 0, -300);
}

ZTEST(implab_clock, test_set_local_time)
{
	zassert_ok(implab_clock_set_zone(60, IMPLAB_DST_EU));
	struct implab_datetime winter = dt(2026, 11, 23, 16, 0, 0);
	struct implab_datetime summer = dt(2026, 7, 1, 12, 0, 0);
	struct implab_datetime repeated = dt(2026, 10, 25, 2, 30, 0);

	zassert_ok(implab_clock_set(&winter));
	zassert_equal(implab_clock_utc(), utc(2026, 11, 23, 15, 0, 0));
	zassert_ok(implab_clock_set(&summer));
	zassert_equal(implab_clock_utc(), utc(2026, 7, 1, 10, 0, 0));
	zassert_ok(implab_clock_set(&repeated));
	zassert_equal(implab_clock_utc(), utc(2026, 10, 25, 0, 30, 0), "the repeated hour: summer time first");

	/* Nepal, +05:45, no daylight saving time. */
	zassert_ok(implab_clock_set_zone(345, IMPLAB_DST_NONE));
	zassert_ok(implab_clock_set(&summer));
	zassert_equal(implab_clock_utc(), utc(2026, 7, 1, 6, 15, 0));
}

ZTEST(implab_clock, test_zone_values)
{
	zassert_true(implab_clock_offset_is_valid(-720));
	zassert_true(implab_clock_offset_is_valid(840));
	zassert_true(implab_clock_offset_is_valid(345));
	zassert_false(implab_clock_offset_is_valid(855));
	zassert_false(implab_clock_offset_is_valid(-735));
	zassert_false(implab_clock_offset_is_valid(50), "steps of 15 minutes");
	zassert_equal(implab_clock_set_zone(50, IMPLAB_DST_NONE), -EINVAL);
	zassert_equal(implab_clock_set_zone(0, (enum implab_dst)3), -EINVAL);
}

ZTEST(implab_clock, test_datetime_seconds)
{
	struct implab_datetime a = {2026, 11, 25, 10, 5, 0, true, 60};  /* 09:05 UTC */
	struct implab_datetime b = {2026, 11, 25, 10, 12, 30, true, 60};
	struct implab_datetime summer = {2026, 7, 1, 2, 0, 0, true, 120}; /* 00:00 UTC */
	struct implab_datetime plain = {2026, 7, 1, 0, 0, 0, false, 0};

	zassert_equal(implab_datetime_seconds(&b) - implab_datetime_seconds(&a), 450, "7 min 30 s");
	zassert_equal(implab_datetime_seconds(&summer), implab_datetime_seconds(&plain), "the offset is taken away");
	zassert_equal(implab_datetime_seconds(&(struct implab_datetime){1970, 1, 1, 0, 0, 1, false, 0}), 1);

	/* And back: the same date and time, also over a leap day and a year end. */
	struct implab_datetime back;
	const struct implab_datetime tries[] = {
		{2026, 11, 25, 10, 12, 30}, {2028, 2, 29, 23, 59, 59}, {2026, 12, 31, 0, 0, 0}, {2000, 1, 1, 0, 0, 0}};

	for (size_t i = 0; i < ARRAY_SIZE(tries); i++) {
		implab_datetime_from_seconds(implab_datetime_seconds(&tries[i]), &back);
		zassert_true(back.year == tries[i].year && back.month == tries[i].month && back.day == tries[i].day &&
			     back.hour == tries[i].hour && back.minute == tries[i].minute && back.second == tries[i].second,
			     "%u-%u-%u", back.year, back.month, back.day);
	}
}

ZTEST(implab_clock, test_time_at_also_when_unset)
{
	struct implab_datetime at;
	bool uncertain;
	struct implab_datetime set = dt(2026, 11, 24, 10, 0, 0);

	/* Set: like implab_clock_at_uptime(), with the offset. */
	zassert_ok(implab_clock_set_zone(60, IMPLAB_DST_EU));
	zassert_ok(implab_clock_set(&set));
	zassert_ok(implab_clock_time_at(k_uptime_get() - 5000, &at, &uncertain));
	zassert_false(uncertain);
	zassert_true(at.zoned && at.utc_offset == 60);
	zassert_true(at.hour == 9 && at.minute == 59 && at.second == 55, "%02u:%02u:%02u", at.hour, at.minute,
		     at.second);

	/* Not set (as after a start without RTC): counted from 2000-01-01, uncertain, no offset. */
	zassert_ok(implab_clock_init());
#if !HAS_RTC
	zassert_ok(implab_clock_time_at(k_uptime_get(), &at, &uncertain));
	zassert_true(uncertain);
	zassert_false(at.zoned);
	zassert_equal(at.year, 2000);
#else
	/* With an RTC (the emulated one on native_sim) the time is restored: set, not uncertain. */
	zassert_ok(implab_clock_time_at(k_uptime_get(), &at, &uncertain));
	zassert_false(uncertain);
#endif
}

/* Every test starts with UTC+0 without daylight saving time. */
static void after(void *f)
{
	ARG_UNUSED(f);
	implab_clock_set_zone(0, IMPLAB_DST_NONE);
}

ZTEST_SUITE(implab_clock, NULL, suite_setup, NULL, after, NULL);
