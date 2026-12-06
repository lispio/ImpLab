/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sensors as quantities (see include/implab/sensors.h).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/logging/log.h>

#include <implab/sensors.h>
#include <implab/value.h>

LOG_MODULE_REGISTER(implab_sensors, LOG_LEVEL_INF);

static bool valid(const struct implab_sensor *s)
{
	return s != NULL && s->id != NULL && s->model != NULL && s->model->quantities != NULL &&
	       s->model->count > 0 && s->model->count <= IMPLAB_SENSOR_MAX_QUANTITIES;
}

static int read_all(const struct implab_sensor *s, int32_t *values)
{
	const struct implab_sensor_model *m = s->model;
	bool fetched = false;

	for (uint8_t i = 0; i < m->count; i++) {
		const struct implab_sensor_quantity *q = &m->quantities[i];
		int err;

		if (q->read != NULL) {
			err = q->read(&values[i]);
		} else {
			struct sensor_value v;

			if (s->dev == NULL || !device_is_ready(s->dev)) {
				return IMPLAB_SENSOR_ERROR_NO_SENSOR;
			}
			/* One measurement for all the channels of the sensor. */
			if (!fetched && sensor_sample_fetch(s->dev) != 0) {
				return IMPLAB_SENSOR_ERROR_READ;
			}
			fetched = true;
			err = sensor_channel_get(s->dev, q->channel, &v) != 0 ||
					      implab_value_from_sensor(&v, q->decimals, &values[i]) != 0
				      ? IMPLAB_SENSOR_ERROR_READ
				      : IMPLAB_SENSOR_OK;
		}
		if (err != IMPLAB_SENSOR_OK) {
			return err;
		}
		if (values[i] < q->min || values[i] > q->max) {
			return IMPLAB_SENSOR_ERROR_OUT_OF_RANGE;
		}
	}
	return IMPLAB_SENSOR_OK;
}

/* The first state and every change: "sensor i2c0-38 (AHT10): temperature 21.37, relative_humidity 48.2". */
static void log_change(struct implab_sensor *s, int err, const int32_t *values)
{
	char text[96];
	int n;

	if (s->logged == (uint16_t)(err + 1)) {
		return;
	}
	s->logged = (uint16_t)(err + 1);
	n = snprintf(text, sizeof(text), "sensor %s%s%s%s:", s->id, s->model->name != NULL ? " (" : "",
		     s->model->name != NULL ? s->model->name : "", s->model->name != NULL ? ")" : "");
	if (err != IMPLAB_SENSOR_OK) {
		LOG_WRN("%s error " IMPLAB_CODE_FMT, text, IMPLAB_CODE_ARG(err));
		return;
	}
	for (uint8_t i = 0; i < s->model->count && n > 0 && (size_t)n < sizeof(text); i++) {
		char value[16];

		implab_value_format(values[i], s->model->quantities[i].decimals, value, sizeof(value));
		n += snprintf(&text[n], sizeof(text) - n, "%s %s %s", i > 0 ? "," : "", s->model->quantities[i].name,
			      value);
	}
	LOG_INF("%s", text);
}

int implab_sensor_read(struct implab_sensor *s, int32_t *values)
{
	if (!valid(s) || values == NULL) {
		return IMPLAB_SENSOR_ERROR_NO_SENSOR;
	}
	int err = read_all(s, values);

	log_change(s, err, values);
	return err;
}

int implab_sensors_list(const struct implab_sensor *sensors, size_t count, char *buf, size_t size)
{
	size_t len = 0;

	if (buf == NULL || size == 0) {
		return -EINVAL;
	}
	buf[0] = '\0';
	for (size_t i = 0; i < count; i++) {
		const struct implab_sensor *s = &sensors[i];

		if (!valid(s)) {
			return -EINVAL;
		}
		for (uint8_t j = 0; j < s->model->count; j++) {
			const struct implab_sensor_quantity *q = &s->model->quantities[j];
			/* The model at the first quantity of its sensor, as the nexus reads it. */
			bool model = j == 0 && s->model->name != NULL;
			int n = snprintf(&buf[len], size - len, "%s%s%s%s/%s/%u", len > 0 ? ";" : "", s->id,
					 model ? ":" : "", model ? s->model->name : "", q->name, q->decimals);

			if (n < 0 || (size_t)n >= size - len) {
				buf[len] = '\0';
				return -ENOSPC;
			}
			len += (size_t)n;
		}
	}
	return (int)len;
}
