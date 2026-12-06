/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Models of sensors (see include/implab/sensors.h): what each kind measures, with its decimals and the range
 * of valid values. A new kind of sensor with the usual Zephyr channels is one more table here.
 */

#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/sensors.h>

/* AHT10 (datasheet): -40 to 85 °C, 0 to 100 %RH. */
static const struct implab_sensor_quantity aht10[] = {
	{.name = "temperature", .channel = SENSOR_CHAN_AMBIENT_TEMP, .decimals = 2, .min = -4000, .max = 8500},
	{.name = "relative_humidity", .channel = SENSOR_CHAN_HUMIDITY, .decimals = 1, .min = 0, .max = 1000},
};

const struct implab_sensor_model implab_sensor_aht10 = {
	.name = "AHT10",
	.quantities = aht10,
	.count = ARRAY_SIZE(aht10),
};

static int uptime(int32_t *value)
{
	*value = (int32_t)MIN(k_uptime_get() / 1000, INT32_MAX);
	return IMPLAB_SENSOR_OK;
}

/* The die sensor of the chip: well outside what it can be while it runs means a damaged reading. */
static const struct implab_sensor_quantity sys[] = {
	{.name = "mcu_temperature", .channel = SENSOR_CHAN_DIE_TEMP, .decimals = 1, .min = -400, .max = 1250},
	{.name = "uptime", .read = uptime, .decimals = 0, .min = 0, .max = INT32_MAX},
};

const struct implab_sensor_model implab_sensor_sys = {
	.name = NULL,
	.quantities = sys,
	.count = ARRAY_SIZE(sys),
};
