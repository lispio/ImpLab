/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The history of one node (from its screen, the list icon), read from the card (IMPLAB/EVENTS.CSV), newest first:
 *
 *   [<] [ All | Warnings | Errors ] [>]      < older periods, > back to the newest
 *   Temperature > max, value 25.31
 *     11-25 10:05:00 - 10:12:30 (7 min 30 s)
 *   E1201 read error (i2c0-38)
 *     11-25 10:06:00 - 10:07:00 (1 min 0 s, another error)
 *   No data
 *     11-25 10:20:00 - 10:25:00 (5 min 0 s)
 *
 * All: errors, warnings, no data and offline; Warnings: warnings and no data; Errors: sensor errors. The card
 * thread reads the file (implab_storage_read_start()) while the screen keeps running; the page and the reader
 * are in the memory the screens share (ui_screen_mem, request ui_read), so a screen left during a reading
 * leaves nothing behind.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/errors.h>
#include <implab/events.h>
#include <implab/nodes.h>
#include <implab/storage.h>
#include <implab/value.h>

#include "../ui_internal.h"

#define ROWS 4 /* periods per page */

static const char *const filters[] = {"All", "Warnings", "Errors", ""};
static const uint8_t filter_kinds[] = {IMPLAB_PERIODS_ALL, IMPLAB_PERIODS_WARNINGS, IMPLAB_PERIODS_ERRORS};

/* In the memory the screens share (ui_internal.h): filled in the card thread, shown when it is done. */
struct history_mem {
	struct implab_period_reader reader;
	struct implab_period page[ROWS];
};
BUILD_ASSERT(sizeof(struct history_mem) <= sizeof(ui_screen_mem));
static struct history_mem *const m = (struct history_mem *)ui_screen_mem;
static int page_n;
static bool restart;     /* the reader starts again (from the newest) with the next reading */
static bool on_line(const char *line, void *user);
static void update(void);

static uint8_t filter;   /* index in filters[] */
static bool want_read;   /* a reading to start (the last one may still run) */
static bool shown;       /* the page of the last reading is on the screen */
static int64_t page_pos; /* where this page started (for the next "Older") */
static lv_obj_t *status_label;
static lv_obj_t *rows[ROWS];
static lv_obj_t *older_button;  /* <: older periods */
static lv_obj_t *newest_button; /* >: back to the newest */

static bool on_line(const char *line, void *user)
{
	struct implab_event_rec ev;

	ARG_UNUSED(user);
	if (implab_event_parse(line, &ev) == 0 && implab_period_feed(&m->reader, &ev, &m->page[page_n])) {
		page_n++;
	}
	return page_n < ROWS;
}

/* Read a page: from the newest (@p newest) or before the last page. */
static void read_page(bool newest)
{
	if (newest) {
		restart = true; /* in start_if_wanted(): the reading of the screen before may still use the memory */
		page_pos = -1;
	}
	want_read = true;
}

static void start_if_wanted(void)
{
	if (!want_read || !implab_storage_read_done(&ui_read)) {
		return; /* nothing to do, or the last reading still runs */
	}
	if (restart) {
		implab_period_reader_init(&m->reader, ui_node_selected(), filter_kinds[filter]);
		restart = false;
	}
	page_n = 0;
	ui_read.path = "IMPLAB/EVENTS.CSV";
	ui_read.line = on_line;
	ui_read.user = NULL;
	ui_read.pos = page_pos;
	if (implab_storage_read_start(&ui_read) == 0) {
		want_read = false;
		shown = false;
		if (status_label != NULL) {
			lv_label_set_text(status_label, "Reading the card...");
		}
	}
}

/* "11-25 10:05:00" */
static void when_text(const struct implab_datetime *t, char *buf, size_t size)
{
	snprintf(buf, size, "%02u-%02u %02u:%02u:%02u", t->month, t->day, t->hour, t->minute, t->second);
}

/* "7 min 30 s" */
static void duration_text(int64_t s, char *buf, size_t size)
{
	if (s < 0) {
		buf[0] = '\0';
	} else if (s < 60) {
		snprintf(buf, size, "%d s", (int)s);
	} else if (s < 3600) {
		snprintf(buf, size, "%d min %d s", (int)(s / 60), (int)(s % 60));
	} else if (s < 86400) {
		snprintf(buf, size, "%d h %d min", (int)(s / 3600), (int)(s % 3600 / 60));
	} else {
		snprintf(buf, size, "%d d %d h", (int)(s / 86400), (int)(s % 86400 / 3600));
	}
}

/* The value of "name=" in an event detail. */
static void field(const char *detail, const char *name, char *out, size_t size)
{
	char key[12];
	const char *p;

	snprintf(key, sizeof(key), "%s=", name);
	p = strstr(detail, key);
	out[0] = '\0';
	if (p != NULL && (p == detail || p[-1] == ' ')) {
		p += strlen(key);
		snprintf(out, size, "%.*s", (int)strcspn(p, " "), p);
	}
}

