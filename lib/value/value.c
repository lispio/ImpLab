/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/value.h>

int implab_value_from_sensor(const struct sensor_value *val, uint8_t decimals, int32_t *out)
{
	if (val == NULL || out == NULL || decimals > IMPLAB_VALUE_MAX_DECIMALS) {
		return -EINVAL;
	}

	int64_t micro = (int64_t)val->val1 * 1000000 + val->val2;
	int64_t divisor = 1;

	for (uint8_t i = decimals; i < IMPLAB_VALUE_MAX_DECIMALS; i++) {
		divisor *= 10;
	}

	int64_t half = divisor / 2;
	int64_t scaled = (micro >= 0) ? (micro + half) / divisor : (micro - half) / divisor;

	if (scaled < INT32_MIN || scaled > INT32_MAX) {
		return -ERANGE;
	}

	*out = (int32_t)scaled;
	return 0;
}

int implab_value_format(int32_t value, uint8_t decimals, char *buf, size_t size)
{
	int64_t v = value;
	uint64_t abs = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
	uint64_t scale = 1;
	int n;

	decimals = MIN(decimals, IMPLAB_VALUE_MAX_DECIMALS);
	for (uint8_t i = 0; i < decimals; i++) {
		scale *= 10;
	}
	if (decimals == 0) {
		n = snprintf(buf, size, "%s%llu", v < 0 ? "-" : "", (unsigned long long)abs);
	} else {
		n = snprintf(buf, size, "%s%llu.%0*llu", v < 0 ? "-" : "", (unsigned long long)(abs / scale), decimals,
			     (unsigned long long)(abs % scale));
	}
	return n >= 0 && (size_t)n < size ? n : -ENOSPC;
}

int implab_value_parse(const char *text, uint8_t decimals, int32_t *out)
{
	const char *p = text;
	bool negative = false;
	bool digits = false;
	int64_t v = 0;
	int frac = -1; /* decimals typed after the point, -1 = no point */

	if (text == NULL || out == NULL || decimals > IMPLAB_VALUE_MAX_DECIMALS) {
		return -EINVAL;
	}
	if (*p == '-') {
		negative = true;
		p++;
	}
	for (; *p != '\0'; p++) {
		if (*p == '.' && frac < 0) {
			frac = 0;
		} else if (*p >= '0' && *p <= '9') {
			if (frac >= 0 && ++frac > decimals) {
				return -EINVAL;
			}
			v = v * 10 + (*p - '0');
			digits = true;
			if (v > (int64_t)INT32_MAX + 1) {
				return -ERANGE;
			}
		} else {
			return -EINVAL;
		}
	}
	if (!digits) {
		return -EINVAL;
	}
	for (int i = frac < 0 ? 0 : frac; i < decimals; i++) {
		v *= 10;
		if (v > (int64_t)INT32_MAX + 1) {
			return -ERANGE;
		}
	}
	v = negative ? -v : v;
	if (v < INT32_MIN || v > INT32_MAX) {
		return -ERANGE;
	}
	*out = (int32_t)v;
	return 0;
}

int implab_value_format_duration(int32_t seconds, char *buf, size_t size)
{
	uint32_t s = seconds > 0 ? (uint32_t)seconds : 0;
	uint32_t days = s / 86400;
	int n;

	s %= 86400;
	if (days > 0) {
		n = snprintf(buf, size, "%ud %02u:%02u:%02u", days, s / 3600, s / 60 % 60, s % 60);
	} else {
		n = snprintf(buf, size, "%02u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
	}
	return n >= 0 && (size_t)n < size ? n : -ENOSPC;
}

const char *implab_quantity_unit(const char *quantity)
{
	if (strstr(quantity, "temperature") != NULL) {
		return " \xc2\xb0" "C";
	}
	if (strstr(quantity, "humidity") != NULL) {
		return " %RH";
	}
	return "";
}

void implab_quantity_name(const char *quantity, char *buf, size_t size)
{
	static const char *const names[][2] = {
		{"relative_humidity", "Humidity"},
		{"mcu_temperature", "MCU temperature"},
	};

	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		if (strcmp(quantity, names[i][0]) == 0) {
			snprintf(buf, size, "%s", names[i][1]);
			return;
		}
	}
	snprintf(buf, size, "%s", quantity);
	for (char *c = buf; *c != '\0'; c++) {
		if (*c == '_') {
			*c = ' ';
		}
	}
	if (buf[0] >= 'a' && buf[0] <= 'z') {
		buf[0] = (char)(buf[0] - 'a' + 'A');
	}
}

bool implab_quantity_has_chart(const char *quantity)
{
	return strcmp(quantity, "uptime") != 0;
}

void implab_quantity_short(const char *quantity, char *buf, size_t size)
{
	static const char *const names[][2] = {
		{"temperature", "Temp"},
		{"relative_humidity", "Hum"},
		{"mcu_temperature", "MCU"},
		{"uptime", "Up"},
	};

	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		if (strcmp(quantity, names[i][0]) == 0) {
			snprintf(buf, size, "%s", names[i][1]);
			return;
		}
	}
	snprintf(buf, size, "%.4s", quantity);
	if (buf[0] >= 'a' && buf[0] <= 'z') {
		buf[0] = (char)(buf[0] - 'a' + 'A');
	}
}

int implab_quantity_format(const char *quantity, int32_t value, uint8_t decimals, char *buf, size_t size)
{
	if (strcmp(quantity, "uptime") != 0 || decimals != 0) {
		return implab_value_format(value, decimals, buf, size);
	}
	int n = implab_value_format_duration(value, buf, size);

	if (n < 0) {
		return n;
	}
	int m = snprintf(&buf[n], size - n, " ALM");

	return m >= 0 && (size_t)(n + m) < size ? n + m : -ENOSPC;
}
