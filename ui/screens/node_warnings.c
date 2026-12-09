/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The warnings of one node (from its Node settings; doc/devices.md, "Warnings"). The groups come from the
 * node's sensors, so every node gets the warnings of what it measures.
 *
 *   No data after          2 messages  >     missed reports before "no data" (1-10)
 *   Offline                Off  >            switched off on purpose: no tile on Home, no warnings
 *   AHT10 (i2c0-38)        Temperature, Humidity  >      one sensor (its type from the node, if given)
 *   Board                  MCU temperature, Uptime  >    the node's own state (sensor "sys")
 *
 * One sensor (UI_SCREEN_NODE_WARNING), read only (no PIN): one row per quantity.
 *
 *   Temperature                          | touching a quantity edits it (UI_SCREEN_NODE_WARNING_EDIT)
 *   18.0 - 25.0 C                   >    |
 *   +/- 0.5 C, delay 60 s                |
 *
 * Editing one quantity (PIN when one is set): its four fields on the left, the number keypad on the right,
 * as on the PIN screen; always four fields, so the memory does not grow with the quantities of the sensor.
 *
 *   min     [ 18.0 ]                     | 1 2 3
 *   max     [ 25.0 ]                     | 4 5 6
 *   +/-     [ 0.5  ]                     | 7 8 9
 *   delay   [ 60   ] s                   | - 0 .
 *   Saved / ! min under max              | <- OK
 *
 * Only min: a warning below it; only max: above it; both: outside the range; an empty field = off. Touching
 * a field selects it; OK keeps the value of that field at once. A value that does not fit (e.g. min not
 * under max) is refused with a message.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/nodes.h>
#include <implab/value.h>

#include "../ui_internal.h"

enum field {
	FIELD_NO_DATA,
	FIELD_ABOVE,
	FIELD_BELOW,
	FIELD_HYSTERESIS,
	FIELD_DELAY,
};

static uint8_t sensor;   /* the sensor number, for UI_SCREEN_NODE_WARNING */
static uint8_t quantity; /* the place in the node's list being edited */
static enum field editing;
static char edit_text[12];
static char edit_title[IMPLAB_RECORD_NAME_MAX + 12];

/* The settings with @p text typed into the field being edited. @return false if the text does not fit. */
static bool apply(const char *text, struct implab_node_warnings *w)
{
	struct implab_node node;
	int32_t v = 0;

	if (implab_nodes_get(ui_node_selected(), &node) != 0 || implab_nodes_warnings_get(ui_node_selected(), w) != 0) {
		return false;
	}
	uint8_t decimals = quantity < node.count ? node.quantities[quantity].decimals : 0;
	struct implab_warning_rule *r = &w->rules[MIN(quantity, IMPLAB_IMPTALK_MAX_VALUES - 1)];
	bool empty = text[0] == '\0';

	switch (editing) {
	case FIELD_NO_DATA:
		if (implab_value_parse(text, 0, &v) != 0 || v < 1 || v > IMPLAB_NODES_NO_DATA_MAX) {
			return false;
		}
		w->no_data_n = (uint8_t)v;
		return true;
	case FIELD_ABOVE:
	case FIELD_BELOW:
		if (!empty && implab_value_parse(text, decimals, &v) != 0) {
			return false;
		}
		if (editing == FIELD_ABOVE) {
			r->above_on = !empty;
			r->above = v;
		} else {
			r->below_on = !empty;
			r->below = v;
		}
		break;
	case FIELD_HYSTERESIS:
		if (!empty && implab_value_parse(text, decimals, &v) != 0) {
			return false;
		}
		r->hysteresis = v;
		break;
	case FIELD_DELAY:
		if (implab_value_parse(text, 0, &v) != 0 || v < 0 || v > IMPLAB_WARNING_DELAY_MAX) {
			return false;
		}
		r->delay_s = (uint16_t)v;
		break;
	}
	return implab_warning_rule_is_valid(r);
}

static bool edit_valid(const char *text)
{
	struct implab_node_warnings w;

	return apply(text, &w);
}

