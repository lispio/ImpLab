/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * RAM queue of measurements (lib/storage/queue.h): order, measurements kept together, oldest whole
 * measurements dropped and counted when full.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "queue.h"

#define SIZE CONFIG_IMPLAB_STORAGE_QUEUE_VALUES

/* A measurement of @p n values whose value fields are first, first+1, ... */
static void put(int first, size_t n)
{
	struct implab_record v[4] = {0};

	for (size_t i = 0; i < n; i++) {
		v[i].time = (struct implab_datetime){2026, 11, 21, 12, 0, 0};
		strcpy(v[i].sensor, "sys");
		strcpy(v[i].quantity, "uptime");
		v[i].value = first + (int)i;
	}
	zassert_ok(queue_put(v, n));
}

/* Take the oldest measurement; returns its number of values and the value of the first one. */
static size_t take(int32_t *first)
{
	struct implab_record out[8];
	uint32_t id;
	size_t n = queue_peek(out, ARRAY_SIZE(out), &id);

	if (n > 0) {
		*first = out[0].value;
		for (size_t i = 0; i < n; i++) {
			zassert_equal(out[i].value, out[0].value + (int)i, "values of a measurement in order");
			zassert_str_equal(out[i].sensor, "sys");
		}
		queue_pop(id);
	}
	return n;
}

ZTEST(implab_queue, test_fifo_and_measurements_together)
{
	int32_t first;

	put(100, 3);
	put(200, 1);
	zassert_equal(queue_count(), 4);
	zassert_equal(take(&first), 3);
	zassert_equal(first, 100);
	zassert_equal(take(&first), 1);
	zassert_equal(first, 200);
	zassert_equal(take(&first), 0, "empty");
	zassert_equal(queue_lost(), 0);
}

ZTEST(implab_queue, test_full_queue_drops_oldest_whole_measurements)
{
	int32_t first;

	/* Fill with measurements of 3 values, then one more: the oldest whole measurement goes. */
	for (int m = 0; m < SIZE / 3; m++) {
		put(m * 10, 3);
	}
	uint32_t before = queue_count();

	put(9990, 3);
	zassert_true(queue_count() <= SIZE);
	zassert_equal(queue_lost(), 3 * ((before + 3 - SIZE + 2) / 3), "whole measurements counted");
	zassert_equal(take(&first), 3);
	zassert_not_equal(first, 0, "the oldest measurement was dropped");

	size_t n;
	int32_t last = first;

	while ((n = take(&first)) > 0) {
		zassert_equal(n, 3, "no measurement cut in part");
		last = first;
	}
	zassert_equal(last, 9990, "the newest measurement is kept");
}

ZTEST(implab_queue, test_pop_after_drop_removes_nothing_else)
{
	struct implab_record out[8];
	uint32_t id;

	put(1, 2);
	zassert_equal(queue_peek(out, ARRAY_SIZE(out), &id), 2);
	/* While it is being written, the queue fills up and drops it. */
	for (int m = 0; m < SIZE / 2; m++) {
		put(100 + m * 10, 2);
	}
	uint32_t count = queue_count();

	queue_pop(id);
	zassert_equal(queue_count(), count, "a newer measurement must not be removed");
}

ZTEST(implab_queue, test_invalid_size)
{
	struct implab_record v = {0};

	zassert_equal(queue_put(&v, 0), -EINVAL);
	zassert_equal(queue_put(NULL, 1), -EINVAL);
}

static void reset(void *fixture)
{
	ARG_UNUSED(fixture);
	queue_reset();
}

ZTEST_SUITE(implab_queue, NULL, NULL, reset, NULL, NULL);
