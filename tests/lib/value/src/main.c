/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>

#include <string.h>

#include <zephyr/ztest.h>

#include <implab/value.h>

static int32_t convert(int32_t val1, int32_t val2, uint8_t decimals, int *err)
{
	struct sensor_value v = {.val1 = val1, .val2 = val2};
	int32_t out = 0;

	*err = implab_value_from_sensor(&v, decimals, &out);
	return out;
}

ZTEST(implab_value, test_examples_from_data_model)
{
	int err;

	/* temperature 24.81 with 2 decimals */
	zassert_equal(convert(24, 810000, 2, &err), 2481);
	zassert_ok(err);

	/* specific gravity 1.048 with 4 decimals */
	zassert_equal(convert(1, 48000, 4, &err), 10480);
	zassert_ok(err);

	/* co2 812 ppm with 0 decimals */
	zassert_equal(convert(812, 0, 0, &err), 812);
	zassert_ok(err);
}

ZTEST(implab_value, test_negative)
{
	int err;

	/* -3.456 -> -346 (2 decimals) */
	zassert_equal(convert(-3, -456000, 2, &err), -346);
	zassert_ok(err);

	/* -0.25 -> -25 */
	zassert_equal(convert(0, -250000, 2, &err), -25);
	zassert_ok(err);
}

ZTEST(implab_value, test_rounding_half_away_from_zero)
{
	int err;

	zassert_equal(convert(0, 5000, 2, &err), 1);    /* 0.005 -> 0.01 */
	zassert_equal(convert(0, -5000, 2, &err), -1);  /* -0.005 -> -0.01 */
	zassert_equal(convert(0, 4999, 2, &err), 0);    /* 0.004999 -> 0.00 */
	zassert_equal(convert(2, 500000, 0, &err), 3);  /* 2.5 -> 3 */
	zassert_ok(err);
}

ZTEST(implab_value, test_max_decimals_is_exact)
{
	int err;

	zassert_equal(convert(1, 234567, IMPLAB_VALUE_MAX_DECIMALS, &err), 1234567);
	zassert_ok(err);
}

ZTEST(implab_value, test_invalid_arguments)
{
	struct sensor_value v = {.val1 = 1, .val2 = 0};
	int32_t out;

	zassert_equal(implab_value_from_sensor(&v, IMPLAB_VALUE_MAX_DECIMALS + 1, &out), -EINVAL);
	zassert_equal(implab_value_from_sensor(NULL, 2, &out), -EINVAL);
	zassert_equal(implab_value_from_sensor(&v, 2, NULL), -EINVAL);
}

ZTEST(implab_value, test_out_of_range)
{
	int err;

	/* 10000 with 6 decimals = 10^10, does not fit in int32_t */
	convert(10000, 0, 6, &err);
	zassert_equal(err, -ERANGE);

	convert(-10000, 0, 6, &err);
	zassert_equal(err, -ERANGE);

	/* INT32_MAX itself fits */
	zassert_equal(convert(2147, 483647, 6, &err), INT32_MAX);
	zassert_ok(err);
}

ZTEST(implab_value, test_format)
{
	char buf[16];

	implab_value_format(2481, 2, buf, sizeof(buf));
	zassert_str_equal(buf, "24.81");
	implab_value_format(-5, 1, buf, sizeof(buf));
	zassert_str_equal(buf, "-0.5", "the sign also below 1");
	implab_value_format(10480, 4, buf, sizeof(buf));
	zassert_str_equal(buf, "1.0480");
	implab_value_format(3600, 0, buf, sizeof(buf));
	zassert_str_equal(buf, "3600");
	implab_value_format(INT32_MIN, 0, buf, sizeof(buf));
	zassert_str_equal(buf, "-2147483648");
	zassert_true(implab_value_format(123456, 2, buf, 4) < 0, "too small a buffer");
}

