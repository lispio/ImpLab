/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Device clock, see include/implab/clock.h.
 *
 * The time is kept in the Zephyr real-time clock (SYS_CLOCK_REALTIME) as seconds since 1970 UTC and
 * turned into local time with the time zone when it is read. The optional RTC (alias "rtc") holds UTC
 * across power loss.
 */

/* gmtime_r() is POSIX; make it visible with the strict C standard used by the build. */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/rtc.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/clock.h>
#include <zephyr/sys/timeutil.h>

#include <implab/clock.h>

LOG_MODULE_REGISTER(implab_clock, LOG_LEVEL_INF);

#if DT_HAS_ALIAS(rtc)
#define HAS_RTC 1
static const struct device *const rtc_dev = DEVICE_DT_GET(DT_ALIAS(rtc));
#else
#define HAS_RTC 0
#endif

/* 2000-01-01 00:00:00: shown while the time is not set. */
#define UNSET_EPOCH 946684800LL

static enum implab_clock_source source = IMPLAB_CLOCK_UNSET;
static int zone_offset = CONFIG_IMPLAB_CLOCK_UTC_OFFSET;
static enum implab_dst zone_dst = (enum implab_dst)CONFIG_IMPLAB_CLOCK_DST;

static bool is_leap(uint16_t year)
{
	return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

uint8_t implab_days_in_month(uint16_t year, uint8_t month)
{
	static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

	if (month < 1 || month > 12) {
		return 0;
	}
	return (month == 2 && is_leap(year)) ? 29 : days[month - 1];
}

bool implab_datetime_is_valid(const struct implab_datetime *dt)
{
	if (dt == NULL || dt->year < IMPLAB_CLOCK_YEAR_MIN || dt->year > IMPLAB_CLOCK_YEAR_MAX) {
		return false;
	}
	if (dt->day < 1 || dt->day > implab_days_in_month(dt->year, dt->month)) {
		return false;
	}
	if (dt->zoned && !implab_clock_offset_is_valid(dt->utc_offset)) {
		return false;
	}
	return dt->hour < 24 && dt->minute < 60 && dt->second < 60;
}

int implab_datetime_format(const struct implab_datetime *dt, char *buf, size_t size)
{
	int len;

	if (!implab_datetime_is_valid(dt)) {
		return -EINVAL;
	}
	len = snprintf(buf, size, "%04u-%02u-%02uT%02u:%02u:%02u", dt->year, dt->month, dt->day, dt->hour,
		       dt->minute, dt->second);
	if (len >= 0 && dt->zoned) {
		int off = dt->utc_offset < 0 ? -dt->utc_offset : dt->utc_offset;

		len += snprintf(&buf[len], size > (size_t)len ? size - len : 0, "%c%02d:%02d",
				dt->utc_offset < 0 ? '-' : '+', off / 60, off % 60);
	}
	return len < 0 || (size_t)len >= size ? -ENOSPC : len;
}

static bool digits(const char *s, int n, int *out)
{
	int v = 0;

	for (int i = 0; i < n; i++) {
		if (s[i] < '0' || s[i] > '9') {
			return false;
		}
		v = v * 10 + (s[i] - '0');
	}
	*out = v;
	return true;
}

bool implab_datetime_parse(const char *s, size_t len, struct implab_datetime *dt)
{
	int y, mo, d, h, mi, se, oh = 0, om = 0;

	if ((len != 19 && len != 25) || s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' ||
	    s[16] != ':' || !digits(&s[0], 4, &y) || !digits(&s[5], 2, &mo) || !digits(&s[8], 2, &d) ||
	    !digits(&s[11], 2, &h) || !digits(&s[14], 2, &mi) || !digits(&s[17], 2, &se)) {
		return false;
	}
	*dt = (struct implab_datetime){y, mo, d, h, mi, se};
	if (len == 25) {
		if ((s[19] != '+' && s[19] != '-') || s[22] != ':' || !digits(&s[20], 2, &oh) ||
		    !digits(&s[23], 2, &om) || om >= 60) {
			return false;
		}
		dt->zoned = true;
		dt->utc_offset = (s[19] == '-' ? -1 : 1) * (oh * 60 + om);
	}
	return implab_datetime_is_valid(dt);
}

bool implab_clock_offset_is_valid(int offset_min)
{
	return offset_min >= IMPLAB_CLOCK_OFFSET_MIN && offset_min <= IMPLAB_CLOCK_OFFSET_MAX &&
	       offset_min % 15 == 0;
}

/* Seconds since 1970 UTC at 00:00 of a day. */
static int64_t day_start(int year, int month, int day)
{
	struct tm tm = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day};

	return timeutil_timegm64(&tm);
}

