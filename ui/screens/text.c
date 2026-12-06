/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Text entry screen (ui_text_edit()): a one-line text field and an on-screen keyboard. Names: the letters
 * a-z / A-Z, digits and space _ - . ; passwords: every printable ASCII character, hidden as dots until the
 * eye key shows them; numbers (ui_text_request.numeric): the number keypad of the PIN screen, with "-" and
 * "." when the request accepts them; Back cancels.
 * OK saves when the text is valid, the keyboard key cancels. Only characters the request accepts can be
 * typed.
 *
 * Own key maps instead of LVGL's: every key types once per press, also when held (LVGL repeats held
 * letters, and a press during a short stop of drawing looked like a long one, see the Date & time keypad),
 * and only ASCII characters the nexus uses are on the keys. The keys are about 48 px high: four rows of
 * a full alphabet do not fit at 56 px on a 320 px screen.
 */

#include <string.h>

#include <zephyr/sys/util.h>

#include "../ui_internal.h"

#define NR LV_BUTTONMATRIX_CTRL_NO_REPEAT
/* Mode and action keys: no repeat, typed on release, drawn as "checked" (another colour). */
#define FN (LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_CHECKED)

#define KEY_SHOW LV_SYMBOL_EYE_OPEN /* show or hide a password */
#define KEY_SYM2 "#+="              /* second page of symbols (passwords) */

/* Names: letters, digits and space _ - . only. */
static const char *const map_lower[] = {
	"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", LV_SYMBOL_BACKSPACE, "\n",
	"a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
	"z", "x", "c", "v", "b", "n", "m", "-", "_", ".", "\n",
	LV_SYMBOL_KEYBOARD, "ABC", "1#", " ", LV_SYMBOL_OK, "",
};
static const char *const map_upper[] = {
	"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", LV_SYMBOL_BACKSPACE, "\n",
	"A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
	"Z", "X", "C", "V", "B", "N", "M", "-", "_", ".", "\n",
	LV_SYMBOL_KEYBOARD, "abc", "1#", " ", LV_SYMBOL_OK, "",
};
static const char *const map_digits[] = {
	"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", LV_SYMBOL_BACKSPACE, "\n",
	"-", "_", ".", "\n",
	LV_SYMBOL_KEYBOARD, "abc", "ABC", " ", LV_SYMBOL_OK, "",
};
static const lv_buttonmatrix_ctrl_t ctrl_letters[] = {
	NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, FN | 6,
	NR, NR, NR, NR, NR, NR, NR, NR, NR,
	NR, NR, NR, NR, NR, NR, NR, NR, NR, NR,
	FN | 2, FN | 2, FN | 2, NR | 6, FN | 3,
};
static const lv_buttonmatrix_ctrl_t ctrl_digits[] = {
	NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, FN | 6,
	NR, NR, NR,
	FN | 2, FN | 2, FN | 2, NR | 6, FN | 3,
};

/* Numbers: the keypad of the PIN screen. */
static const char *const map_number[] = {
	"1", "2", "3", "\n",
	"4", "5", "6", "\n",
	"7", "8", "9", "\n",
	LV_SYMBOL_BACKSPACE, "0", LV_SYMBOL_OK, "",
};

/* Numbers with decimals or a sign (when the request accepts "." or "-"). */
static const char *const map_decimal[] = {
	"1", "2", "3", "\n",
	"4", "5", "6", "\n",
	"7", "8", "9", "\n",
	"-", "0", ".", "\n",
	LV_SYMBOL_BACKSPACE, LV_SYMBOL_OK, "",
};