ZTEST(implab_value, test_format_duration)
{
	char buf[20];

	implab_value_format_duration(0, buf, sizeof(buf));
	zassert_str_equal(buf, "00:00:00");
	implab_value_format_duration(86399, buf, sizeof(buf));
	zassert_str_equal(buf, "23:59:59", "below one day: no days");
	implab_value_format_duration(86400, buf, sizeof(buf));
	zassert_str_equal(buf, "1d 00:00:00");
	implab_value_format_duration(3 * 86400 + 4 * 3600 + 12 * 60 + 9, buf, sizeof(buf));
	zassert_str_equal(buf, "3d 04:12:09");
	implab_value_format_duration(INT32_MAX, buf, sizeof(buf));
	zassert_str_equal(buf, "24855d 03:14:07");
	implab_value_format_duration(-5, buf, sizeof(buf));
	zassert_str_equal(buf, "00:00:00", "negative counts as 0");
	zassert_true(implab_value_format_duration(86400, buf, 5) < 0, "too small a buffer");
}

ZTEST(implab_value, test_parse)
{
	int32_t v;

	zassert_ok(implab_value_parse("25.5", 1, &v));
	zassert_equal(v, 255);
	zassert_ok(implab_value_parse("25", 2, &v));
	zassert_equal(v, 2500, "fewer decimals are fine");
	zassert_ok(implab_value_parse("-0.25", 2, &v));
	zassert_equal(v, -25);
	zassert_ok(implab_value_parse("7.", 1, &v));
	zassert_equal(v, 70, "a point without decimals");
	zassert_ok(implab_value_parse(".5", 1, &v));
	zassert_equal(v, 5);
	zassert_ok(implab_value_parse("-2147483648", 0, &v));
	zassert_equal(v, INT32_MIN);
	zassert_equal(implab_value_parse("25.55", 1, &v), -EINVAL, "more decimals than the quantity has");
	zassert_equal(implab_value_parse("", 1, &v), -EINVAL);
	zassert_equal(implab_value_parse("-", 1, &v), -EINVAL);
	zassert_equal(implab_value_parse(".", 1, &v), -EINVAL);
	zassert_equal(implab_value_parse("1.2.3", 2, &v), -EINVAL);
	zassert_equal(implab_value_parse("1-2", 0, &v), -EINVAL);
	zassert_equal(implab_value_parse("2147483648", 0, &v), -ERANGE);
	zassert_equal(implab_value_parse("99999999999999999999", 0, &v), -ERANGE, "no overflow while reading");
	zassert_equal(implab_value_parse("214748365", 1, &v), -ERANGE, "too big with its decimals");
}

/* The names, units and values the screen and the local page both show. */
ZTEST(implab_value, test_quantity)
{
	char buf[24];

	zassert_str_equal(implab_quantity_unit("temperature"), " \xc2\xb0" "C");
	zassert_str_equal(implab_quantity_unit("mcu_temperature"), " \xc2\xb0" "C");
	zassert_str_equal(implab_quantity_unit("relative_humidity"), " %RH");
	zassert_str_equal(implab_quantity_unit("uptime"), "", "no unit known");
	implab_quantity_name("relative_humidity", buf, sizeof(buf));
	zassert_str_equal(buf, "Humidity");
	implab_quantity_name("dew_point", buf, sizeof(buf));
	zassert_str_equal(buf, "Dew point", "other names: _ as a space, the first letter capital");
	implab_quantity_short("temperature", buf, sizeof(buf));
	zassert_str_equal(buf, "Temp");
	implab_quantity_short("pressure", buf, sizeof(buf));
	zassert_str_equal(buf, "Pres", "other names: the first 4 letters");
	zassert_equal(implab_quantity_format("temperature", 2481, 2, buf, sizeof(buf)), 5);
	zassert_str_equal(buf, "24.81");
	zassert_equal(implab_quantity_format("uptime", 3 * 86400 + 4 * 3600 + 12 * 60 + 9, 0, buf, sizeof(buf)), 15);
	zassert_str_equal(buf, "3d 04:12:09 ALM", "uptime: the node's, at its last message");
	implab_quantity_format("uptime", 15, 1, buf, sizeof(buf));
	zassert_str_equal(buf, "1.5", "uptime with decimals: not seconds, a plain value");
	zassert_true(implab_quantity_format("uptime", 86400, 0, buf, 14) < 0, "too small for ALM");
}

ZTEST_SUITE(implab_value, NULL, NULL, NULL, NULL, NULL);