int64_t implab_datetime_seconds(const struct implab_datetime *dt)
{
	int64_t s = day_start(dt->year, dt->month, dt->day) + dt->hour * 3600 + dt->minute * 60 + dt->second;

	return dt->zoned ? s - (int64_t)dt->utc_offset * 60 : s;
}

void implab_datetime_from_seconds(int64_t seconds, struct implab_datetime *dt)
{
	/* Days since 1970-01-01 to the civil date (H. Hinnant's algorithm, any year of the range). */
	int64_t days = seconds >= 0 ? seconds / 86400 : (seconds - 86399) / 86400;
	int64_t rest = seconds - days * 86400;
	int64_t z = days + 719468;
	int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	int64_t doe = z - era * 146097;
	int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	int64_t mp = (5 * doy + 2) / 153;
	int64_t month = mp < 10 ? mp + 3 : mp - 9;

	*dt = (struct implab_datetime){
		.year = (uint16_t)(yoe + era * 400 + (month <= 2)),
		.month = (uint8_t)month,
		.day = (uint8_t)(doy - (153 * mp + 2) / 5 + 1),
		.hour = (uint8_t)(rest / 3600),
		.minute = (uint8_t)(rest % 3600 / 60),
		.second = (uint8_t)(rest % 60),
	};
}

/* Day of the month of a Sunday: the n-th (1..) or, for n = 0, the last one. */
static int sunday(int year, int month, int n)
{
	if (n == 0) {
		int last = implab_days_in_month(year, month);
		/* 1970-01-01 was a Thursday: (days + 4) % 7 is the weekday, 0 = Sunday. */
		int wday = (int)((day_start(year, month, last) / 86400 + 4) % 7);

		return last - wday;
	}
	int wday1 = (int)((day_start(year, month, 1) / 86400 + 4) % 7);

	return 1 + (7 - wday1) % 7 + 7 * (n - 1);
}

static bool in_dst(int64_t utc, int std_offset, enum implab_dst rule)
{
	time_t t = utc;
	struct tm tm;
	int64_t start;
	int64_t end;

	gmtime_r(&t, &tm);
	int year = tm.tm_year + 1900;

	switch (rule) {
	case IMPLAB_DST_EU:
		start = day_start(year, 3, sunday(year, 3, 0)) + 3600;
		end = day_start(year, 10, sunday(year, 10, 0)) + 3600;
		break;
	case IMPLAB_DST_US:
		/* 02:00 local standard time, and 02:00 local daylight saving time. */
		start = day_start(year, 3, sunday(year, 3, 2)) + 2 * 3600 - std_offset * 60;
		end = day_start(year, 11, sunday(year, 11, 1)) + 2 * 3600 - (std_offset + 60) * 60;
		break;
	default:
		return false;
	}
	return utc >= start && utc < end;
}

int implab_clock_set_zone(int offset_min, enum implab_dst dst)
{
	if (!implab_clock_offset_is_valid(offset_min) || dst > IMPLAB_DST_US) {
		return -EINVAL;
	}
	zone_offset = offset_min;
	zone_dst = dst;
	return 0;
}

void implab_clock_zone(int *offset_min, enum implab_dst *dst)
{
	*offset_min = zone_offset;
	*dst = zone_dst;
}

int implab_clock_offset_at(int64_t utc_seconds)
{
	return zone_offset + (in_dst(utc_seconds, zone_offset, zone_dst) ? 60 : 0);
}

