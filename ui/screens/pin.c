/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * PIN screens (include/implab/pin.h), with the number keypad of the Date & time screen; digits are shown
 * as "*".
 *
 *  - Unlock (UI_SCREEN_PIN_UNLOCK): enter the PIN before a protected screen. A wrong PIN shows
 *    "Wrong PIN"; while attempts wait, the time left is shown and the keypad is disabled.
 *  - PIN (UI_SCREEN_PIN): a new PIN twice (4-8 digits), then saved; with a PIN set also "Remove PIN".
 *    The current PIN was entered on the way here (protected screen).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/pin.h>

#include "../ui_internal.h"

static const char *const keys[] = {
	"1", "2", "3", "\n",
	"4", "5", "6", "\n",
	"7", "8", "9", "\n",
	LV_SYMBOL_BACKSPACE, "0", LV_SYMBOL_OK, "",
};

static bool unlock_mode;
static char typed[IMPLAB_PIN_MAX + 1];
static char first[IMPLAB_PIN_MAX + 1]; /* new PIN, first entry */
static lv_obj_t *prompt_label;
static lv_obj_t *dots_label;
static lv_obj_t *message_label;
static lv_obj_t *keypad;

static void clear(char *s, size_t n)
{
	memset(s, 0, n);
}

static void show_message(const char *text, bool error)
{
	lv_obj_set_style_text_color(message_label,
				    error ? lv_palette_main(LV_PALETTE_RED) : lv_color_black(), 0);
	lv_label_set_text(message_label, text);
}

static void refresh(void)
{
	char dots[2 * IMPLAB_PIN_MAX + 1] = "";
	size_t n = strlen(typed);

	for (size_t i = 0; i < n; i++) {
		strcat(dots, "* ");
	}
	lv_label_set_text(dots_label, dots);
	if (unlock_mode) {
		lv_label_set_text(prompt_label, "Enter PIN");
	} else {
		lv_label_set_text(prompt_label, first[0] == '\0' ? "New PIN (4-8 digits)" : "Repeat the new PIN");
	}
}

static void entered(void)
{
	if (unlock_mode) {
		int ret = implab_pin_check(typed);

		clear(typed, sizeof(typed));
		if (ret == 0) {
			ui_show_later(ui_unlocked());
			return;
		}
		show_message(ret == -EBUSY ? "" : LV_SYMBOL_WARNING " Wrong PIN", true);
	} else if (!implab_pin_is_valid(typed)) {
		show_message(LV_SYMBOL_WARNING " 4 to 8 digits", true);
	} else if (first[0] == '\0') {
		strcpy(first, typed);
		clear(typed, sizeof(typed));
		show_message("", false);
	} else if (strcmp(first, typed) != 0) {
		clear(first, sizeof(first));
		clear(typed, sizeof(typed));
		show_message(LV_SYMBOL_WARNING " The PINs differ, again", true);
	} else {
		int ret = implab_pin_set(typed);

		clear(first, sizeof(first));
		clear(typed, sizeof(typed));
		if (ret == 0) {
			ui_unlocked(); /* the user just chose it */
			ui_show_later(UI_SCREEN_SETTINGS_SECURITY);
			return;
		}
		ui_saved(ret);
		show_message("", false);
	}
	refresh();
}

static void on_key(lv_event_t *e)
{
	lv_obj_t *obj = lv_event_get_target_obj(e);
	const char *key = lv_buttonmatrix_get_button_text(obj, lv_buttonmatrix_get_selected_button(obj));
	size_t n = strlen(typed);

	if (key == NULL) {
		return;
	}
	if (strcmp(key, LV_SYMBOL_BACKSPACE) == 0) {
		if (n > 0) {
			typed[n - 1] = '\0';
		}
	} else if (strcmp(key, LV_SYMBOL_OK) == 0) {
		entered();
		return;
	} else if (n < IMPLAB_PIN_MAX) {
		typed[n] = key[0];
	}
	refresh();
}

static void on_remove(lv_event_t *e)
{
	ARG_UNUSED(e);
	ui_saved(implab_pin_remove()); /* not removed: the PIN stays */
	ui_show_later(UI_SCREEN_SETTINGS_SECURITY);
}

static void create_screen(lv_obj_t *scr, bool unlock)
{
	unlock_mode = unlock;
	clear(typed, sizeof(typed));
	clear(first, sizeof(first));
	ui_status_bar(scr, unlock ? "PIN" : "Set PIN", unlock ? UI_SCREEN_SETTINGS : UI_SCREEN_SETTINGS_SECURITY);

	lv_obj_t *area = ui_content(scr);

	/* Left: what to type, the digits as "*", messages. Right: the keypad (as on the Date & time screen). */
	lv_obj_t *left = lv_obj_create(area);

	lv_obj_remove_style_all(left);
	lv_obj_set_size(left, LV_HOR_RES - 3 * UI_GAP - 232, LV_PCT(100));
	lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_gap(left, UI_GAP, 0);

	prompt_label = lv_label_create(left);
	dots_label = lv_label_create(left);
	lv_obj_set_style_text_font(dots_label, &lv_font_montserrat_24, 0);
	message_label = lv_label_create(left);
	lv_label_set_long_mode(message_label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(message_label, LV_PCT(100));
	lv_label_set_text(message_label, "");

	if (!unlock && implab_pin_is_set()) {
		lv_obj_t *space = lv_obj_create(left);

		lv_obj_remove_style_all(space);
		lv_obj_set_flex_grow(space, 1);

		lv_obj_t *remove = lv_button_create(left);

		lv_obj_set_size(remove, LV_PCT(100), UI_TOUCH_MIN);
		lv_obj_add_event_cb(remove, on_remove, LV_EVENT_CLICKED, NULL);
		lv_obj_t *text = lv_label_create(remove);

		lv_label_set_text(text, LV_SYMBOL_TRASH "  Remove PIN");
		lv_obj_center(text);
	}

	keypad = lv_buttonmatrix_create(area);
	lv_buttonmatrix_set_map(keypad, keys);
	lv_buttonmatrix_set_button_ctrl_all(keypad, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
	lv_obj_set_size(keypad, 232, LV_PCT(100));
	lv_obj_set_style_text_font(keypad, &lv_font_montserrat_24, LV_PART_ITEMS);
	lv_obj_add_event_cb(keypad, on_key, LV_EVENT_VALUE_CHANGED, NULL);
	refresh();
}

/* While attempts wait: the time left, keypad disabled. */
static void update_unlock(void)
{
	uint32_t wait = implab_pin_wait_s();

	lv_obj_set_state(keypad, LV_STATE_DISABLED, wait > 0);
	if (wait > 0) {
		char text[64];

		snprintf(text, sizeof(text), LV_SYMBOL_WARNING " Too many wrong PINs.\nTry again in %u s", wait);
		show_message(text, true);
	} else if (strstr(lv_label_get_text(message_label), "Try again") != NULL) {
		show_message("", false);
	}
}

static void create_unlock(lv_obj_t *scr)
{
	create_screen(scr, true);
	update_unlock();
}

static void create_change(lv_obj_t *scr)
{
	create_screen(scr, false);
}

const struct ui_screen ui_screen_pin_unlock = {
	.create = create_unlock,
	.update = update_unlock,
};

const struct ui_screen ui_screen_pin = {
	.create = create_change,
	.update = NULL,
};
