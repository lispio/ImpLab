/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 15 minute summaries (see include/implab/storage.h and summary.h).
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/sys/crc.h>
#include <zephyr/sys/util.h>

#include <implab/record.h>
#include <implab/value.h>

#include "summary.h"

#define CELLS CONFIG_IMPLAB_STORAGE_SUMMARY_CELLS

struct cell {
	uint16_t node;
	uint8_t decimals;
	uint32_t count;
	int32_t min;
	int32_t max;
	int64_t sum;
	char sensor[IMPLAB_RECORD_NAME_MAX + 1];
	char quantity[IMPLAB_RECORD_NAME_MAX + 1];
};

static struct cell cells[CELLS];
static size_t used;
static bool counting;
static struct implab_datetime current; /* start of the window being counted */

void summary_reset(void)
{
	used = 0;
	counting = false;
}

bool summary_window(const struct implab_record *rec, struct implab_datetime *window)
{
	if (rec->time_uncertain || !rec->time.zoned) {
		return false;
	}
	*window = rec->time;
	window->minute -= window->minute % IMPLAB_SUMMARY_MINUTES;
	window->second = 0;
	return true;
}

bool summary_is_later(const struct implab_datetime *window)
{
	return counting && implab_datetime_seconds(window) > implab_datetime_seconds(&current);
}

void summary_add(const struct implab_record *rec, const struct implab_datetime *window)
{
	struct cell *c = NULL;

	if (!counting) {
		current = *window;
		counting = true;
	}
	/* A value a little late for its window (a node's reading with its age) is counted in this one. */
	for (size_t i = 0; i < used && c == NULL; i++) {
		if (cells[i].node == rec->node && strcmp(cells[i].quantity, rec->quantity) == 0 &&
		    strcmp(cells[i].sensor, rec->sensor) == 0) {
			c = &cells[i];
		}
	}
	if (c == NULL) {
		if (used == CELLS) {
			return; /* more quantities than CONFIG_IMPLAB_STORAGE_SUMMARY_CELLS */
		}
		c = &cells[used++];
		*c = (struct cell){.node = rec->node, .decimals = rec->decimals, .min = rec->value, .max = rec->value};
		strcpy(c->sensor, rec->sensor);
		strcpy(c->quantity, rec->quantity);
	}
	c->count++;
	c->min = MIN(c->min, rec->value);
	c->max = MAX(c->max, rec->value);
	c->sum += rec->value;
}

size_t summary_pending(struct implab_datetime *window)
{
	if (counting && window != NULL) {
		*window = current;
	}
	return counting ? used : 0;
}

void summary_get(size_t i, struct implab_summary *out)
{
	const struct cell *c = &cells[i];
	/* Average rounded half away from zero. */
	int64_t avg = c->sum >= 0 ? (c->sum + c->count / 2) / c->count : (c->sum - (int64_t)c->count / 2) / c->count;

	*out = (struct implab_summary){
		.time = current, .node = c->node, .count = c->count, .decimals = c->decimals,
		.min = c->min, .max = c->max, .avg = (int32_t)avg};
	strcpy(out->sensor, c->sensor);
	strcpy(out->quantity, c->quantity);
}

void summary_clear(void)
{
	summary_reset();
}

int implab_summary_format(const struct implab_summary *s, char *buf, size_t size)
{
	char time[IMPLAB_DATETIME_TEXT_MAX + 1];
	char lo[16], hi[16], avg[16];

	if (implab_datetime_format(&s->time, time, sizeof(time)) < 0 || s->count == 0) {
		return -EINVAL;
	}
	implab_value_format(s->min, s->decimals, lo, sizeof(lo));
	implab_value_format(s->max, s->decimals, hi, sizeof(hi));
	implab_value_format(s->avg, s->decimals, avg, sizeof(avg));
	int n = snprintf(buf, size, "%s,%u,%s,%s,%u,%s,%s,%s,", time, s->node, s->sensor, s->quantity,
			 (unsigned int)s->count, lo, hi, avg);

	if (n < 0 || (size_t)n + 8 + IMPLAB_LINE_END_LEN + 1 > size) {
		return -ENOSPC;
	}
	n += snprintf(&buf[n], size - n, "%08x" IMPLAB_LINE_END, crc32_ieee((const uint8_t *)buf, n - 1));
	return n;
}

/* Copy field @p i (0..) of a comma separated line of @p len characters into @p out. */
static bool field(const char *line, size_t len, int i, char *out, size_t size)
{
	const char *p = line;
	const char *end = line + len;

	for (; i > 0 && p < end; i--) {
		p = memchr(p, ',', end - p);
		if (p == NULL) {
			return false;
		}
		p++;
	}
	const char *e = memchr(p, ',', end - p);
	size_t n = (e != NULL ? e : end) - p;

	if (n == 0 || n >= size) {
		return false;
	}
	memcpy(out, p, n);
	out[n] = '\0';
	return true;
}

int implab_summary_parse(const char *line, struct implab_summary *s)
{
	size_t len = strcspn(line, "\r\n");
	const char *comma = NULL;
	char f[32];
	char *end;

	for (size_t i = 0; i < len; i++) {
		if (line[i] == ',') {
			comma = &line[i];
		}
	}
	if (comma == NULL || &line[len] - comma != 9) {
		return -EBADMSG;
	}
	memcpy(f, comma + 1, 8);
	f[8] = '\0';
	if (strtoul(f, &end, 16) != crc32_ieee((const uint8_t *)line, comma - line) || *end != '\0') {
		return -EBADMSG;
	}
	*s = (struct implab_summary){0};
	/* The decimals of the values: those of the minimum (all three are written alike). */
	if (!field(line, len, 0, f, sizeof(f)) || !implab_datetime_parse(f, strlen(f), &s->time) ||
	    !field(line, len, 1, f, sizeof(f)) || !field(line, len, 2, s->sensor, sizeof(s->sensor)) ||
	    !field(line, len, 3, s->quantity, sizeof(s->quantity))) {
		return -EINVAL;
	}
	s->node = (uint16_t)strtoul(f, &end, 10);
	if (*end != '\0' || !field(line, len, 4, f, sizeof(f))) {
		return -EINVAL;
	}
	s->count = strtoul(f, &end, 10);
	if (*end != '\0' || s->count == 0 || !field(line, len, 5, f, sizeof(f))) {
		return -EINVAL;
	}
	const char *dot = strchr(f, '.');

	s->decimals = dot != NULL ? (uint8_t)strlen(dot + 1) : 0;
	if (implab_value_parse(f, s->decimals, &s->min) != 0 || !field(line, len, 6, f, sizeof(f)) ||
	    implab_value_parse(f, s->decimals, &s->max) != 0 || !field(line, len, 7, f, sizeof(f)) ||
	    implab_value_parse(f, s->decimals, &s->avg) != 0) {
		return -EINVAL;
	}
	return 0;
}
