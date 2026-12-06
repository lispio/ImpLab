/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Charts from the data and summary files (see include/implab/storage.h).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/storage.h>

#define SLACK_S 120 /* a node's value may be stored up to this much out of time order (its age) */

/* What the file being read is. */
enum {
	FILE_DATA, /* a day's data file: the values before split_s (1 h: all) */
	FILE_TAIL, /* today's data file: only the 15 minutes of now (from split_s) */
	FILE_SUM,  /* a day's summaries: the windows before split_s */
};

void implab_chart_begin(struct implab_chart *c, uint16_t node, const char *sensor, const char *quantity,
			uint8_t range, const struct implab_datetime *end)
{
	static const uint16_t points[] = {[IMPLAB_CHART_1H] = 60, [IMPLAB_CHART_24H] = 96, [IMPLAB_CHART_7D] = 168};
	static const uint32_t steps[] = {[IMPLAB_CHART_1H] = 60, [IMPLAB_CHART_24H] = 900, [IMPLAB_CHART_7D] = 3600};
	struct implab_datetime local = *end;

	memset(c, 0, sizeof(*c));
	range = MIN(range, (uint8_t)IMPLAB_CHART_7D);
	c->node = node;
	snprintf(c->sensor, sizeof(c->sensor), "%s", sensor);
	snprintf(c->quantity, sizeof(c->quantity), "%s", quantity);
	c->range = range;
	c->points = points[range];
	c->step_s = steps[range];
	local.zoned = false;
	c->end_local_s = implab_datetime_seconds(&local);
	/* The last point ends at the next whole step after now (summaries begin at whole 15 minutes). */
	int64_t end_s = implab_datetime_seconds(end);
	int64_t aligned = (end_s + c->step_s - 1) / c->step_s * c->step_s;

	c->start_s = aligned - (int64_t)c->points * c->step_s;
	c->local_s = c->start_s + (c->end_local_s - end_s);
	/* 24 h, 7 d: the summaries up to the 15 minutes of now (local windows), these from the data file. */
	if (range == IMPLAB_CHART_1H) {
		c->split_s = INT64_MAX;
	} else {
		c->split_s = c->end_local_s - c->end_local_s % (IMPLAB_SUMMARY_MINUTES * 60) - (c->end_local_s - end_s);
	}
}

/* "IMPLAB/DATA/2026/20261125.CSV" of the day @p day days before the end. */
static void day_path(const struct implab_chart *c, uint8_t day, const char *ext, char *path, size_t size)
{
	struct implab_datetime t;

	implab_datetime_from_seconds(c->end_local_s - c->end_local_s % 86400 - (int64_t)day * 86400, &t);
	snprintf(path, size, "IMPLAB/DATA/%04u/%04u%02u%02u.%s", t.year, t.year, t.month, t.day, ext);
}

void implab_chart_missing(struct implab_chart *c)
{
	if (c->file == FILE_SUM && c->day > 0) {
		c->missing = true;
	}
}

bool implab_chart_next_file(struct implab_chart *c, char *path, size_t size)
{
	int64_t midnight = c->end_local_s - c->end_local_s % 86400 - (int64_t)c->day * 86400;

	if (c->done) {
		return false; /* older data was reached */
	}
	if (c->missing) {
		c->missing = false; /* no summaries of that day: its data file */
		c->file = FILE_DATA;
		day_path(c, c->day - 1, "CSV", path, size);
		return true;
	}
	if (c->range != IMPLAB_CHART_1H && !c->tail_read) {
		c->tail_read = true;
		c->file = FILE_TAIL;
		day_path(c, 0, "CSV", path, size);
		return true;
	}
	/* No more once the day ends before the chart begins. */
	if (midnight + 86400 <= c->local_s) {
		return false;
	}
	c->file = c->range == IMPLAB_CHART_1H ? FILE_DATA : FILE_SUM;
	day_path(c, c->day, c->file == FILE_SUM ? "SUM" : "CSV", path, size);
	c->day++;
	return true;
}

static void add(struct implab_chart *c, int64_t t, uint32_t count, int32_t min, int32_t max, int64_t sum,
		uint8_t decimals)
{
	if (t < c->start_s || t >= c->start_s + (int64_t)c->points * c->step_s) {
		return;
	}
	struct implab_chart_point *p = &c->p[(t - c->start_s) / c->step_s];

	if (p->count == 0) {
		p->min = min;
		p->max = max;
	}
	p->count += count;
	p->min = MIN(p->min, min);
	p->max = MAX(p->max, max);
	p->sum += sum;
	if (!c->any) {
		c->decimals = decimals;
		c->any = true;
	}
}

bool implab_chart_line(const char *line, void *user)
{
	struct implab_chart *c = user;

	if (c->file != FILE_SUM) {
		struct implab_record r;

		if (implab_record_parse(line, &r) != 0 || r.time_uncertain || !r.time.zoned) {
			return true; /* the header, a damaged line or a value of uncertain time */
		}
		int64_t t = implab_datetime_seconds(&r.time);

		if (c->file == FILE_TAIL && t < c->split_s - SLACK_S) {
			return false; /* before the 15 minutes of now: the end of this file */
		}
		if (c->file == FILE_DATA && t < c->start_s - SLACK_S) {
			c->done = true; /* older than the chart: nothing more to read */
			return false;
		}
		if ((c->file == FILE_TAIL) == (t >= c->split_s) && r.node == c->node &&
		    strcmp(r.quantity, c->quantity) == 0 && strcmp(r.sensor, c->sensor) == 0) {
			add(c, t, 1, r.value, r.value, r.value, r.decimals);
		}
		return true;
	}
	struct implab_summary s;

	if (implab_summary_parse(line, &s) != 0) {
		return true;
	}
	int64_t t = implab_datetime_seconds(&s.time);

	if (t + IMPLAB_SUMMARY_MINUTES * 60 <= c->start_s) {
		c->done = true;
		return false;
	}
	if (t < c->split_s && s.node == c->node && strcmp(s.quantity, c->quantity) == 0 &&
	    strcmp(s.sensor, c->sensor) == 0) {
		add(c, t, s.count, s.min, s.max, (int64_t)s.avg * s.count, s.decimals);
	}
	return true;
}
