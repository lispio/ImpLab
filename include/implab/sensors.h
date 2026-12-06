/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sensors as quantities: the common case "a Zephyr sensor channel gives one quantity", for the nodes and the
 * nexus. Sources that do not fit (pulse counters, durations, sequences) are plain functions, either as a
 * quantity of a model (read below) or outside this module.
 *
 *   quantity  its name ("temperature"), where the value comes from (a channel of the sensor, or a function),
 *             its decimals and the range of valid values (scaled integers, include/implab/value.h)
 *   model     a kind of sensor ("AHT10") and its quantities: written once, used by every device
 *   sensor    one sensor in a device: the device from the devicetree, where it is ("i2c0-38") and its model
 *
 * The list of quantities sent to the nexus (include/implab/imptalk_ble.h) is built from the sensors, in their
 * order: "i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0".
 * It must come from the build configuration, never from which sensors answered: a changed list means joining
 * the nexus again.
 */

#ifndef IMPLAB_SENSORS_H_
#define IMPLAB_SENSORS_H_

#include <stddef.h>
#include <stdint.h>

#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>

#include <implab/errors.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Errors of a sensor: Imp Lab error codes (include/implab/errors.h), sent to the nexus as they are. */
enum implab_sensor_error {
	IMPLAB_SENSOR_OK = IMPLAB_ERROR_NONE,
	IMPLAB_SENSOR_ERROR_NO_SENSOR = IMPLAB_ERROR_NO_SENSOR,       /**< E1101: did not start (missing, wiring) */
	IMPLAB_SENSOR_ERROR_READ = IMPLAB_ERROR_SENSOR_READ,          /**< E1201: stopped answering, damaged data */
	IMPLAB_SENSOR_ERROR_OUT_OF_RANGE = IMPLAB_ERROR_OUT_OF_RANGE, /**< E1202: outside what it can measure */
};

/** Most quantities of one model. */
#define IMPLAB_SENSOR_MAX_QUANTITIES 5

struct implab_sensor_quantity {
	const char *name;            /**< "temperature" (include/implab/record.h names) */
	enum sensor_channel channel; /**< where the value comes from, when read is NULL */
	/** Instead of a channel (uptime, later a battery or a counter): 0 or an enum implab_sensor_error. */
	int (*read)(int32_t *value);
	uint8_t decimals;
	int32_t min; /**< the lowest valid value, scaled */
	int32_t max; /**< the highest valid value, scaled */
};

struct implab_sensor_model {
	const char *name; /**< "AHT10"; NULL when there is none to tell (sys) */
	const struct implab_sensor_quantity *quantities;
	uint8_t count; /**< 1..IMPLAB_SENSOR_MAX_QUANTITIES */
};

struct implab_sensor {
	const struct device *dev; /**< NULL if the model has only quantities with a read function */
	const char *id;           /**< where it is: "i2c0-38", "sys" */
	const struct implab_sensor_model *model;
	uint16_t logged; /**< internal: 0 = not read yet, else the last logged code + 1 (codes up to 9999) */
};

/** Temperature (2 decimals, -40.00 to 85.00 °C) and relative humidity (1 decimal, 0.0 to 100.0 %). */
extern const struct implab_sensor_model implab_sensor_aht10;

/** The device itself: mcu_temperature (the die sensor, 1 decimal) and uptime (seconds, a function). */
extern const struct implab_sensor_model implab_sensor_sys;

/**
 * Read every quantity of @p s into @p values (model->count of them, in the model's order). The first read
 * and every change between working and an error (or between errors) is logged, with the values.
 *
 * @return 0 or an enum implab_sensor_error; on an error @p values are not valid.
 */
int implab_sensor_read(struct implab_sensor *s, int32_t *values);

/**
 * The list of quantities of @p count sensors into @p buf (NUL-terminated).
 *
 * @return its length, or -ENOSPC if @p size is too small, -EINVAL for an invalid sensor.
 */
int implab_sensors_list(const struct implab_sensor *sensors, size_t count, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_SENSORS_H_ */