static int edit_save(const char *text)
{
	struct implab_node_warnings w;

	return apply(text, &w) ? ui_saved(implab_nodes_warnings_set(ui_node_selected(), &w)) : -EINVAL;
}

static struct ui_text_request edit_request = {
	.title = edit_title,
	.value = edit_text,
	.max_len = sizeof(edit_text) - 1,
	.valid = edit_valid,
	.save = edit_save,
	.numeric = true,
};

/* Open the number keypad for @p f, starting with @p value. */
static void edit(enum field f, const char *value, const char *title, const char *accepted, const char *invalid,
		 enum ui_screen_id back)
{
	editing = f;
	snprintf(edit_text, sizeof(edit_text), "%s", value);
	snprintf(edit_title, sizeof(edit_title), "%s", title);
	edit_request.accepted = accepted;
	edit_request.invalid = invalid;
	edit_request.back = back;
	ui_text_edit(&edit_request); /* the text entry asks for the PIN */
}

/* "25.0 °C", or "off". */
static void limit_text(bool on, int32_t v, const struct implab_node_quantity *q, char *buf, size_t size)
{
	char n[16];

	if (!on) {
		snprintf(buf, size, "--");
		return;
	}
	implab_value_format(v, q->decimals, n, sizeof(n));
	snprintf(buf, size, "%s%s", n, implab_quantity_unit(q->name));
}

static void set_value(lv_obj_t *label, const char *text)
{
	char shown[48];

	snprintf(shown, sizeof(shown), "%s  " LV_SYMBOL_RIGHT, text);
	lv_label_set_text(label, shown);
}

/* ---- the node's warnings ---- */

static void on_no_data(lv_event_t *e)
{
	struct implab_node_warnings w;
	char v[4];

	ARG_UNUSED(e);
	implab_nodes_warnings_get(ui_node_selected(), &w);
	snprintf(v, sizeof(v), "%u", w.no_data_n);
	edit(FIELD_NO_DATA, v, "No data after", "0123456789", LV_SYMBOL_WARNING " 1 to 10 messages",
	     UI_SCREEN_NODE_WARNINGS);
}

static void on_offline(lv_event_t *e)
{
	struct implab_node_warnings w;

	ARG_UNUSED(e);
	if (ui_is_locked()) {
		ui_unlock_then(UI_SCREEN_NODE_WARNINGS);
		return;
	}
	if (implab_nodes_warnings_get(ui_node_selected(), &w) == 0) {
		w.offline = !w.offline;
		ui_saved(implab_nodes_warnings_set(ui_node_selected(), &w));
	}
	ui_show_later(UI_SCREEN_NODE_WARNINGS);
}

static void on_sensor(lv_event_t *e)
{
	sensor = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
	ui_show_later(UI_SCREEN_NODE_WARNING);
}

/* "AHT10 (i2c0-38)", "Board" for the node's own state (sys), else "Sensor i2c0-38". */
static void sensor_title(const struct implab_node *node, uint8_t s, char *buf, size_t size)
{
	char model[IMPLAB_NODES_MODEL_MAX + 1] = "";
	const char *id = "?";

	for (uint8_t q = 0; q < node->count; q++) {
		if (node->quantities[q].sensor == s) {
			id = node->quantities[q].sensor_name;
			break;
		}
	}
	implab_nodes_sensor_model(node->id, s, model, sizeof(model));
	if (model[0] != '\0') {
		snprintf(buf, size, "%s (%s)", model, id);
	} else if (strcmp(id, "sys") == 0) {
		snprintf(buf, size, "Board");
	} else {
		snprintf(buf, size, "Sensor %s", id);
	}
}

