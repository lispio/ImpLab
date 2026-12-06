/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * RAM queue of measurements waiting for the SD card (see queue.h).
 *
 * A ring of values; the first value of every measurement is marked. Only what the card needs is kept
 * (no seq, no node name: both are set when the measurement is written), about 70 bytes per value.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>

#include "queue.h"

#define SIZE CONFIG_IMPLAB_STORAGE_QUEUE_VALUES

struct slot {
	struct implab_datetime time;
	bool time_uncertain;
	bool first; /* first value of a measurement */
	uint8_t decimals;
	uint16_t node;
	char sensor[IMPLAB_RECORD_NAME_MAX + 1];
	char quantity[IMPLAB_RECORD_NAME_MAX + 1];
	int32_t value;
};

static struct slot ring[SIZE];
static uint32_t head;   /* index of the oldest value */
static uint32_t count;  /* values in the queue */
static uint32_t serial; /* number of measurements removed so far (popped or dropped) */
static uint32_t lost;   /* values dropped because the queue was full */
static K_MUTEX_DEFINE(lock);

/* Number of values of the measurement starting at the head. */
static uint32_t head_measurement(void)
{
	uint32_t n = 1;

	while (n < count && !ring[(head + n) % SIZE].first) {
		n++;
	}
	return n;
}

static void remove_head(uint32_t n)
{
	head = (head + n) % SIZE;
	count -= n;
	serial++;
}

void queue_reset(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	head = 0;
	count = 0;
	serial = 0;
	lost = 0;
	k_mutex_unlock(&lock);
}

int queue_put(const struct implab_record *values, size_t n)
{
	if (values == NULL || n == 0 || n > SIZE) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	while (SIZE - count < n) {
		uint32_t dropped = head_measurement();

		lost += dropped;
		remove_head(dropped);
	}
	for (size_t i = 0; i < n; i++) {
		struct slot *s = &ring[(head + count) % SIZE];

		*s = (struct slot){
			.time = values[i].time,
			.time_uncertain = values[i].time_uncertain,
			.first = i == 0,
			.decimals = values[i].decimals,
			.node = values[i].node,
			.value = values[i].value,
		};
		strncpy(s->sensor, values[i].sensor, sizeof(s->sensor) - 1);
		strncpy(s->quantity, values[i].quantity, sizeof(s->quantity) - 1);
		count++;
	}
	k_mutex_unlock(&lock);
	return 0;
}

size_t queue_peek(struct implab_record *out, size_t max, uint32_t *id)
{
	size_t n = 0;

	k_mutex_lock(&lock, K_FOREVER);
	if (count > 0) {
		n = MIN(head_measurement(), max);
		for (size_t i = 0; i < n; i++) {
			const struct slot *s = &ring[(head + i) % SIZE];

			out[i] = (struct implab_record){
				.time = s->time,
				.time_uncertain = s->time_uncertain,
				.node = s->node,
				.value = s->value,
				.decimals = s->decimals,
			};
			strcpy(out[i].sensor, s->sensor);
			strcpy(out[i].quantity, s->quantity);
		}
		*id = serial;
	}
	k_mutex_unlock(&lock);
	return n;
}

void queue_pop(uint32_t id)
{
	k_mutex_lock(&lock, K_FOREVER);
	/*
	 * If the measurement was dropped while it was being written (queue full), it is already gone and
	 * counted as lost although it reached the card; rare, and only the counter is off.
	 */
	if (count > 0 && id == serial) {
		remove_head(head_measurement());
	}
	k_mutex_unlock(&lock);
}

uint32_t queue_count(void)
{
	return count;
}

uint32_t queue_lost(void)
{
	return lost;
}
