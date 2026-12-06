/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Security log: the Security tab of Logs (the same tabs on top; Events or Log go back to Logs), without the PIN like
 * Logs: the entries kept in the nexus's flash
 * (include/implab/seclog.h), newest first, with their numbers, so a missing number shows. Read from flash,
 * so it works without a card too. Read only: nothing here changes or deletes the log.
 *
 *   [<] [ Events | Log | Security ] [>]           < older, > back to the newest
 *   Kept #116-#243 (128 newest)
 *   #243  12-01 14:05:12  pin_wrong E6901 attempt=1 by=web ip=192.168.0.23
 *   #242  12-01 14:02:40  web_login ip=192.168.0.23
 *   ...
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/errors.h>
#include <implab/events.h>
#if defined(CONFIG_IMPLAB_SECLOG)
#include <implab/seclog.h>
#endif

#include "../ui_internal.h"

#define PAGE     10
#define TEXT_MAX 1100 /* 10 entries of about 100 characters */

/* In the memory the screens share (ui_internal.h). */
struct seclog_mem {
	char text[TEXT_MAX];
};
BUILD_ASSERT(sizeof(struct seclog_mem) <= sizeof(ui_screen_mem));
static struct seclog_mem *const m = (struct seclog_mem *)ui_screen_mem;

static lv_obj_t *range_label;
static lv_obj_t *text_label;
static lv_obj_t *older_button;
static lv_obj_t *newest_button;
static uint32_t top; /* the newest entry on the page, 0 = the newest of all */
static uint32_t bottom; /* the oldest entry on the page */
/* What the page was made for: read from flash again only when one of them changes. */
static uint32_t shown_next;
static uint32_t shown_top;
static bool shown;

static void set_text(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0) {
		lv_label_set_text(label, text);
	}
}

#if defined(CONFIG_IMPLAB_SECLOG)
static void update(void)
{
	char range[64];
	struct implab_seclog_entry e;
	uint32_t next = implab_seclog_next_seq();
	uint32_t first = next > CONFIG_IMPLAB_SECLOG_ENTRIES ? next - CONFIG_IMPLAB_SECLOG_ENTRIES : 1;
	uint32_t from = top == 0 || top >= next ? next - 1 : top;
	size_t len = 0;
	int entries = 0;

	if (text_label == NULL) {
		return;
	}
	if (shown && next == shown_next && top == shown_top) {
		return; /* no new entry, the same page */
	}
	shown = true;
	shown_next = next;
	shown_top = top;
	if (next <= 1) {
		snprintf(range, sizeof(range), "Nothing yet");
	} else {
		snprintf(range, sizeof(range), "Kept #%u-#%u (%d newest)", (unsigned int)first, (unsigned int)(next - 1),
			 CONFIG_IMPLAB_SECLOG_ENTRIES);
	}
	if (implab_seclog_format_newer()) {
		len = snprintf(m->text, TEXT_MAX, LV_SYMBOL_WARNING " Security log of a newer firmware: kept, not written");
	} else {
		m->text[0] = '\0';
	}
	bottom = from;
	for (uint32_t seq = from; seq >= first && seq > 0 && entries < PAGE; seq--) {
		if (implab_seclog_get(seq, &e) != 0) {
			continue;
		}
		int n = snprintf(&m->text[len], TEXT_MAX - len, "%s#%u  %02u-%02u %02u:%02u:%02u%s  %s " IMPLAB_CODE_FMT " %s",
				 len > 0 ? "\n" : "", (unsigned int)e.seq, e.ev.time.month, e.ev.time.day, e.ev.time.hour,
				 e.ev.time.minute, e.ev.time.second, e.ev.time_uncertain ? " U" : "",
				 implab_event_name(e.ev.code), IMPLAB_CODE_ARG(e.ev.result), e.ev.detail);

		if (n < 0 || len + n >= TEXT_MAX) {
			break;
		}
		len += n;
		entries++;
		bottom = seq;
	}
	set_text(range_label, range);
	set_text(text_label, len > 0 ? m->text : "");
	lv_obj_set_state(older_button, LV_STATE_DISABLED, next <= 1 || bottom <= first);
	lv_obj_set_state(newest_button, LV_STATE_DISABLED, top == 0);
}
#else
static void update(void)
{
}
#endif

static void on_older(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (bottom > 1) {
		top = bottom - 1;
	}
	update(); /* at once, not at the next second */
}

static void on_newest(lv_event_t *e)
{
	ARG_UNUSED(e);
	top = 0;
	update();
}

static const char *const views[] = {"Events", "Log", "Security", ""};

/* Events or Log: back to Logs with that tab. */
static void on_view(lv_event_t *e)
{
	uint32_t view = lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e));

	if (view < 2) {
		ui_logs_view(view == 1);
		ui_show_later(UI_SCREEN_LOGS);
	}
}

static void create(lv_obj_t *scr)
{
	text_label = NULL;
	top = 0;
	shown = false;
	ui_status_bar(scr, "Logs", UI_SCREEN_SETTINGS_DEVICE);

	lv_obj_t *area = ui_content(scr);

	lv_obj_set_flex_flow(area, LV_FLEX_FLOW_COLUMN);
	lv_obj_t *row = ui_row(area);

	older_button = ui_button(row, LV_SYMBOL_LEFT, UI_TOUCH_MIN, 44, on_older, NULL);
	lv_obj_t *tabs = lv_buttonmatrix_create(row);

	lv_buttonmatrix_set_map(tabs, views);
	lv_buttonmatrix_set_button_ctrl_all(tabs, LV_BUTTONMATRIX_CTRL_CHECKABLE);
	lv_buttonmatrix_set_one_checked(tabs, true);
	lv_buttonmatrix_set_button_ctrl(tabs, 2, LV_BUTTONMATRIX_CTRL_CHECKED);
	lv_obj_set_height(tabs, 44);
	lv_obj_set_flex_grow(tabs, 1);
	lv_obj_add_event_cb(tabs, on_view, LV_EVENT_VALUE_CHANGED, NULL);
	newest_button = ui_button(row, LV_SYMBOL_RIGHT, UI_TOUCH_MIN, 44, on_newest, NULL);
	range_label = lv_label_create(area);
	lv_label_set_text(range_label, "");

	text_label = lv_label_create(area);
	lv_obj_set_width(text_label, LV_PCT(100));
	lv_label_set_long_mode(text_label, LV_LABEL_LONG_MODE_WRAP);
#if defined(CONFIG_IMPLAB_SECLOG)
	lv_label_set_text(text_label, "");
	update();
#else
	lv_label_set_text(text_label, "No security log in this firmware");
	lv_obj_set_state(older_button, LV_STATE_DISABLED, true);
	lv_obj_set_state(newest_button, LV_STATE_DISABLED, true);
#endif
}

const struct ui_screen ui_screen_seclog = {
	.create = create,
	.update = update,
};
