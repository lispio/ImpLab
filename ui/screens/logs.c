/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Logs screen: events or log lines, newest first.
 *
 *   [<] [ Events | Log | Security ] [>]        < older, > back to the newest
 *
 * Security is the security log in the nexus's flash (ui/screens/seclog.c, its own screen with the same tabs).
 *   11-25 12:30:01  warning E1401 node=1 q=temperature limit=max value=25.31
 *   ...
 *
 * With a card in use, every page is read from the card (IMPLAB/EVENTS.CSV; IMPLAB/LOG/LOG0.LOG, then the
 * older files LOG1.LOG ...) by the card thread while the screen keeps running; the newest page is read
 * again every few seconds. Without a card, the latest entries kept in RAM (lib/events). The page is in the
 * memory the screens share (ui_screen_mem, request ui_read), so a screen left during a reading leaves
 * nothing behind.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/errors.h>
#include <implab/events.h>
#include <implab/storage.h>

#include "../ui_internal.h"

/* Text shown at once; LVGL keeps a copy in its pool, so it is kept small. */
#define TEXT_MAX      1024
#define EVENTS_PAGE   10
#define LOG_PAGE      6
#define LOG_LINE_MAX  120 /* longer log lines are cut on the screen */
#define REFRESH_S     5   /* the newest page from the card */

#if defined(CONFIG_IMPLAB_STORAGE_LOG_FILES)
#define LOG_FILES CONFIG_IMPLAB_STORAGE_LOG_FILES
#else
#define LOG_FILES 1 /* no card on this build */
#endif

#if defined(CONFIG_IMPLAB_SECLOG)
static const char *const views[] = {"Events", "Log", "Security", ""};
#else
static const char *const views[] = {"Events", "Log", ""};
#endif

/* In the memory the screens share (ui_internal.h). */
struct logs_mem {
	char page[TEXT_MAX]; /* filled in the card thread while a reading runs */
	char text[TEXT_MAX]; /* without a card: the entries in RAM */
};
BUILD_ASSERT(sizeof(struct logs_mem) <= sizeof(ui_screen_mem));
static struct logs_mem *const m = (struct logs_mem *)ui_screen_mem;
static size_t page_len;
static int page_lines;
static bool on_line(const char *line, void *user);
static void update(void);
static char path[24];

static bool show_log;
static int log_file;     /* LOG<n>.LOG being read */
static int64_t page_pos; /* where this page starts (-1: the newest) */
static bool want_read;
static bool shown;
static int64_t read_at;  /* uptime of the last reading of the newest page */
static lv_obj_t *text_label;
static lv_obj_t *older_button;
static lv_obj_t *newest_button;

static bool on_line(const char *line, void *user)
{
	int max = show_log ? LOG_PAGE : EVENTS_PAGE;
	int n = 0;

	ARG_UNUSED(user);
	if (show_log) {
		n = snprintf(&m->page[page_len], sizeof(m->page) - page_len, "%s%.*s", page_lines > 0 ? "\n" : "", LOG_LINE_MAX,
			     line);
	} else {
		struct implab_event_rec ev;

		if (implab_event_parse(line, &ev) != 0) {
			return true; /* the header or a damaged line */
		}
		n = snprintf(&m->page[page_len], sizeof(m->page) - page_len,
			     "%s%02u-%02u %02u:%02u:%02u%s  %s " IMPLAB_CODE_FMT " %s", page_lines > 0 ? "\n" : "",
			     ev.time.month, ev.time.day, ev.time.hour, ev.time.minute, ev.time.second,
			     ev.time_uncertain ? " U" : "", implab_event_name(ev.code), IMPLAB_CODE_ARG(ev.result), ev.detail);
	}
	if (n > 0 && page_len + n < sizeof(m->page)) {
		page_len += n;
		page_lines++;
	}
	return page_lines < max && page_len + LOG_LINE_MAX + 40 < sizeof(m->page);
}

static void read_page(bool newest)
{
	if (newest) {
		page_pos = -1;
		log_file = 0;
	}
	want_read = true;
}

static void start_if_wanted(void)
{
	if (!want_read || !implab_storage_read_done(&ui_read)) {
		return;
	}
	page_len = 0;
	page_lines = 0;
	m->page[0] = '\0';
	if (show_log) {
		snprintf(path, sizeof(path), "IMPLAB/LOG/LOG%d.LOG", log_file);
	} else {
		snprintf(path, sizeof(path), "IMPLAB/EVENTS.CSV");
	}
	ui_read.path = path;
	ui_read.line = on_line;
	ui_read.user = NULL;
	ui_read.pos = page_pos;
	if (implab_storage_read_start(&ui_read) == 0) {
		want_read = false;
		shown = false;
		read_at = k_uptime_get();
	}
}

