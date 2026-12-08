/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Scaled integer values (doc/architecture.en.md, "Value representation").
 *
 * Readings are stored and sent as integers with a per-quantity number of decimals,
 * e.g. 24.81 °C with 2 decimals is 2481, specific gravity 1.0480 with 4 decimals is 10480.
 */

#ifndef IMPLAB_VALUE_H_
#define IMPLAB_VALUE_H_

#include <stddef.h>
#include <stdint.h>
#include <zephyr/drivers/sensor.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Highest supported number of decimals (struct sensor_value has micro precision). */
#define IMPLAB_VALUE_MAX_DECIMALS 6

/**
 * @brief Convert a sensor value to a scaled integer.
 *
 * The result is rounded to the nearest integer, halves away from zero.
 *
 * @param val      Sensor value (val1 integer part, val2 millionths; both with the same sign).
 * @param decimals Number of decimals of the result, 0..IMPLAB_VALUE_MAX_DECIMALS.
 * @param out      Result.
 *
 * @retval 0       Success.
 * @retval -EINVAL Invalid arguments or decimals out of range.
 * @retval -ERANGE Result does not fit in int32_t.
 */
int implab_value_from_sensor(const struct sensor_value *val, uint8_t decimals, int32_t *out);

/**
 * @brief Write a scaled integer as text with its decimals, e.g. 2481 with 2 decimals is "24.81",
 * -5 with 1 decimal is "-0.5".
 *
 * @return Length of the text, or a negative value if it does not fit (the text is cut).
 */
int implab_value_format(int32_t value, uint8_t decimals, char *buf, size_t size);

/**
 * @brief Read a number typed by the user ("25", "25.5", "-0.25") as a scaled integer with @p decimals
 * ("25.5" with 1 decimal is 255). Fewer decimals than @p decimals are fine; more are refused (no rounding
 * of what the user typed).
 *
 * @retval 0       Success.
 * @retval -EINVAL Not a number, or more decimals than @p decimals.
 * @retval -ERANGE Does not fit in int32_t.
 */
int implab_value_parse(const char *text, uint8_t decimals, int32_t *out);

/**
 * @brief Write a number of seconds (e.g. the quantity "uptime") as days, hours, minutes and seconds:
 * "3d 04:12:09", or "04:12:09" below one day. Negative values count as 0.
 *
 * @return Length of the text, or a negative value if it does not fit (the text is cut).
 */
int implab_value_format_duration(int32_t seconds, char *buf, size_t size);

/*
 * How a quantity is shown, from its name in the node's list ("temperature", "relative_humidity"): the same on the
 * screen and on the local page. Units come from the name for now.
 */

/** The unit with a space before it, to put right after the value (" °C", " %RH"); "" when none is known. */
const char *implab_quantity_unit(const char *quantity);

/** A readable name ("relative_humidity" is "Humidity", "dew_point" is "Dew point"). */
void implab_quantity_name(const char *quantity, char *buf, size_t size);

/** @return false for a quantity with no chart (the uptime: a counter, not a measurement). */
bool implab_quantity_has_chart(const char *quantity);

/** A short name for a tile ("Temp", "Hum", "MCU", "Up"; else its first 4 letters). */
void implab_quantity_short(const char *quantity, char *buf, size_t size);

/**
 * A value of the quantity as text (implab_value_format()); "uptime" with 0 decimals as a duration with "ALM", at the
 * last message: the node's uptime when it sent it, not counted on between messages ("3d 04:12:09 ALM").
 *
 * @return Length of the text, or a negative value if it does not fit (the text is cut).
 */
int implab_quantity_format(const char *quantity, int32_t value, uint8_t decimals, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_VALUE_H_ */