static void to_tm(const struct implab_datetime *dt, struct tm *tm)
{
	memset(tm, 0, sizeof(*tm));
	tm->tm_year = dt->year - 1900;
	tm->tm_mon = dt->month - 1;
	tm->tm_mday = dt->day;
	tm->tm_hour = dt->hour;
	tm->tm_min = dt->minute;
	tm->tm_sec = dt->second;
}

static void from_tm(const struct tm *tm, struct implab_datetime *dt)
{
	*dt = (struct implab_datetime){0};
	dt->year = tm->tm_year + 1900;
	dt->month = tm->tm_mon + 1;
	dt->day = tm->tm_mday;
	dt->hour = tm->tm_hour;
	dt->minute = tm->tm_min;
	dt->second = tm->tm_sec;
}

static int set_system_time(int64_t seconds)
{
	struct timespec ts = {.tv_sec = seconds, .tv_nsec = 0};

	return sys_clock_settime(SYS_CLOCK_REALTIME, &ts);
}

#if HAS_RTC
static int rtc_store(int64_t seconds);
#endif

/* Local date and time with its offset at a moment in UTC. */
static void local_at(int64_t utc, struct implab_datetime *dt)
{
	int offset = implab_clock_offset_at(utc);
	time_t t = (time_t)(utc + offset * 60);
	struct tm tm;

	gmtime_r(&t, &tm);
	from_tm(&tm, dt);
	dt->zoned = true;
	dt->utc_offset = offset;
}

/* Set the clock to a UTC time and keep it in the RTC. */
static int set_utc(int64_t seconds, enum implab_clock_source new_source)
{
	int ret = set_system_time(seconds);

	if (ret != 0) {
		return ret;
	}
	source = new_source;
#if HAS_RTC
	if (device_is_ready(rtc_dev)) {
		ret = rtc_store(seconds);
		if (ret != 0) {
			/* The system clock is set; only the backup across power loss failed. */
			LOG_WRN("storing the time in the RTC failed (%d)", ret);
		}
	}
#endif
	return 0;
}

#if HAS_RTC
static int rtc_store(int64_t seconds)
{
	time_t t = seconds;
	struct tm tm;

	/* gmtime_r also fills in the weekday and day of the year, which RTC drivers may check. */
	gmtime_r(&t, &tm);

	/* Copy field by field: struct rtc_time has an extra member (tm_nsec), so a cast would read past tm. */
	struct rtc_time rt = {
		.tm_sec = tm.tm_sec,
		.tm_min = tm.tm_min,
		.tm_hour = tm.tm_hour,
		.tm_mday = tm.tm_mday,
		.tm_mon = tm.tm_mon,
		.tm_year = tm.tm_year,
		.tm_wday = tm.tm_wday,
		.tm_yday = tm.tm_yday,
		.tm_isdst = -1,
		.tm_nsec = 0,
	};

	return rtc_set_time(rtc_dev, &rt);
}

static int rtc_restore(void)
{
	struct rtc_time rt;
	struct implab_datetime dt = {0};
	struct tm tm;
	int ret = rtc_get_time(rtc_dev, &rt);

	if (ret != 0) {
		/* -ENODATA: the RTC was never set (e.g. new battery). */
		return ret;
	}
	/* Field by field: struct tm and struct rtc_time differ in size between C libraries. */
	dt.year = rt.tm_year + 1900;
	dt.month = rt.tm_mon + 1;
	dt.day = rt.tm_mday;
	dt.hour = rt.tm_hour;
	dt.minute = rt.tm_min;
	dt.second = rt.tm_sec;
	if (!implab_datetime_is_valid(&dt)) {
		return -ERANGE;
	}
	to_tm(&dt, &tm);
	return set_system_time(timeutil_timegm64(&tm));
}
#endif