/* Without a card: the latest entries from RAM. */
static void show_ram(void)
{
	char *text = m->text;
	size_t n;

	snprintf(text, TEXT_MAX, "No card: recent entries from memory\n");
	n = strlen(text);
	if ((show_log ? implab_log_recent(&text[n], TEXT_MAX - n) : implab_events_recent(&text[n], TEXT_MAX - n)) ==
	    0) {
		snprintf(&text[n], TEXT_MAX - n, "%s", show_log ? "No log lines yet." : "No events yet.");
	}
	if (strcmp(lv_label_get_text(text_label), text) != 0) {
		lv_label_set_text(text_label, text);
	}
	lv_obj_set_state(older_button, LV_STATE_DISABLED, true);
	lv_obj_set_state(newest_button, LV_STATE_DISABLED, true);
}

static void update(void)
{
	if (text_label == NULL) {
		return;
	}
	if (shown && ui_read.result == -ENODEV) {
		show_ram(); /* no card: the RAM entries as they come */
	}
	/* The newest page (and, without a card, whether one is in use now) is read again now and then, so new entries come up. */
	if (page_pos < 0 && log_file == 0 && shown && k_uptime_get() - read_at >= REFRESH_S * 1000) {
		want_read = true;
	}
	start_if_wanted();
	if (want_read || shown || !implab_storage_read_done(&ui_read)) {
		return;
	}
	shown = true;
	if (ui_read.result == -ENODEV) {
		show_ram();
		return;
	}
	if (ui_read.result < 0 && ui_read.result != -ENOENT) {
		lv_label_set_text_fmt(text_label, LV_SYMBOL_WARNING " Card error %d", ui_read.result);
	} else if (page_lines == 0) {
		lv_label_set_text(text_label, page_pos < 0 && log_file == 0 ? "Nothing yet" : "Nothing older");
	} else if (strcmp(lv_label_get_text(text_label), m->page) != 0) {
		lv_label_set_text(text_label, m->page);
	}
	/* Older: before this page, or in the next older log file. */
	bool older = ui_read.result >= 0 && (ui_read.pos > 0 || (show_log && log_file + 1 < LOG_FILES));

	lv_obj_set_state(older_button, LV_STATE_DISABLED, !older);
	lv_obj_set_state(newest_button, LV_STATE_DISABLED, page_pos < 0 && log_file == 0);
}

void ui_logs_view(bool log)
{
	show_log = log;
}

static void on_view(lv_event_t *e)
{
	uint32_t view = lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e));

	if (view == 2) {
		ui_show_later(UI_SCREEN_SECLOG); /* the Security tab */
		return;
	}
	show_log = view == 1;
	read_page(true);
	update(); /* at once, not at the next second */
}

static void on_older(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (ui_read.pos > 0) {
		page_pos = ui_read.pos;
	} else if (show_log) {
		log_file++; /* the start of this file: the next older file, from its end */
		page_pos = -1;
	}
	read_page(false);
	update(); /* at once, not at the next second */
}

static void on_newest(lv_event_t *e)
{
	ARG_UNUSED(e);
	read_page(true);
	update(); /* at once, not at the next second */
}

static void create(lv_obj_t *scr)
{
	text_label = NULL;
	shown = false; /* nothing in the shared memory until this screen's first reading is done */
	ui_status_bar(scr, "Logs", UI_SCREEN_SETTINGS_DEVICE);

	lv_obj_t *area = ui_content(scr);

	lv_obj_set_flex_flow(area, LV_FLEX_FLOW_COLUMN);
	lv_obj_t *top = ui_row(area);

	older_button = ui_button(top, LV_SYMBOL_LEFT, UI_TOUCH_MIN, 44, on_older, NULL);
	lv_obj_t *m = lv_buttonmatrix_create(top);

	lv_buttonmatrix_set_map(m, views);
	lv_buttonmatrix_set_button_ctrl_all(m, LV_BUTTONMATRIX_CTRL_CHECKABLE);
	lv_buttonmatrix_set_one_checked(m, true);
	lv_buttonmatrix_set_button_ctrl(m, show_log ? 1 : 0, LV_BUTTONMATRIX_CTRL_CHECKED);
	lv_obj_set_height(m, 44);
	lv_obj_set_flex_grow(m, 1);
	lv_obj_add_event_cb(m, on_view, LV_EVENT_VALUE_CHANGED, NULL);
	newest_button = ui_button(top, LV_SYMBOL_RIGHT, UI_TOUCH_MIN, 44, on_newest, NULL);

	text_label = lv_label_create(area);
	lv_obj_set_width(text_label, LV_PCT(100));
	lv_label_set_long_mode(text_label, LV_LABEL_LONG_MODE_WRAP);
	lv_label_set_text(text_label, "Reading the card...");
	read_page(true);
	update();
}

const struct ui_screen ui_screen_logs = {
	.create = create,
	.update = update,
};