/* Passwords: every printable ASCII character (two pages of symbols) and the show/hide key. */
static const char *const pw_lower[] = {
	"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", LV_SYMBOL_BACKSPACE, "\n",
	"a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
	"z", "x", "c", "v", "b", "n", "m", "-", "_", ".", "\n",
	LV_SYMBOL_KEYBOARD, "ABC", "1#", " ", KEY_SHOW, LV_SYMBOL_OK, "",
};
static const char *const pw_upper[] = {
	"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", LV_SYMBOL_BACKSPACE, "\n",
	"A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
	"Z", "X", "C", "V", "B", "N", "M", "-", "_", ".", "\n",
	LV_SYMBOL_KEYBOARD, "abc", "1#", " ", KEY_SHOW, LV_SYMBOL_OK, "",
};
static const char *const pw_sym1[] = {
	"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", LV_SYMBOL_BACKSPACE, "\n",
	"-", "_", ".", ",", ":", ";", "!", "?", "@", "#", "\n",
	"$", "%", "&", "*", "(", ")", "+", "=", "/", "\"", "\n",
	LV_SYMBOL_KEYBOARD, "abc", KEY_SYM2, " ", KEY_SHOW, LV_SYMBOL_OK, "",
};
static const char *const pw_sym2[] = {
	"[", "]", "{", "}", "<", ">", "^", "~", "`", "|", LV_SYMBOL_BACKSPACE, "\n",
	"'", "\\", "\n",
	LV_SYMBOL_KEYBOARD, "abc", "1#", " ", KEY_SHOW, LV_SYMBOL_OK, "",
};
static const lv_buttonmatrix_ctrl_t pw_ctrl_letters[] = {
	NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, FN | 6,
	NR, NR, NR, NR, NR, NR, NR, NR, NR,
	NR, NR, NR, NR, NR, NR, NR, NR, NR, NR,
	FN | 2, FN | 2, FN | 2, NR | 5, FN | 2, FN | 3,
};
static const lv_buttonmatrix_ctrl_t pw_ctrl_sym1[] = {
	NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, FN | 6,
	NR, NR, NR, NR, NR, NR, NR, NR, NR, NR,
	NR, NR, NR, NR, NR, NR, NR, NR, NR, NR,
	FN | 2, FN | 2, FN | 2, NR | 5, FN | 2, FN | 3,
};
static const lv_buttonmatrix_ctrl_t pw_ctrl_sym2[] = {
	NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, NR | 4, FN | 6,
	NR, NR,
	FN | 2, FN | 2, FN | 2, NR | 5, FN | 2, FN | 3,
};

static lv_obj_t *field;
static lv_obj_t *invalid_label;

static const struct ui_text_request *req(void)
{
	return ui_text_request();
}

static bool text_valid(void)
{
	return req()->valid == NULL || req()->valid(lv_textarea_get_text(field));
}

static void on_changed(lv_event_t *e)
{
	ARG_UNUSED(e);
	lv_obj_set_hidden(invalid_label, text_valid());
}

static void finish(bool save)
{
	if (save) {
		if (!text_valid()) {
			return;
		}
		if (req()->save != NULL) {
			req()->save(lv_textarea_get_text(field));
		}
	}
	/* A typed password does not stay in the LVGL heap after the screen is gone. */
	lv_textarea_set_text(field, "");
	ui_show_later(req()->back);
}

/*
 * Own key handling instead of LVGL's (which types any key text it does not know): mode keys switch the
 * page, OK saves a valid text, the keyboard key cancels, the eye shows or hides a password.
 */
static void on_key(lv_event_t *e)
{
	lv_obj_t *kb = lv_event_get_target_obj(e);
	const char *key = lv_buttonmatrix_get_button_text(kb, lv_buttonmatrix_get_selected_button(kb));

	if (key == NULL) {
		return;
	}
	if (strcmp(key, "abc") == 0) {
		lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
	} else if (strcmp(key, "ABC") == 0) {
		lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_UPPER);
	} else if (strcmp(key, "1#") == 0) {
		lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_SPECIAL);
	} else if (strcmp(key, KEY_SYM2) == 0) {
		lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_1);
	} else if (strcmp(key, LV_SYMBOL_BACKSPACE) == 0) {
		lv_textarea_delete_char(field);
	} else if (strcmp(key, LV_SYMBOL_OK) == 0) {
		finish(true);
	} else if (strcmp(key, LV_SYMBOL_KEYBOARD) == 0) {
		finish(false);
	} else if (strcmp(key, KEY_SHOW) == 0) {
		lv_textarea_set_password_mode(field, !lv_textarea_get_password_mode(field));
	} else {
		lv_textarea_add_text(field, key);
	}
}