/* Two lines: what, then when ("... - still on", "... (5 min 0 s, nexus restarted)"). */
static void period_text(const struct implab_period *p, char *buf, size_t size)
{
	char a[24], b[24], d[24], what[128], v[24], q[24];
	char name[IMPLAB_RECORD_NAME_MAX + 1];

	switch (p->type) {
	case IMPLAB_PERIOD_ERROR: {
		/* The code of the event (its column; for older lines taken from "code=" in the detail). */
		field(p->detail, "sensor", q, sizeof(q));
		snprintf(what, sizeof(what), IMPLAB_CODE_FMT " %s (%s)", IMPLAB_CODE_ARG(p->result),
			 implab_error_text(p->result), q);
		break;
	}
	case IMPLAB_PERIOD_WARNING:
		field(p->detail, "q", q, sizeof(q));
		field(p->detail, "value", v, sizeof(v));
		implab_quantity_name(q, name, sizeof(name));
		snprintf(what, sizeof(what), "%s %s, value %s", name, strstr(p->detail, " max") != NULL ? "> max" : "< min",
			 v);
		break;
	case IMPLAB_PERIOD_NO_DATA:
		snprintf(what, sizeof(what), "No data");
		break;
	default:
		snprintf(what, sizeof(what), "Offline");
		break;
	}
	when_text(&p->begin, a, sizeof(a));
	if (p->how == IMPLAB_PERIOD_STILL_ON) {
		snprintf(buf, size, "%s\n  %s - still on", what, a);
		return;
	}
	if (p->end.month == p->begin.month && p->end.day == p->begin.day) {
		snprintf(b, sizeof(b), "%02u:%02u:%02u", p->end.hour, p->end.minute, p->end.second);
	} else {
		when_text(&p->end, b, sizeof(b));
	}
	duration_text(implab_datetime_seconds(&p->end) - implab_datetime_seconds(&p->begin), d, sizeof(d));
	snprintf(buf, size, "%s\n  %s - %s (%s%s)", what, a, b, d,
		 p->how == IMPLAB_PERIOD_RESTART	 ? ", Imp Nexus restarted"
		 : p->how == IMPLAB_PERIOD_REPLACED ? ", another error"
						    : "");
}

static void on_filter(lv_event_t *e)
{
	lv_obj_t *m = lv_event_get_target_obj(e);

	filter = (uint8_t)MIN(lv_buttonmatrix_get_selected_button(m), ARRAY_SIZE(filter_kinds) - 1);
	read_page(true);
	update(); /* at once, not at the next second */
}

static void on_newest(lv_event_t *e)
{
	ARG_UNUSED(e);
	read_page(true);
	update(); /* at once, not at the next second */
}

static void on_older(lv_event_t *e)
{
	ARG_UNUSED(e);
	page_pos = ui_read.pos;
	read_page(false);
	update(); /* at once, not at the next second */
}

static void update(void)
{
	char text[256];

	if (status_label == NULL) {
		return;
	}
	start_if_wanted();
	if (want_read || shown || !implab_storage_read_done(&ui_read)) {
		return; /* waiting for the card thread */
	}
	shown = true;
	if (ui_read.result == -ENODEV) {
		lv_label_set_text(status_label, "No card: the history is on the SD card");
	} else if (ui_read.result < 0 && ui_read.result != -ENOENT) {
		lv_label_set_text_fmt(status_label, LV_SYMBOL_WARNING " Card error %d", ui_read.result);
	} else if (page_n == 0) {
		lv_label_set_text(status_label, page_pos < 0 ? "Nothing in the history" : "Nothing older");
	} else {
		lv_label_set_text(status_label, "");
	}
	for (int i = 0; i < ROWS; i++) {
		if (i < page_n) {
			period_text(&m->page[i], text, sizeof(text));
			lv_label_set_text(rows[i], text);
		}
		lv_obj_set_hidden(rows[i], i >= page_n);
	}
	/* The start of the file reached: nothing older. */
	lv_obj_set_state(older_button, LV_STATE_DISABLED, ui_read.result < 0 || ui_read.pos == 0 || page_n < ROWS);
	lv_obj_set_state(newest_button, LV_STATE_DISABLED, page_pos < 0); /* already the newest page */
}

static void create(lv_obj_t *scr)
{
	struct implab_node node;
	char title[IMPLAB_NODE_NAME_MAX + 12] = "History";

	status_label = NULL;
	shown = false; /* nothing in the shared memory until this screen's first reading is done */
	if (implab_nodes_get(ui_node_selected(), &node) == 0) {
		snprintf(title, sizeof(title), "%s: history", node.name);
	}
	ui_status_bar(scr, title, UI_SCREEN_NODE);
	lv_obj_t *area = ui_content(scr);

	lv_obj_set_flex_flow(area, LV_FLEX_FLOW_COLUMN);
	/* [<] [All | Warnings | Errors] [>]: everything at the top, nothing to scroll for. */
	lv_obj_t *top = ui_row(area);

	older_button = ui_button(top, LV_SYMBOL_LEFT, UI_TOUCH_MIN, 44, on_older, NULL);
	lv_obj_t *m = lv_buttonmatrix_create(top);

	lv_buttonmatrix_set_map(m, filters);
	lv_buttonmatrix_set_button_ctrl_all(m, LV_BUTTONMATRIX_CTRL_CHECKABLE);
	lv_buttonmatrix_set_one_checked(m, true);
	lv_buttonmatrix_set_button_ctrl(m, filter, LV_BUTTONMATRIX_CTRL_CHECKED);
	lv_obj_set_height(m, 44);
	lv_obj_set_flex_grow(m, 1);
	lv_obj_add_event_cb(m, on_filter, LV_EVENT_VALUE_CHANGED, NULL);
	newest_button = ui_button(top, LV_SYMBOL_RIGHT, UI_TOUCH_MIN, 44, on_newest, NULL);

	status_label = lv_label_create(area);
	lv_label_set_text(status_label, "");
	for (int i = 0; i < ROWS; i++) {
		rows[i] = lv_label_create(area);
		lv_obj_set_width(rows[i], LV_PCT(100));
		lv_label_set_text(rows[i], "");
		lv_obj_set_hidden(rows[i], true);
	}
	read_page(true);
	update();
}

const struct ui_screen ui_screen_node_history = {
	.create = create,
	.update = update,
};
