/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Date & time screen: the user types the local date and time (of the time zone shown, Settings -> Time
 * zone) to the minute on a number keypad, like on a printer:
 * digits fill "YYYY-MM-DD HH:MM" in order, the separators are skipped. Save is enabled only for a complete,
 * valid date and sets the clock with seconds = 00, so pressing Save at the full minute of a reference clock
 * gives about one second accuracy; from then on the clock counts seconds itself. Back leaves the clock
 * unchanged.
 *
 * The keypad is one LVGL object (button matrix) with its keys in a constant table, so it costs little RAM;
 * the same keypad can serve other number entries later (PIN, thresholds).
 */

#include <string.h>

#include <zephyr/kernel.h>

#include <implab/clock.h>
#include <implab/events.h>

#include "../ui_internal.h"

#define DIGITS 12 /* YYYYMMDDHHMM */

static const char *const keys[] = {
	"1", "2", "3", "\n",
	"4", "5", "6", "\n",
	"7", "8", "9", "\n",
	LV_SYMBOL_BACKSPACE, "0", "C", "",
};

static char digits[DIGITS];
static int count;
static lv_obj_t *value_label;
static lv_obj_t *error_label;
static lv_obj_t *save_button;

/* Number made of @p n typed digits starting at @p at. */
static int number(int at, int n)
{
	int v = 0;

	for (int i = at; i < at + n; i++) {
		v = v * 10 + (digits[i] - '0');
	}
	return v;
}

static void typed_datetime(struct implab_datetime *dt)
{
	*dt = (struct implab_datetime){
		.year = number(0, 4),
		.month = number(4, 2),
		.day = number(6, 2),
		.hour = number(8, 2),
		.minute = number(10, 2),
		.second = 0,
	};
}

/* Show the typed digits in the "YYYY-MM-DD / HH:MM" pattern and enable Save for a valid date. */
static void refresh(void)
{
	static const char pattern[] = "____-__-__\n__:__";
	char text[sizeof(pattern)];
	int next = 0;

	memcpy(text, pattern, sizeof(pattern));
	for (size_t i = 0; i < sizeof(pattern) - 1 && next < count; i++) {
		if (text[i] == '_') {
			text[i] = digits[next++];
		}
	}
	lv_label_set_text(value_label, text);

	struct implab_datetime dt;
	bool valid = false;

	if (count == DIGITS) {
		typed_datetime(&dt);
		valid = implab_datetime_is_valid(&dt);
	}
	lv_obj_set_hidden(error_label, count < DIGITS || valid);
	lv_obj_set_state(save_button, LV_STATE_DISABLED, !valid);
}

static void on_key(lv_event_t *e)
{
	lv_obj_t *keypad = lv_event_get_target_obj(e);
	const char *key = lv_buttonmatrix_get_button_text(keypad, lv_buttonmatrix_get_selected_button(keypad));

	if (key == NULL) {
		return;
	}
	if (strcmp(key, LV_SYMBOL_BACKSPACE) == 0) {
		if (count > 0) {
			count--;
		}
	} else if (strcmp(key, "C") == 0) {
		count = 0;
	} else if (count < DIGITS) {
		digits[count++] = key[0];
	}
	refresh();
}

/* Navigation back Home is attached by ui_nav_button(); this only sets the clock. */
static void on_save(lv_event_t *e)
{
	ARG_UNUSED(e);
	struct implab_datetime dt;

	typed_datetime(&dt);
	if (implab_clock_set(&dt) == 0) {
		/* With the uptime, readings stored with flag U (time uncertain) can be placed later. */
		implab_event(IMPLAB_EVENT_TIME_SET, "by=user uptime=%u", (unsigned int)(k_uptime_get() / 1000));
	}
}

static void create(lv_obj_t *scr)
{
	ui_status_bar(scr, "Date & time", UI_SCREEN_SETTINGS_TIME);

	lv_obj_t *area = ui_content(scr);

	/* Left: the typed value, the error and Save. Right: the keypad (3 x 4 keys, about 70 x 56 px). */
	lv_obj_t *left = lv_obj_create(area);

	lv_obj_remove_style_all(left);
	lv_obj_set_size(left, LV_HOR_RES - 3 * UI_GAP - 232, LV_PCT(100));
	lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_gap(left, UI_GAP, 0);

	value_label = lv_label_create(left);
	lv_obj_set_style_text_font(value_label, &implab_value_36, 0);

	/* The time is typed as local time of this time zone. */
	lv_obj_t *zone_label = lv_label_create(left);
	int offset;
	enum implab_dst dst;
	char zone[32] = "Local time, ";

	implab_clock_zone(&offset, &dst);
	ui_zone_text(&zone[12], sizeof(zone) - 12, offset, dst);
	lv_label_set_text(zone_label, zone);

	error_label = lv_label_create(left);
	lv_obj_set_style_text_color(error_label, lv_palette_main(LV_PALETTE_RED), 0);
	lv_label_set_text(error_label, LV_SYMBOL_WARNING " Invalid date");

	/* Pushes Save to the bottom of the column. */
	lv_obj_t *space = lv_obj_create(left);

	lv_obj_remove_style_all(space);
	lv_obj_set_flex_grow(space, 1);

	save_button = ui_nav_button(left, LV_SYMBOL_OK "  Save", UI_SCREEN_HOME);
	lv_obj_add_event_cb(save_button, on_save, LV_EVENT_CLICKED, NULL);

	lv_obj_t *keypad = lv_buttonmatrix_create(area);

	lv_buttonmatrix_set_map(keypad, keys);
	/*
	 * One digit per press, also when the key is held: LVGL repeats held keys, and a press during a short
	 * stop of drawing (SD card use) looked like a long press and typed the digit many times.
	 */
	lv_buttonmatrix_set_button_ctrl_all(keypad, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
	lv_obj_set_size(keypad, 232, LV_PCT(100));
	lv_obj_set_style_text_font(keypad, &lv_font_montserrat_24, LV_PART_ITEMS);
	lv_obj_add_event_cb(keypad, on_key, LV_EVENT_VALUE_CHANGED, NULL);

	count = 0;
	refresh();
}

const struct ui_screen ui_screen_datetime = {
	.create = create,
	.update = NULL,
};
