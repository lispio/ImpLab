/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * RAM queue of measurements waiting for the SD card (internal to lib/storage).
 *
 * Holds CONFIG_IMPLAB_STORAGE_QUEUE_VALUES values. The values of one measurement stay together: when the
 * queue is full, the oldest whole measurements are dropped and counted as lost. Thread safe.
 */

#ifndef IMPLAB_STORAGE_QUEUE_H_
#define IMPLAB_STORAGE_QUEUE_H_

#include <stddef.h>
#include <stdint.h>

#include <implab/record.h>

/** Empty the queue and reset the counters. */
void queue_reset(void);

/** Add one measurement of @p n values (seq and node name are not stored). @retval -EINVAL n too big. */
int queue_put(const struct implab_record *values, size_t n);

/**
 * Copy the oldest measurement into @p out (at most @p max values) without removing it.
 *
 * @param serial Identifies the measurement for queue_pop().
 * @return number of values, 0 if the queue is empty.
 */
size_t queue_peek(struct implab_record *out, size_t max, uint32_t *serial);

/** Remove the measurement returned by queue_peek() (nothing if it was dropped meanwhile). */
void queue_pop(uint32_t serial);

uint32_t queue_count(void);
uint32_t queue_lost(void);

#endif /* IMPLAB_STORAGE_QUEUE_H_ */