int implab_clock_init(void)
{
	source = IMPLAB_CLOCK_UNSET;
	(void)set_system_time(UNSET_EPOCH);

#if HAS_RTC
	if (!device_is_ready(rtc_dev)) {
		LOG_WRN("RTC not ready: the time is lost on power loss");
		return 0;
	}
	int ret = rtc_restore();

	if (ret == 0) {
		source = IMPLAB_CLOCK_RTC;
		LOG_INF("time restored from the RTC");
	} else {
		LOG_INF("RTC holds no valid time (%d): set the time", ret);
	}
#else
	LOG_INF("no RTC: the time is lost on power loss");
#endif
	return 0;
}

int implab_clock_set(const struct implab_datetime *dt)
{
	struct tm tm;
	struct implab_datetime local;

	if (dt == NULL) {
		return -EINVAL;
	}
	local = *dt;
	local.zoned = false;
	if (!implab_datetime_is_valid(&local)) {
		return -EINVAL;
	}
	to_tm(&local, &tm);

	/* The local time minus its offset; daylight saving time first, so the repeated hour is the first. */
	int64_t seconds = timeutil_timegm64(&tm);
	int64_t utc = seconds - (int64_t)(zone_offset + 60) * 60;

	if (zone_dst == IMPLAB_DST_NONE || implab_clock_offset_at(utc) != zone_offset + 60) {
		utc = seconds - (int64_t)zone_offset * 60;
	}
	return set_utc(utc, IMPLAB_CLOCK_USER);
}

int implab_clock_set_utc(int64_t utc_seconds, enum implab_clock_source source)
{
	time_t t = utc_seconds;
	struct tm tm;
	struct implab_datetime check;

	if (source != IMPLAB_CLOCK_SNTP && source != IMPLAB_CLOCK_USER) {
		return -EINVAL;
	}
	gmtime_r(&t, &tm);
	from_tm(&tm, &check);
	if (!implab_datetime_is_valid(&check)) {
		return -EINVAL;
	}
	return set_utc(utc_seconds, source);
}

int64_t implab_clock_utc(void)
{
	struct timespec ts;

	if (sys_clock_gettime(SYS_CLOCK_REALTIME, &ts) != 0) {
		return 0;
	}
	return ts.tv_sec;
}

int implab_clock_get(struct implab_datetime *dt)
{
	struct timespec ts;
	struct tm tm;
	int ret = sys_clock_gettime(SYS_CLOCK_REALTIME, &ts);

	if (ret != 0) {
		return ret;
	}
	if (source != IMPLAB_CLOCK_UNSET) {
		local_at(ts.tv_sec, dt);
		return 0;
	}
	time_t t = ts.tv_sec;

	gmtime_r(&t, &tm);
	from_tm(&tm, dt);
	return 0;
}

bool implab_clock_at_uptime(int64_t uptime_ms, struct implab_datetime *dt, uint16_t *ms)
{
	struct timespec ts;

	if (source == IMPLAB_CLOCK_UNSET || sys_clock_gettime(SYS_CLOCK_REALTIME, &ts) != 0) {
		return false;
	}
	/* The real time now, moved back by the time that passed since that moment. */
	int64_t real_ms = (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000 - (k_uptime_get() - uptime_ms);

	local_at(real_ms / 1000, dt);
	if (ms != NULL) {
		*ms = (uint16_t)(real_ms % 1000);
	}
	return true;
}

int implab_clock_time_at(int64_t uptime_ms, struct implab_datetime *dt, bool *uncertain)
{
	struct timespec ts;
	struct tm tm;

	*uncertain = source == IMPLAB_CLOCK_UNSET;
	if (!*uncertain) {
		return implab_clock_at_uptime(uptime_ms, dt, NULL) ? 0 : -EIO;
	}
	if (sys_clock_gettime(SYS_CLOCK_REALTIME, &ts) != 0) {
		return -EIO;
	}
	time_t t = (time_t)(ts.tv_sec - (k_uptime_get() - uptime_ms) / 1000);

	gmtime_r(&t, &tm);
	from_tm(&tm, dt);
	return 0;
}

enum implab_clock_source implab_clock_source(void)
{
	return source;
}

bool implab_clock_is_set(void)
{
	return source != IMPLAB_CLOCK_UNSET;
}