static void create(lv_obj_t *scr)
{
	const struct ui_text_request *r = req();

	if (r == NULL) {
		ui_show_later(UI_SCREEN_SETTINGS);
		return;
	}
	ui_status_bar(scr, r->title, r->back);

	lv_obj_t *area = ui_content(scr);
	lv_obj_t *left = area;

	if (r->numeric) {
		/* Left: the field and the message; right: the keypad (as on the PIN screen). */
		left = lv_obj_create(area);
		lv_obj_remove_style_all(left);
		lv_obj_set_size(left, LV_HOR_RES - 3 * UI_GAP - 232, LV_PCT(100));
		lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_gap(left, UI_GAP, 0);
	}
	field = lv_textarea_create(left);
	lv_textarea_set_one_line(field, true);
	lv_textarea_set_accepted_chars(field, r->accepted);
	lv_textarea_set_max_length(field, r->max_len);
	lv_textarea_set_text(field, r->value);
	lv_obj_set_width(field, r->numeric ? LV_PCT(100) : LV_PCT(55));
	lv_obj_add_state(field, LV_STATE_FOCUSED); /* shows the cursor */
	lv_obj_add_event_cb(field, on_changed, LV_EVENT_VALUE_CHANGED, NULL);

	invalid_label = lv_label_create(left);
	lv_obj_set_style_text_color(invalid_label, lv_palette_main(LV_PALETTE_RED), 0);
	lv_label_set_text(invalid_label, r->invalid);

	if (r->numeric) {
		lv_obj_t *keypad = lv_buttonmatrix_create(area);

		bool decimal = strchr(r->accepted, '.') != NULL || strchr(r->accepted, '-') != NULL;

		lv_buttonmatrix_set_map(keypad, decimal ? map_decimal : map_number);
		lv_buttonmatrix_set_button_ctrl_all(keypad, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
		lv_obj_set_size(keypad, 232, LV_PCT(100));
		lv_obj_set_style_text_font(keypad, &lv_font_montserrat_24, LV_PART_ITEMS);
		lv_obj_add_event_cb(keypad, on_key, LV_EVENT_VALUE_CHANGED, NULL);
		lv_obj_set_hidden(invalid_label, text_valid());
		return;
	}
	lv_obj_t *keyboard = lv_keyboard_create(area);

	if (r->password) {
		lv_textarea_set_password_mode(field, true);
		lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER, pw_lower, pw_ctrl_letters);
		lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_UPPER, pw_upper, pw_ctrl_letters);
		lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_SPECIAL, pw_sym1, pw_ctrl_sym1);
		lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_USER_1, pw_sym2, pw_ctrl_sym2);
	} else {
		lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER, map_lower, ctrl_letters);
		lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_UPPER, map_upper, ctrl_letters);
		lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_SPECIAL, map_digits, ctrl_digits);
	}
	lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
	lv_keyboard_set_textarea(keyboard, field);
	lv_obj_remove_event_cb(keyboard, lv_keyboard_def_event_cb);
	lv_obj_add_event_cb(keyboard, on_key, LV_EVENT_VALUE_CHANGED, NULL);
	/* Below the field: 264 px content - 2 x 8 px padding - 40 px field - 8 px gap. */
	lv_obj_set_size(keyboard, LV_PCT(100), LV_VER_RES - UI_BAR_HEIGHT - 4 * UI_GAP - 40);

	lv_obj_set_hidden(invalid_label, text_valid());
}

const struct ui_screen ui_screen_text = {
	.create = create,
	.update = NULL,
};
