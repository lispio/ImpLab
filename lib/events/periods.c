/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A node's events as periods (see include/implab/events.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <implab/events.h>

/* The value of "name=" in an event detail ("node=1 q=temperature limit=max"), copied into @p out. */
static bool field(const char *detail, const char *name, char *out, size_t size)
{
	size_t n = strlen(name);

	for (const char *p = detail; *p != '\0';) {
		size_t len = strcspn(p, " ");

		if (len > n && strncmp(p, name, n) == 0 && p[n] == '=') {
			snprintf(out, size, "%.*s", (int)(len - n - 1), p + n + 1);
			return true;
		}
		p += len;
		p += *p == ' ';
	}
	return false;
}

void implab_period_reader_init(struct implab_period_reader *r, uint16_t node_id, uint8_t kinds)
{
	*r = (struct implab_period_reader){.node_id = node_id, .kinds = kinds};
}

/* What an event is: its period, whether it begins one, and its key (one period of a kind at a time). */
static bool classify(const struct implab_event_rec *ev, uint8_t *type, bool *begins, char *key, size_t size)
{
	char q[24] = ""; /* a quantity name (at most 23 characters, include/implab/record.h) */
	char limit[4] = "";

	switch (ev->code) {
	case IMPLAB_EVENT_NODE_ERROR:
	case IMPLAB_EVENT_NODE_ERROR_CLEARED:
		*type = IMPLAB_PERIOD_ERROR;
		*begins = ev->code == IMPLAB_EVENT_NODE_ERROR;
		snprintf(key, size, "e");
		return true;
	case IMPLAB_EVENT_WARNING:
	case IMPLAB_EVENT_WARNING_CLEARED:
		*type = IMPLAB_PERIOD_WARNING;
		*begins = ev->code == IMPLAB_EVENT_WARNING;
		field(ev->detail, "q", q, sizeof(q));
		field(ev->detail, "limit", limit, sizeof(limit));
		snprintf(key, size, "w %s %s", q, strcmp(limit, "max") == 0 ? "max" : "min");
		return true;
	case IMPLAB_EVENT_NODE_SILENT:
	case IMPLAB_EVENT_NODE_BACK:
		*type = IMPLAB_PERIOD_NO_DATA;
		*begins = ev->code == IMPLAB_EVENT_NODE_SILENT;
		snprintf(key, size, "s");
		return true;
	case IMPLAB_EVENT_NODE_OFFLINE:
	case IMPLAB_EVENT_NODE_ONLINE:
		*type = IMPLAB_PERIOD_OFFLINE;
		*begins = ev->code == IMPLAB_EVENT_NODE_OFFLINE;
		snprintf(key, size, "o");
		return true;
	default:
		return false;
	}
}

static int find(struct implab_period_reader *r, const char *key)
{
	for (int i = 0; i < IMPLAB_PERIOD_OPEN_MAX; i++) {
		if (r->open[i].used && strcmp(r->open[i].key, key) == 0) {
			return i;
		}
	}
	return -1;
}

/* Remember the end of a period whose begin comes later in the (backwards) reading. */
static void remember_end(struct implab_period_reader *r, const char *key, uint8_t how,
			 const struct implab_event_rec *ev)
{
	int i = find(r, key);

	for (int k = 0; k < IMPLAB_PERIOD_OPEN_MAX && i < 0; k++) {
		if (!r->open[k].used) {
			i = k;
		}
	}
	if (i < 0) {
		return; /* more open kinds than kept: that period will show as still on */
	}
	r->open[i].used = true;
	snprintf(r->open[i].key, sizeof(r->open[i].key), "%s", key);
	r->open[i].how = how;
	r->open[i].end = ev->time;
	snprintf(r->open[i].ended_by, sizeof(r->open[i].ended_by), "%s", ev->detail);
}

bool implab_period_feed(struct implab_period_reader *r, const struct implab_event_rec *ev, struct implab_period *out)
{
	char node[8];
	char key[IMPLAB_EVENT_DETAIL_MAX + 4];
	uint8_t type;
	bool begins;

	if (ev->code == IMPLAB_EVENT_BOOT) {
		/* Older periods without their end ended at this restart. */
		memset(r->open, 0, sizeof(r->open));
		r->boot_seen = true;
		r->boot = ev->time;
		return false;
	}
	if (!field(ev->detail, "node", node, sizeof(node)) || strtoul(node, NULL, 10) != r->node_id ||
	    !classify(ev, &type, &begins, key, sizeof(key))) {
		return false;
	}
	if (!begins) {
		remember_end(r, key, IMPLAB_PERIOD_ENDED, ev);
		return false;
	}
	*out = (struct implab_period){.type = type, .begin = ev->time, .result = ev->result};
	snprintf(out->detail, sizeof(out->detail), "%s", ev->detail);
	int i = find(r, key);

	if (i >= 0) {
		out->how = r->open[i].how;
		out->end = r->open[i].end;
		snprintf(out->ended_by, sizeof(out->ended_by), "%s", r->open[i].ended_by);
		r->open[i].used = false;
	} else if (r->boot_seen) {
		out->how = IMPLAB_PERIOD_RESTART;
		out->end = r->boot;
	} else {
		out->how = IMPLAB_PERIOD_STILL_ON;
	}
	/* An error ends the one before it (a node reports one error at a time). */
	if (type == IMPLAB_PERIOD_ERROR) {
		remember_end(r, key, IMPLAB_PERIOD_REPLACED, ev);
	}
	return (r->kinds & BIT(type)) != 0;
}