static void list_create(lv_obj_t *scr)
{
	struct implab_node node;
	struct implab_node_warnings w;
	char text[64];

	ui_status_bar(scr, "Warnings", UI_SCREEN_NODE_SETTINGS);
	lv_obj_t *area = ui_content(scr);

	if (implab_nodes_get(ui_node_selected(), &node) != 0 || implab_nodes_warnings_get(ui_node_selected(), &w) != 0) {
		lv_label_set_text(lv_label_create(area), "This node is not known");
		return;
	}
	snprintf(text, sizeof(text), "%u message%s", w.no_data_n, w.no_data_n == 1 ? "" : "s");
	set_value(ui_action_row(area, "No data after", on_no_data, NULL), text);
	set_value(ui_action_row(area, "Offline", on_offline, NULL), w.offline ? "On" : "Off");
	/* One row per sensor, in the order of the list. */
	for (uint8_t q = 0; q < node.count; q++) {
		if (node.quantities[q].quantity != 0) {
			continue; /* not the first quantity of its sensor */
		}
		char title[IMPLAB_NODES_MODEL_MAX + IMPLAB_RECORD_NAME_MAX + 8];
		int n = 0;

		sensor_title(&node, node.quantities[q].sensor, title, sizeof(title));
		text[0] = '\0';
		for (uint8_t k = 0; k < node.count && n >= 0 && n < (int)sizeof(text); k++) {
			char name[IMPLAB_RECORD_NAME_MAX + 1];

			if (node.quantities[k].sensor == node.quantities[q].sensor) {
				implab_quantity_name(node.quantities[k].name, name, sizeof(name));
				n += snprintf(&text[n], sizeof(text) - n, "%s%s", n > 0 ? ", " : "", name);
			}
		}
		set_value(ui_action_row(area, title, on_sensor, (void *)(uintptr_t)node.quantities[q].sensor), text);
	}
}

const struct ui_screen ui_screen_node_warnings = {
	.create = list_create,
	.update = NULL,
};

/* ---- one sensor ---- */

/* "18.0 - 25.0 C", "max 70.0 %RH" or "no warning". */
static void range_text(const struct implab_node_quantity *nq, const struct implab_warning_rule *r, char *buf,
		       size_t size)
{
	char lo[24], hi[24];

	limit_text(r->below_on, r->below, nq, lo, sizeof(lo));
	limit_text(r->above_on, r->above, nq, hi, sizeof(hi));
	if (r->below_on && r->above_on) {
		char n[16];

		implab_value_format(r->below, nq->decimals, n, sizeof(n));
		snprintf(buf, size, "%s - %s", n, hi);
	} else if (r->below_on || r->above_on) {
		snprintf(buf, size, "%s %s", r->below_on ? "min" : "max", r->below_on ? lo : hi);
	} else {
		snprintf(buf, size, "no warning");
	}
}

static void on_quantity(lv_event_t *e)
{
	quantity = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
	ui_show_later(UI_SCREEN_NODE_WARNING_EDIT); /* asks for the PIN first, when one is set */
}

