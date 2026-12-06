/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sensors as quantities (include/implab/sensors.h) with a fake sensor: values scaled, each error of a sensor
 * (missing, not answering, out of range), a quantity read by a function, and the list of quantities, which
 * must stay the same as the node's list before lib/sensors (a changed list means joining again).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/ztest.h>

#include <implab/sensors.h>

/* ---- the fake sensor: values and errors set by the test ---- */

struct fake {
	int fetch_err;
	int get_err;
	struct sensor_value temperature; /* also the die temperature */
	struct sensor_value humidity;
};

static struct fake fake;

static int fake_fetch(const struct device *dev, enum sensor_channel chan)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(chan);
	return fake.fetch_err;
}

static int fake_get(const struct device *dev, enum sensor_channel chan, struct sensor_value *val)
{
	ARG_UNUSED(dev);
	if (fake.get_err != 0) {
		return fake.get_err;
	}
	switch (chan) {
	case SENSOR_CHAN_AMBIENT_TEMP:
	case SENSOR_CHAN_DIE_TEMP:
		*val = fake.temperature;
		return 0;
	case SENSOR_CHAN_HUMIDITY:
		*val = fake.humidity;
		return 0;
	default:
		return -ENOTSUP;
	}
}

static int fake_init(const struct device *dev)
{
	ARG_UNUSED(dev);
	return 0;
}

/* A sensor that did not start: its device is not ready. */
static int missing_init(const struct device *dev)
{
	ARG_UNUSED(dev);
	return -ENODEV;
}

static DEVICE_API(sensor, fake_api) = {
	.sample_fetch = fake_fetch,
	.channel_get = fake_get,
};

DEVICE_DEFINE(fake_sensor, "fake_sensor", fake_init, NULL, NULL, NULL, POST_KERNEL,
	      CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &fake_api);
DEVICE_DEFINE(missing_sensor, "missing_sensor", missing_init, NULL, NULL, NULL, POST_KERNEL,
	      CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &fake_api);

static struct implab_sensor th = {.id = "i2c0-38", .model = &implab_sensor_aht10};

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	fake = (struct fake){
		.temperature = {.val1 = 21, .val2 = 370000},
		.humidity = {.val1 = 48, .val2 = 200000},
	};
	th.dev = DEVICE_GET(fake_sensor);
}

ZTEST(implab_sensors, test_values_scaled)
{
	int32_t v[2];

	zassert_ok(implab_sensor_read(&th, v));
	zassert_equal(v[0], 2137, "21.37 with 2 decimals: %d", v[0]);
	zassert_equal(v[1], 482, "48.2 with 1 decimal: %d", v[1]);
	/* Read again: the same state, logged only once. */
	zassert_ok(implab_sensor_read(&th, v));
}

ZTEST(implab_sensors, test_missing_sensor)
{
	int32_t v[2];

	th.dev = DEVICE_GET(missing_sensor);
	zassert_equal(implab_sensor_read(&th, v), IMPLAB_SENSOR_ERROR_NO_SENSOR);
	th.dev = NULL;
	zassert_equal(implab_sensor_read(&th, v), IMPLAB_SENSOR_ERROR_NO_SENSOR, "no device at all");
}

ZTEST(implab_sensors, test_sensor_not_answering)
{
	int32_t v[2];

	fake.fetch_err = -EIO;
	zassert_equal(implab_sensor_read(&th, v), IMPLAB_SENSOR_ERROR_READ, "measurement failed");
	fake.fetch_err = 0;
	fake.get_err = -EIO;
	zassert_equal(implab_sensor_read(&th, v), IMPLAB_SENSOR_ERROR_READ, "value not given");
	fake.get_err = 0;
	zassert_ok(implab_sensor_read(&th, v), "working again");
}

ZTEST(implab_sensors, test_out_of_range)
{
	int32_t v[2];

	fake.temperature = (struct sensor_value){.val1 = 85, .val2 = 10000};
	zassert_equal(implab_sensor_read(&th, v), IMPLAB_SENSOR_ERROR_OUT_OF_RANGE, "85.01 C");
	fake.temperature = (struct sensor_value){.val1 = 85};
	zassert_ok(implab_sensor_read(&th, v), "85.00 C is still valid");
	fake.humidity = (struct sensor_value){.val1 = -1};
	zassert_equal(implab_sensor_read(&th, v), IMPLAB_SENSOR_ERROR_OUT_OF_RANGE, "-1 %%RH");
}

ZTEST(implab_sensors, test_quantity_from_a_function)
{
	struct implab_sensor sys = {.dev = DEVICE_GET(fake_sensor), .id = "sys", .model = &implab_sensor_sys};
	int32_t v[2];

	k_sleep(K_SECONDS(2));
	zassert_ok(implab_sensor_read(&sys, v));
	zassert_equal(v[0], 214, "die temperature 21.37 with 1 decimal: %d", v[0]);
	zassert_true(v[1] >= 2, "uptime in seconds: %d", v[1]);
}

ZTEST(implab_sensors, test_list_same_as_the_node_before)
{
	const struct implab_sensor sensors[] = {
		{.dev = DEVICE_GET(fake_sensor), .id = "i2c0-38", .model = &implab_sensor_aht10},
		{.dev = DEVICE_GET(fake_sensor), .id = "sys", .model = &implab_sensor_sys},
	};
	/* app/nodes/IL-TH1 before lib/sensors: the node with an AHT10 on I2C bus 0, address 0x38. */
	static const char before_lib[] = "i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;"
					 "sys/mcu_temperature/1;sys/uptime/0";
	char list[128];

	zassert_equal(implab_sensors_list(sensors, ARRAY_SIZE(sensors), list, sizeof(list)),
		      (int)strlen(before_lib));
	zassert_str_equal(list, before_lib);
	zassert_equal(implab_sensors_list(&sensors[1], 1, list, sizeof(list)), 34);
	zassert_str_equal(list, "sys/mcu_temperature/1;sys/uptime/0", "without a sensor");
}

ZTEST(implab_sensors, test_list_does_not_fit)
{
	const struct implab_sensor sensors[] = {
		{.dev = DEVICE_GET(fake_sensor), .id = "i2c0-38", .model = &implab_sensor_aht10},
	};
	const struct implab_sensor no_model = {.id = "x"};
	char list[20];

	zassert_equal(implab_sensors_list(sensors, 1, list, sizeof(list)), -ENOSPC);
	zassert_true(strlen(list) < sizeof(list), "still a string");
	zassert_equal(implab_sensors_list(&no_model, 1, list, sizeof(list)), -EINVAL);
}

ZTEST_SUITE(implab_sensors, NULL, NULL, before, NULL, NULL);
