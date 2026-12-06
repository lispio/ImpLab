/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Log backend keeping the latest log text in RAM (see include/implab/events.h).
 *
 * A ring of CONFIG_IMPLAB_LOG_BUFFER bytes of formatted log lines (messages up to
 * CONFIG_IMPLAB_LOG_LEVEL): the screen shows the latest complete lines, the SD card thread writes the
 * text not on the card yet. Text not written before the ring wraps is counted as lost.
 *
 * Every line starts with the time of the message: the date and time once the clock is set
 * with the zone ("[2026-11-23T16:00:07.123+01:00]"), the time since start before that ("[00:00:12.345]"). The serial
 * console keeps Zephyr's own format (time since start).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_output.h>

#include <implab/clock.h>
#include <implab/events.h>

#define SIZE CONFIG_IMPLAB_LOG_BUFFER

static char ring[SIZE];
static uint32_t total;   /* bytes logged since start */
static uint32_t written; /* bytes on the card */
static uint32_t lost;    /* bytes dropped before they were written */
static uint32_t peeked;  /* value of "written" at the last implab_log_peek() */
static struct k_spinlock lock;

static int out(uint8_t *data, size_t length, void *ctx)
{
	ARG_UNUSED(ctx);
	K_SPINLOCK(&lock) {
		for (size_t i = 0; i < length; i++) {
			ring[total % SIZE] = (char)data[i];
			total++;
		}
		if (total - written > SIZE) {
			lost += total - written - SIZE;
			written = total - SIZE;
		}
	}
	return (int)length;
}

static uint8_t out_buf[64];
LOG_OUTPUT_DEFINE(implab_log_output, out, out_buf, sizeof(out_buf));

static void process(const struct log_backend *const backend, union log_msg_generic *msg)
{
	ARG_UNUSED(backend);
	if (log_msg_get_level(&msg->log) > CONFIG_IMPLAB_LOG_LEVEL) {
		return;
	}
	char stamp[40];
	int64_t ms = (int64_t)(log_output_timestamp_to_us(log_msg_get_timestamp(&msg->log)) / 1000);
	struct implab_datetime dt;
	uint16_t milli;
	int n;

	if (implab_clock_at_uptime(ms, &dt, &milli)) {
		/* Local time with milliseconds and the offset: [2026-11-23T16:00:07.123+01:00] */
		int off = dt.utc_offset < 0 ? -dt.utc_offset : dt.utc_offset;

		n = snprintf(stamp, sizeof(stamp), "[%04u-%02u-%02uT%02u:%02u:%02u.%03u%c%02d:%02d] ", dt.year,
			     dt.month, dt.day, dt.hour, dt.minute, dt.second, milli, dt.utc_offset < 0 ? '-' : '+',
			     off / 60, off % 60);
	} else {
		n = snprintf(stamp, sizeof(stamp), "[%02u:%02u:%02u.%03u] ", (unsigned int)(ms / 3600000),
			     (unsigned int)(ms / 60000 % 60), (unsigned int)(ms / 1000 % 60), (unsigned int)(ms % 1000));
	}
	out((uint8_t *)stamp, MAX(n, 0), NULL);
	log_output_msg_process(&implab_log_output, &msg->log, LOG_OUTPUT_FLAG_LEVEL | LOG_OUTPUT_FLAG_CRLF_LFONLY);
}

static void panic(const struct log_backend *const backend)
{
	ARG_UNUSED(backend);
}

static void dropped(const struct log_backend *const backend, uint32_t cnt)
{
	ARG_UNUSED(backend);
	log_output_dropped_process(&implab_log_output, cnt);
}

static const struct log_backend_api api = {
	.process = process,
	.panic = panic,
	.dropped = IS_ENABLED(CONFIG_LOG_MODE_IMMEDIATE) ? NULL : dropped,
};

LOG_BACKEND_DEFINE(implab_log_backend, api, true);

/* Copy @p n bytes of the ring starting at byte number @p from. */
static void copy(char *buf, uint32_t from, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		buf[i] = ring[(from + i) % SIZE];
	}
}

size_t implab_log_recent(char *buf, size_t size)
{
	size_t n = 0;

	if (size == 0) {
		return 0;
	}
	K_SPINLOCK(&lock) {
		n = MIN(MIN(total, (uint32_t)SIZE), size - 1);
		copy(buf, total - n, n);
	}
	buf[n] = '\0';

	/* Start at a complete line (unless everything since start fits). */
	char *start = buf;

	if (n == size - 1 || total > SIZE) {
		char *nl = memchr(buf, '\n', n);

		start = nl != NULL ? nl + 1 : &buf[n];
	}
	n -= start - buf;
	memmove(buf, start, n + 1);
	return n;
}

size_t implab_log_peek(char *buf, size_t size, uint32_t *lost_bytes)
{
	size_t n = 0;

	K_SPINLOCK(&lock) {
		n = MIN(total - written, size);
		copy(buf, written, n);
		peeked = written;
		*lost_bytes = lost;
		lost = 0;
	}
	return n;
}

void implab_log_commit(size_t n)
{
	K_SPINLOCK(&lock) {
		/* Unless the text was overwritten (and counted as lost) while it was being written. */
		if (written == peeked) {
			written += n;
		}
	}
}