/* One row of the read-only view: name, range (larger), hysteresis and delay. */
static void show_quantity(lv_obj_t *area, const struct implab_node_quantity *nq, uint8_t q,
			  const struct implab_warning_rule *r)
{
	char name[IMPLAB_RECORD_NAME_MAX + 1];
	char hyst[24];
	char text[64];
	lv_obj_t *b = lv_button_create(area);

	lv_obj_set_size(b, LV_PCT(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
	lv_obj_add_event_cb(b, on_quantity, LV_EVENT_CLICKED, (void *)(uintptr_t)q);
	implab_quantity_name(nq->name, name, sizeof(name));
	snprintf(text, sizeof(text), "%s  " LV_SYMBOL_RIGHT, name);
	lv_label_set_text(lv_label_create(b), text);
	range_text(nq, r, text, sizeof(text));
	lv_obj_t *range = lv_label_create(b);

	lv_obj_set_style_text_font(range, &lv_font_montserrat_24, 0);
	lv_label_set_text(range, text);
	limit_text(true, r->hysteresis, nq, hyst, sizeof(hyst));
	snprintf(text, sizeof(text), "+/- %s, delay %u s", hyst, r->delay_s);
	lv_label_set_text(lv_label_create(b), text);
}

static void sensor_create(lv_obj_t *scr)
{
	struct implab_node node;
	struct implab_node_warnings w;
	char title[IMPLAB_NODES_MODEL_MAX + IMPLAB_RECORD_NAME_MAX + 8] = "Warnings";
	bool known = implab_nodes_get(ui_node_selected(), &node) == 0 &&
		     implab_nodes_warnings_get(ui_node_selected(), &w) == 0;

	if (known) {
		sensor_title(&node, sensor, title, sizeof(title));
	}
	ui_status_bar(scr, title, UI_SCREEN_NODE_WARNINGS);
	lv_obj_t *area = ui_content(scr);

	if (!known) {
		lv_label_set_text(lv_label_create(area), "This node is not known");
		return;
	}
	for (uint8_t q = 0; q < node.count; q++) {
		if (node.quantities[q].sensor == sensor) {
			show_quantity(area, &node.quantities[q], q, &w.rules[q]);
		}
	}
}

const struct ui_screen ui_screen_node_warning = {
	.create = sensor_create,
	.update = NULL,
};

/* ---- editing one quantity ---- */

/*
 * A field is one button with one label ("min   18.0"), not an LVGL text area: the keypad is our own and a
 * text area (cursor, animation, its own label) or a row of several objects per field costs memory for
 * nothing. The values are kept here; the selected field is drawn "checked".
 */
#define FIELD_LEN 10

static const char *const field_names[] = {
	[FIELD_ABOVE] = "max", [FIELD_BELOW] = "min", [FIELD_HYSTERESIS] = "+/-", [FIELD_DELAY] = "delay"};
static char values[FIELD_DELAY + 1][FIELD_LEN + 1];
static lv_obj_t *fields[FIELD_DELAY + 1];
static int selected = -1;       /* the field the keypad types into */
static lv_obj_t *message_label; /* "Saved", or why a value was refused */
static lv_style_t field_style;

static const char *const keys[] = {
	"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", "-", "0", ".", "\n",
	LV_SYMBOL_BACKSPACE, LV_SYMBOL_OK, "",
};

static void show_field(enum field f)
{
	char text[FIELD_LEN + 16];

	snprintf(text, sizeof(text), "%-6s %s%s", field_names[f], values[f], f == FIELD_DELAY ? " s" : "");
	lv_label_set_text(lv_obj_get_child(fields[f], 0), text);
}

static void select_field(enum field f)
{
	if (selected >= 0) {
		lv_obj_remove_state(fields[selected], LV_STATE_CHECKED);
	}
	selected = f;
	lv_obj_add_state(fields[f], LV_STATE_CHECKED);
	if (message_label != NULL) {
		lv_label_set_text(message_label, "");
	}
}

static void on_field_clicked(lv_event_t *e)
{
	select_field((enum field)(uintptr_t)lv_event_get_user_data(e));
}

/* OK: keep the value of the selected field (the whole rule must stay valid). */
static void save_selected(void)
{
	struct implab_node_warnings w;

	editing = (enum field)selected;
	if (!apply(values[selected], &w)) {
		lv_label_set_text(message_label, editing == FIELD_DELAY ? LV_SYMBOL_WARNING " Delay: 0 to 3600 s"
						 : editing == FIELD_HYSTERESIS ? LV_SYMBOL_WARNING " +/-: a number, not below 0"
										  : LV_SYMBOL_WARNING " A number, min under max");
		return;
	}
	if (ui_saved(implab_nodes_warnings_set(ui_node_selected(), &w)) != 0) {
		lv_label_set_text(message_label, "");
		return;
	}
	lv_label_set_text(message_label, "Saved");
}

static void on_key(lv_event_t *e)
{
	lv_obj_t *pad = lv_event_get_target_obj(e);
	const char *key = lv_buttonmatrix_get_button_text(pad, lv_buttonmatrix_get_selected_button(pad));

	if (key == NULL || selected < 0) {
		return;
	}
	char *text = values[selected];
	size_t n = strlen(text);

	if (strcmp(key, LV_SYMBOL_BACKSPACE) == 0) {
		if (n > 0) {
			text[n - 1] = '\0';
		}
	} else if (strcmp(key, LV_SYMBOL_OK) == 0) {
		save_selected();
		return;
	} else {
		/* Only the characters the field takes: digits; "." but the delay; "-" for min and max. */
		bool ok = (key[0] >= '0' && key[0] <= '9') || (key[0] == '.' && selected != FIELD_DELAY) ||
			  (key[0] == '-' && (selected == FIELD_ABOVE || selected == FIELD_BELOW));

		if (!ok || n == FIELD_LEN) {
			return;
		}
		text[n] = key[0];
		text[n + 1] = '\0';
	}
	show_field((enum field)selected);
}

static void field(lv_obj_t *col, enum field f)
{
	fields[f] = lv_button_create(col);
	lv_obj_add_style(fields[f], &field_style, 0);
	lv_obj_t *label = lv_label_create(fields[f]);

	lv_obj_set_align(label, LV_ALIGN_LEFT_MID);
	lv_obj_set_user_data(fields[f], (void *)(uintptr_t)f); /* found by the tests */
	lv_obj_add_event_cb(fields[f], on_field_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)f);
	show_field(f);
}

static void edit_create(lv_obj_t *scr)
{
	struct implab_node node;
	struct implab_node_warnings w;
	char title[IMPLAB_RECORD_NAME_MAX + 8] = "Warning";

	/* Pointers into the screen built now only: the old screen and its widgets are deleted. */
	selected = -1;
	message_label = NULL;
	memset(fields, 0, sizeof(fields));
	if (field_style.prop_cnt == 0) {
		/* Shared: a style property set on each object takes memory for each. */
		lv_style_init(&field_style);
		lv_style_set_width(&field_style, LV_PCT(100));
		lv_style_set_height(&field_style, 48);
		lv_style_set_text_font(&field_style, &lv_font_montserrat_24);
	}
	bool known = implab_nodes_get(ui_node_selected(), &node) == 0 &&
		     implab_nodes_warnings_get(ui_node_selected(), &w) == 0 && quantity < node.count;

	if (known) {
		implab_quantity_name(node.quantities[quantity].name, title, sizeof(title));
		strncat(title, implab_quantity_unit(node.quantities[quantity].name), sizeof(title) - strlen(title) - 1);
	}
	ui_status_bar(scr, title, UI_SCREEN_NODE_WARNING);
	lv_obj_t *area = ui_content(scr);

	if (!known) {
		lv_label_set_text(lv_label_create(area), "This node is not known");
		return;
	}
	const struct implab_node_quantity *nq = &node.quantities[quantity];
	const struct implab_warning_rule *r = &w.rules[quantity];

	memset(values, 0, sizeof(values));
	if (r->below_on) {
		implab_value_format(r->below, nq->decimals, values[FIELD_BELOW], sizeof(values[0]));
	}
	if (r->above_on) {
		implab_value_format(r->above, nq->decimals, values[FIELD_ABOVE], sizeof(values[0]));
	}
	implab_value_format(r->hysteresis, nq->decimals, values[FIELD_HYSTERESIS], sizeof(values[0]));
	snprintf(values[FIELD_DELAY], sizeof(values[0]), "%u", r->delay_s);

	lv_obj_t *col = lv_obj_create(area);

	lv_obj_remove_style_all(col);
	lv_obj_set_size(col, LV_HOR_RES - 3 * UI_GAP - 232, LV_PCT(100));
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(col, 4, 0);
	field(col, FIELD_BELOW);
	field(col, FIELD_ABOVE);
	field(col, FIELD_HYSTERESIS);
	field(col, FIELD_DELAY);
	message_label = lv_label_create(col);
	lv_obj_set_style_text_color(message_label, lv_palette_main(LV_PALETTE_RED), 0);
	lv_label_set_text(message_label, "");
	select_field(FIELD_BELOW);

	lv_obj_t *pad = lv_buttonmatrix_create(area);

	lv_buttonmatrix_set_map(pad, keys);
	lv_buttonmatrix_set_button_ctrl_all(pad, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
	lv_obj_set_size(pad, 232, LV_PCT(100));
	lv_obj_set_style_text_font(pad, &lv_font_montserrat_24, LV_PART_ITEMS);
	lv_obj_add_event_cb(pad, on_key, LV_EVENT_VALUE_CHANGED, NULL);
}

const struct ui_screen ui_screen_node_warning_edit = {
	.create = edit_create,
	.update = NULL,
};
