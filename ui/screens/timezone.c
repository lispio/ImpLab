/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Time zone screen (protected by the PIN): the offset from UTC in hours (- / +) plus :00, :30 or :45
 * minutes (e.g. India +05:30, Nepal +05:45, Newfoundland -03:30) and the daylight saving time rule. The clock counts UTC; the screen and the files on the card show local time with its
 * offset (include/implab/clock.h). Saved with Save.
 */

#include <stdio.h>
#include <stdlib.h>

#include <zephyr/sys/util.h>

#include <implab/clock.h>
#include <implab/config.h>

#include "../ui_internal.h"

static const char *const rules[] = {"None", "EU", "US", ""};
static const char *const minute_keys[] = {":00", ":30", ":45", ""};
static const int minute_values[] = {0, 30, 45};

static int hours;   /* -12..14 */
static int minutes; /* index into minute_values */
static enum implab_dst dst;
static lv_obj_t *offset_label;
static lv_obj_t *minutes_matrix;

/* -03:30 is -(3 h 30 min): the minutes count in the direction of the hours. */
static int offset_of(int h, int m)
{
	return h * 60 + (h < 0 ? -minute_values[m] : minute_values[m]);
}

void ui_zone_text(char *text, size_t size, int offset_min, enum implab_dst rule)
{
	int off = abs(offset_min);

	snprintf(text, size, "UTC%c%02d:%02d%s%s", offset_min < 0 ? '-' : '+', off / 60, off % 60,
		 rule == IMPLAB_DST_NONE ? "" : " ", rule == IMPLAB_DST_NONE ? "" : rules[rule]);
}

static void show(void)
{
	char text[24];

	ui_zone_text(text, sizeof(text), offset_of(hours, minutes), IMPLAB_DST_NONE);
	lv_label_set_text(offset_label, text);
}

static void on_step(lv_event_t *e)
{
	int step = (int)(intptr_t)lv_event_get_user_data(e);
	int h = hours + step;

	if (implab_clock_offset_is_valid(offset_of(h, minutes))) {
		hours = h;
	} else if (implab_clock_offset_is_valid(offset_of(h, 0))) {
		/* e.g. +14:30 does not exist: +14:00 */
		hours = h;
		minutes = 0;
		lv_buttonmatrix_set_button_ctrl(minutes_matrix, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
	}
	show();
}

static void on_minutes(lv_event_t *e)
{
	int m = (int)lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e));

	if (m >= 0 && m < (int)ARRAY_SIZE(minute_values) && implab_clock_offset_is_valid(offset_of(hours, m))) {
		minutes = m;
	} else {
		lv_buttonmatrix_set_button_ctrl(minutes_matrix, minutes, LV_BUTTONMATRIX_CTRL_CHECKED);
	}
	show();
}

static void on_rule(lv_event_t *e)
{
	lv_obj_t *obj = lv_event_get_target_obj(e);

	dst = (enum implab_dst)lv_buttonmatrix_get_selected_button(obj);
}

static void on_save(lv_event_t *e)
{
	ARG_UNUSED(e);
	ui_saved(implab_config_set_zone(offset_of(hours, minutes), dst));
}

/* One row of choices, one of them checked. */
static lv_obj_t *choice(lv_obj_t *parent, const char *const *map, int checked, int32_t width, lv_event_cb_t cb)
{
	lv_obj_t *m = lv_buttonmatrix_create(parent);

	lv_buttonmatrix_set_map(m, map);
	lv_buttonmatrix_set_button_ctrl_all(m, LV_BUTTONMATRIX_CTRL_CHECKABLE | LV_BUTTONMATRIX_CTRL_NO_REPEAT);
	lv_buttonmatrix_set_one_checked(m, true);
	lv_buttonmatrix_set_button_ctrl(m, checked, LV_BUTTONMATRIX_CTRL_CHECKED);
	lv_obj_set_size(m, width, UI_TOUCH_MIN);
	lv_obj_set_style_pad_all(m, 4, 0);
	lv_obj_add_event_cb(m, cb, LV_EVENT_VALUE_CHANGED, NULL);
	return m;
}

static void step_button(lv_obj_t *parent, const char *text, int step)
{
	lv_obj_t *b = ui_button(parent, text, UI_TOUCH_MIN + 16, UI_TOUCH_MIN, on_step, (void *)(intptr_t)step);

	lv_obj_set_style_text_font(b, &lv_font_montserrat_24, 0);
}

static void create(lv_obj_t *scr)
{
	int offset;

	implab_clock_zone(&offset, &dst);
	hours = offset / 60; /* towards zero: -210 min = -3 h and 30 min */
	minutes = 0;
	for (int m = 1; m < (int)ARRAY_SIZE(minute_values); m++) {
		if (abs(offset % 60) == minute_values[m]) {
			minutes = m;
		}
	}
	ui_status_bar(scr, "Time zone", UI_SCREEN_SETTINGS_TIME);

	lv_obj_t *area = ui_content(scr);

	/* - UTC+01:00 + (1 hour per press), then the minutes :00 / :30 / :45 in the same row. */
	step_button(area, LV_SYMBOL_MINUS, -1);
	offset_label = lv_label_create(area);
	lv_obj_set_style_text_font(offset_label, &lv_font_montserrat_24, 0);
	lv_obj_set_width(offset_label, 140);
	lv_obj_set_style_text_align(offset_label, LV_TEXT_ALIGN_CENTER, 0);
	step_button(area, LV_SYMBOL_PLUS, 1);
	minutes_matrix = choice(area, minute_keys, minutes,
				LV_HOR_RES - 2 * UI_GAP - 2 * (UI_TOUCH_MIN + 16) - 140 - 3 * UI_GAP, on_minutes);

	lv_obj_t *title = lv_label_create(area);

	lv_obj_set_width(title, LV_PCT(100));
	lv_label_set_text(title, "Daylight saving time");
	choice(area, rules, dst, LV_PCT(100), on_rule);

	lv_obj_t *save = ui_nav_button(area, LV_SYMBOL_OK "  Save", UI_SCREEN_SETTINGS_TIME);

	lv_obj_add_event_cb(save, on_save, LV_EVENT_CLICKED, NULL);
	show();
}

const struct ui_screen ui_screen_timezone = {
	.create = create,
	.update = NULL,
};
