/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Device clock (doc/devices.en.md, "User interface"): date and time set by the user or from SNTP, kept by
 * an optional RTC.
 *
 * The clock counts UTC. It is read as local time with its offset from UTC (time zone: offset plus a
 * daylight saving rule, set with implab_clock_set_zone()), so the screen and the files on the card show
 * the same local time, and the offset makes every time unambiguous, also in the hour that repeats when
 * daylight saving time ends: 2026-10-25T02:30:00+02:00, then 2026-10-25T02:30:00+01:00.
 *
 * Without an RTC the time is lost on power loss and the clock reports IMPLAB_CLOCK_UNSET after start, so
 * readings can be marked as having an uncertain time (no offset then).
 */

#ifndef IMPLAB_CLOCK_H_
#define IMPLAB_CLOCK_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Supported years (RTC chips such as the DS3231 keep a two-digit year). */
#define IMPLAB_CLOCK_YEAR_MIN 2000
#define IMPLAB_CLOCK_YEAR_MAX 2099

/** Where the current time comes from. */
enum implab_clock_source {
	IMPLAB_CLOCK_UNSET, /**< not set since start: the time is uncertain */
	IMPLAB_CLOCK_USER,  /**< set by the user */
	IMPLAB_CLOCK_RTC,   /**< restored from the RTC at start */
	IMPLAB_CLOCK_SNTP,  /**< from a time server (SNTP) */
};

/** Daylight saving time rule of the time zone. */
enum implab_dst {
	IMPLAB_DST_NONE,
	IMPLAB_DST_EU, /**< +1 h from 01:00 UTC on the last Sunday of March to the last Sunday of October */
	IMPLAB_DST_US, /**< +1 h from 02:00 local on the 2nd Sunday of March to the 1st Sunday of November */
};

/** Range of the offset from UTC in minutes (steps of 15 minutes). */
#define IMPLAB_CLOCK_OFFSET_MIN (-12 * 60)
#define IMPLAB_CLOCK_OFFSET_MAX (14 * 60)

/** Calendar date and time. */
struct implab_datetime {
	uint16_t year;  /**< IMPLAB_CLOCK_YEAR_MIN..IMPLAB_CLOCK_YEAR_MAX */
	uint8_t month;  /**< 1..12 */
	uint8_t day;    /**< 1..28/29/30/31 */
	uint8_t hour;   /**< 0..23 */
	uint8_t minute; /**< 0..59 */
	uint8_t second; /**< 0..59 */
	bool zoned;         /**< local time with a known offset (false: no offset, e.g. the time is not set) */
	int16_t utc_offset; /**< minutes, local = UTC + utc_offset (with daylight saving time), if zoned */
};

/** @return true if @p dt is a valid calendar date and time in the supported range. */
bool implab_datetime_is_valid(const struct implab_datetime *dt);

/** Longest text of implab_datetime_format() without the NUL: "2026-11-23T16:00:00+01:00". */
#define IMPLAB_DATETIME_TEXT_MAX 25

/**
 * ISO 8601 text: "YYYY-MM-DDTHH:MM:SS" and, for a zoned time, its offset "+HH:MM" / "-HH:MM".
 * @return length, or -EINVAL / -ENOSPC.
 */
int implab_datetime_format(const struct implab_datetime *dt, char *buf, size_t size);

/**
 * Seconds since 1970 UTC of @p dt: its offset is taken away when it is zoned; a time without an offset is
 * counted as if it were UTC. For durations between two times of the files (history on the screen).
 */
int64_t implab_datetime_seconds(const struct implab_datetime *dt);

/** The date and time of @p seconds since 1970, without an offset (the inverse of implab_datetime_seconds()). */
void implab_datetime_from_seconds(int64_t seconds, struct implab_datetime *dt);

/** Read the text of implab_datetime_format() (exactly @p len characters, with or without the offset). */
bool implab_datetime_parse(const char *s, size_t len, struct implab_datetime *dt);

/** @return number of days in @p month (1..12) of @p year, or 0 if the month is invalid. */
uint8_t implab_days_in_month(uint16_t year, uint8_t month);

/**
 * Start the clock: if the board has an RTC (devicetree alias "rtc") holding a valid time, restore it
 * (source IMPLAB_CLOCK_RTC); otherwise the clock stays IMPLAB_CLOCK_UNSET.
 *
 * @retval 0 always; a missing or empty RTC is not an error.
 */
int implab_clock_init(void);

/** @return true for an offset in range and in steps of 15 minutes. */
bool implab_clock_offset_is_valid(int offset_min);

/** Set the time zone: offset from UTC in minutes (without daylight saving time) and the DST rule. */
int implab_clock_set_zone(int offset_min, enum implab_dst dst);

/** The time zone set with implab_clock_set_zone(). */
void implab_clock_zone(int *offset_min, enum implab_dst *dst);

/**
 * Offset from UTC in minutes at a moment (seconds since 1970 UTC), with daylight saving time.
 */
int implab_clock_offset_at(int64_t utc_seconds);

/**
 * Set the date and time from the LOCAL time the user entered (source IMPLAB_CLOCK_USER) and store it in
 * the RTC if there is one. In the hour that repeats when daylight saving time ends, the first one
 * (daylight saving time) is taken.
 *
 * @retval 0       Success.
 * @retval -EINVAL Invalid date or time; nothing changes.
 * @retval <0      Setting the system clock failed.
 */
int implab_clock_set(const struct implab_datetime *dt);

/**
 * Set the time in UTC (seconds since 1970) and store it in the RTC if there is one: from SNTP
 * (@p source IMPLAB_CLOCK_SNTP), or the clock of the user's browser (IMPLAB_CLOCK_USER).
 *
 * @retval 0       Success.
 * @retval -EINVAL A moment outside the supported years, or @p source not one of the two; nothing changes.
 */
int implab_clock_set_utc(int64_t utc_seconds, enum implab_clock_source source);

/** Current time in UTC (seconds since 1970). */
int64_t implab_clock_utc(void);

/**
 * Current local date and time with its offset. When the source is IMPLAB_CLOCK_UNSET this is the time
 * since start counted from 2000-01-01 00:00:00 without an offset, so it still advances but must be
 * treated as uncertain.
 */
int implab_clock_get(struct implab_datetime *dt);

/**
 * Date and time at an earlier (or later) moment given as uptime, e.g. the time of a log message.
 *
 * @param uptime_ms Milliseconds since start (k_uptime_get()).
 * @param ms        Set to the milliseconds within the second (may be NULL).
 * @return false if the time is not set (IMPLAB_CLOCK_UNSET): use the uptime instead.
 */
bool implab_clock_at_uptime(int64_t uptime_ms, struct implab_datetime *dt, uint16_t *ms);

/**
 * Date and time at a moment given as uptime, also while the time is not set: then counted from
 * 2000-01-01 like implab_clock_get() and @p uncertain is set (flag U of the stored readings).
 * @return 0 or a negative error.
 */
int implab_clock_time_at(int64_t uptime_ms, struct implab_datetime *dt, bool *uncertain);

/** @return where the current time comes from. */
enum implab_clock_source implab_clock_source(void);

/** @return true if the time was set (user, RTC or SNTP). */
bool implab_clock_is_set(void);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_CLOCK_H_ */
