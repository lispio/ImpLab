/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * One node (opened from the Nodes screen or its tile on Home), its name in the status bar:
 *
 *   Temperature        28.03 °C      latest readings, readable names and units, larger
 *   Humidity           46.8 %RH
 *   ...
 *   Error E1201 read error since 12:18:48           red, while the node reports a sensor error
 *   ! Temperature > max 25.0 C, now 25.31 C, since 12:30:01      orange, the active threshold warnings
 *   Last warning: Temperature > max 25.0 C  12:10:05 - 12:18:40      the last that ended since start
 *   Last error: E1201 read error  12:18:48 - 12:25:03                   (the whole history: on the card)
 *   Last data 12:30:01 (5 s ago), RSSI -45 dBm
 *   Connected for 3d 04:12:09                  the uninterrupted contact, while the node is not silent
 *   Tap again: the node forgets this Imp Nexus too         (only while forgetting)
 *            [info] [chart] [history] [settings] [edit] [forget]
 *
 * Info (ui/screens/node_info.c) has the identifiers, the sensors, the link and the node's status;
 * Chart (ui/screens/node_chart.c) its readings from the card, one at a time;
 * History (ui/screens/node_history.c) its warnings and errors from the card; Node settings
 * (ui/screens/node_settings.c) the report interval, ping and warnings.
 * Viewing needs no PIN; renaming and forgetting do when one is set. Forgetting takes two taps (see
 * on_forget()); it removes the node's key and entry: its messages are ignored, the data already on the card
 * stays, and when it joins again it is a new node (new node_id). A node that sends is told to forget this
 * nexus too and asks to join again by itself; otherwise hold BOOT on it for 5 s (also possible without
 * the nexus).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/clock.h>
#include <implab/errors.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>
#include <implab/value.h>

#include "../ui_internal.h"

static uint16_t selected;
/* Forgetting: asked (first tap), sent to the node and waiting for its answer, or no answer. */
static enum { FORGET_IDLE, FORGET_ASKED, FORGET_WAITING, FORGET_NO_ANSWER } forget;
static bool forget_remote; /* the node sends: it is asked to forget this nexus too */
static char name[IMPLAB_NODE_NAME_MAX + 1];
static lv_obj_t *names_label;  /* left column of the readings */
static lv_obj_t *values_label; /* right column */
static lv_obj_t *error_label;
static lv_obj_t *past_label;
static lv_obj_t *warn_label;      /* the active threshold warnings (orange) */
static lv_obj_t *warn_past_label; /* the last warning that ended since start */
static lv_obj_t *link_label;
static lv_obj_t *ask_label; /* "Tap again to forget" */
static lv_obj_t *forget_button;

void ui_node_select(uint16_t node_id)
{
	selected = node_id;
}

uint16_t ui_node_selected(void)
{
	return selected;
}

static void on_info(lv_event_t *e)
{
	ARG_UNUSED(e);
	ui_show_later(UI_SCREEN_NODE_INFO);
}

static void on_history(lv_event_t *e)
{
	ARG_UNUSED(e);
	ui_show_later(UI_SCREEN_NODE_HISTORY);
}

static void on_chart(lv_event_t *e)
{
	ARG_UNUSED(e);
	ui_show_later(UI_SCREEN_NODE_CHART);
}

static void on_settings(lv_event_t *e)
{
	ARG_UNUSED(e);
	ui_show_later(UI_SCREEN_NODE_SETTINGS);
}

static bool name_valid(const char *text)
{
	return implab_node_name_is_valid(text);
}

static int name_save(const char *text)
{
	return ui_saved(implab_nodes_set_name(selected, text));
}

static const struct ui_text_request name_request = {
	.title = "Node name",
	.value = name,
	.accepted = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-.",
	.max_len = IMPLAB_NODE_NAME_MAX,
	.valid = name_valid,
	.save = name_save,
	.invalid = LV_SYMBOL_WARNING " Invalid name",
	.back = UI_SCREEN_NODE,
};

static void on_name(lv_event_t *e)
{
	ARG_UNUSED(e);
	ui_text_edit(&name_request); /* the text entry asks for the PIN */
}

/*
 * The first tap asks (the button turns red), the second one forgets. A node that sends gets the command
 * "forget": it forgets this Imp Nexus too and asks to join again; the nexus removes it when it confirms. A
 * silent node, or one that does not answer, is forgotten only on the nexus (BOOT on the node, 5 s, then
 * lets it join again).
 */
static void on_forget(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (ui_is_locked()) {
		ui_unlock_then(UI_SCREEN_NODE);
		return;
	}
	switch (forget) {
	case FORGET_IDLE:
		forget = FORGET_ASKED;
		forget_remote = implab_nodes_ble_is_active(selected);
		lv_obj_add_style(forget_button, &ui_style_error, 0);
		lv_obj_set_hidden(ask_label, false);
		lv_label_set_text(ask_label, forget_remote ? LV_SYMBOL_WARNING " Tap " LV_SYMBOL_TRASH
							     " again: the node forgets this Imp Nexus too"
							   : LV_SYMBOL_WARNING " Node silent: tap " LV_SYMBOL_TRASH
							     " again to forget only on Imp Nexus (then hold BOOT on "
							     "the node)");
		return;
	case FORGET_ASKED:
		if (forget_remote && implab_nodes_command(selected, IMPLAB_IMPTALK_CMD_FORGET, 0) == 0) {
			forget = FORGET_WAITING;
			lv_label_set_text(ask_label, "Waiting for the node to confirm...");
			return;
		}
		break;
	case FORGET_WAITING:
		return; /* the answer comes at the node's next message */
	case FORGET_NO_ANSWER:
		break;
	}
	ui_saved(implab_nodes_remove(selected)); /* not saved: the node and its key stay */
	ui_show_later(UI_SCREEN_NODES);
}

/* Local time of an uptime ("12:18:48"), or how long ago when the clock was never set. */
static void time_of(int64_t uptime_ms, char *buf, size_t size)
{
	struct implab_datetime dt;

	if (implab_clock_at_uptime(uptime_ms, &dt, NULL)) {
		snprintf(buf, size, "%02u:%02u:%02u", dt.hour, dt.minute, dt.second);
	} else {
		snprintf(buf, size, "%u s ago", (unsigned int)((k_uptime_get() - uptime_ms) / 1000));
	}
}

static void set_text(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0) {
		lv_label_set_text(label, text);
	}
}

/* The two columns of the readings: names on the left, values with units on the right. */
static void update_readings(const struct implab_node *node, const struct implab_node_last *last, bool have)
{
	char names[160];
	char values[160];
	int n = 0, v = 0;

	names[0] = values[0] = '\0';
	for (uint8_t q = 0; q < node->count; q++) {
		const struct implab_node_quantity *nq = &node->quantities[q];
		char label[IMPLAB_RECORD_NAME_MAX + 1];
		char value[24] = "--";

		for (uint8_t i = 0; have && i < last->readings.count; i++) {
			const struct implab_imptalk_value *r = &last->readings.values[i];

			if (r->sensor == nq->sensor && r->quantity == nq->quantity) {
				implab_quantity_format(nq->name, r->value, nq->decimals, value, sizeof(value));
				strncat(value, implab_quantity_unit(nq->name), sizeof(value) - strlen(value) - 1);
			}
		}
		implab_quantity_name(nq->name, label, sizeof(label));
		if (n >= 0 && n < (int)sizeof(names)) {
			n += snprintf(&names[n], sizeof(names) - n, "%s%s", q > 0 ? "\n" : "", label);
		}
		if (v >= 0 && v < (int)sizeof(values)) {
			v += snprintf(&values[v], sizeof(values) - v, "%s%s", q > 0 ? "\n" : "", value);
		}
	}
	set_text(names_label, names);
	set_text(values_label, values);
}

/* The current error (red line, hidden without one) and the last one that ended since start. */
static void update_errors(void)
{
	struct implab_node_error e;
	char text[200];
	char from[16];
	char to[16];
	int n;

	if (implab_nodes_error_get(selected, &e) != 0) {
		return;
	}
	if (e.code != 0) {
		time_of(e.since_ms, from, sizeof(from));
		snprintf(text, sizeof(text), LV_SYMBOL_WARNING " Error " IMPLAB_CODE_FMT " %s since %s",
			 IMPLAB_CODE_ARG(e.code), implab_error_text(e.code), from);
		set_text(error_label, text);
	}
	lv_obj_set_hidden(error_label, e.code == 0);

	n = 0;
	if (e.past[0].code != 0) {
		time_of(e.past[0].since_ms, from, sizeof(from));
		time_of(e.past[0].end_ms, to, sizeof(to));
		n = snprintf(text, sizeof(text), "Last error: " IMPLAB_CODE_FMT " %s  %s - %s",
			     IMPLAB_CODE_ARG(e.past[0].code), implab_error_text(e.past[0].code), from, to);
	}
	set_text(past_label, text);
	lv_obj_set_hidden(past_label, e.past[0].code == 0);
}

/* "Temperature > max 25.0 C" with the threshold @p limit. */
static void threshold_text(const struct implab_node *node, uint8_t q, uint8_t kind, int32_t limit, char *buf,
			   size_t size)
{
	char name[IMPLAB_RECORD_NAME_MAX + 1];
	char v[16];

	if (q >= node->count) {
		buf[0] = '\0';
		return;
	}
	implab_quantity_name(node->quantities[q].name, name, sizeof(name));
	implab_value_format(limit, node->quantities[q].decimals, v, sizeof(v));
	snprintf(buf, size, "%s %s %s%s", name, kind == IMPLAB_WARNING_ABOVE ? "> max" : "< min", v,
		 implab_quantity_unit(node->quantities[q].name));
}

/*
 * The active warnings in full ("Temperature > max 25.0 C, now 25.31 C, since 12:30:01"), and the warnings
 * that ended since the nexus started.
 */
static void update_warnings(const struct implab_node *node, const struct implab_node_last *last, bool have)
{
	struct implab_node_warning_active act[2 * IMPLAB_IMPTALK_MAX_VALUES];
	struct implab_node_warning_past past[IMPLAB_NODES_WARNING_HISTORY];
	struct implab_node_warnings cfg;
	size_t n_act = implab_nodes_warnings_active(selected, act, ARRAY_SIZE(act));
	size_t n_past = implab_nodes_warnings_past(selected, past, ARRAY_SIZE(past));
	char text[320];
	char what[48];
	char from[16];
	char to[16];
	int n = 0;

	if (implab_nodes_warnings_get(selected, &cfg) != 0) {
		return;
	}
	text[0] = '\0';
	for (size_t i = 0; i < n_act && n >= 0 && n < (int)sizeof(text); i++) {
		const struct implab_warning_rule *r = &cfg.rules[act[i].quantity];
		char now[24] = "";

		threshold_text(node, act[i].quantity, act[i].kind, act[i].kind == IMPLAB_WARNING_ABOVE ? r->above : r->below,
			       what, sizeof(what));
		/* The value now, from the latest readings. */
		for (uint8_t k = 0; have && k < last->readings.count && act[i].quantity < node->count; k++) {
			const struct implab_node_quantity *nq = &node->quantities[act[i].quantity];

			if (last->readings.values[k].sensor == nq->sensor && last->readings.values[k].quantity == nq->quantity) {
				char v[16];

				implab_value_format(last->readings.values[k].value, nq->decimals, v, sizeof(v));
				snprintf(now, sizeof(now), ", now %s%s", v, implab_quantity_unit(nq->name));
			}
		}
		time_of(act[i].since_ms, from, sizeof(from));
		n += snprintf(&text[n], sizeof(text) - n, "%s" LV_SYMBOL_WARNING " %s%s, since %s", i > 0 ? "\n" : "", what,
			      now, from);
	}
	set_text(warn_label, text);
	lv_obj_set_hidden(warn_label, n_act == 0);

	text[0] = '\0';
	if (n_past > 0) {
		threshold_text(node, past[0].quantity, past[0].kind, past[0].limit, what, sizeof(what));
		time_of(past[0].since_ms, from, sizeof(from));
		time_of(past[0].end_ms, to, sizeof(to));
		snprintf(text, sizeof(text), "Last warning: %s  %s - %s", what, from, to);
	}
	set_text(warn_past_label, text);
	lv_obj_set_hidden(warn_past_label, n_past == 0);
}

static void update(void)
{
	struct implab_node node;
	struct implab_node_last last;
	char text[112];

	if (implab_nodes_get(selected, &node) != 0) {
		if (forget == FORGET_WAITING) {
			forget = FORGET_IDLE;
			ui_show_later(UI_SCREEN_NODES); /* the node confirmed: removed */
		}
		return;
	}
	if (forget == FORGET_WAITING && !implab_nodes_command_waiting(selected, NULL)) {
		forget = FORGET_NO_ANSWER; /* all tries used */
		lv_label_set_text(ask_label, LV_SYMBOL_WARNING " No answer: tap " LV_SYMBOL_TRASH
					     " again to forget only on Imp Nexus");
	}
	bool have = implab_nodes_ble_last(selected, &last) == 0;

	update_readings(&node, &last, have);
	update_errors();
	update_warnings(&node, &last, have);
	if (have) {
		char when[16];
		unsigned int ago = (unsigned int)((k_uptime_get() - last.uptime_ms) / 1000);

		time_of(last.uptime_ms, when, sizeof(when));
		snprintf(text, sizeof(text), "Last data %s (%u s ago), RSSI %d dBm", when, ago, last.rssi);
		if (implab_nodes_ble_is_active(selected)) {
			char span[20];
			size_t n = strlen(text);

			implab_value_format_duration((int32_t)MIN((k_uptime_get() - last.contact_since_ms) / 1000, INT32_MAX),
						     span, sizeof(span));
			snprintf(&text[n], sizeof(text) - n, "\nConnected for %s", span);
		}
	} else {
		snprintf(text, sizeof(text), "No data since start");
	}
	set_text(link_label, text);
}

static lv_obj_t *icon_button(lv_obj_t *parent, const char *symbol, lv_event_cb_t cb)
{
	lv_obj_t *b = ui_button(parent, symbol, UI_TOUCH_MIN, UI_TOUCH_MIN, cb, NULL);

	lv_obj_set_style_text_font(b, &lv_font_montserrat_24, 0);
	return b;
}

static void create(lv_obj_t *scr)
{
	struct implab_node node;

	forget = FORGET_IDLE;
	if (implab_nodes_get(selected, &node) != 0) {
		ui_status_bar(scr, "Node", UI_SCREEN_NODES);
		lv_label_set_text(lv_label_create(ui_content(scr)), "This node is not known");
		return;
	}
	strcpy(name, node.name);
	ui_status_bar(scr, node.name, UI_SCREEN_NODES);
	lv_obj_t *area = ui_content(scr);

	/* Readings: two columns in the larger font. */
	lv_obj_t *table = ui_row(area);

	lv_obj_set_style_text_font(table, &lv_font_montserrat_24, 0); /* inherited by both columns */
	names_label = lv_label_create(table);
	lv_obj_set_width(names_label, LV_PCT(55));
	values_label = lv_label_create(table);
	lv_obj_set_flex_grow(values_label, 1);

	error_label = lv_label_create(area);
	lv_obj_set_width(error_label, LV_PCT(100));
	lv_obj_set_style_text_color(error_label, lv_palette_main(LV_PALETTE_RED), 0);
	lv_label_set_text(error_label, "");
	warn_label = lv_label_create(area);
	lv_obj_set_width(warn_label, LV_PCT(100));
	lv_obj_set_style_text_color(warn_label, lv_palette_darken(LV_PALETTE_ORANGE, 2), 0);
	lv_label_set_text(warn_label, "");
	warn_past_label = lv_label_create(area);
	lv_obj_set_width(warn_past_label, LV_PCT(100));
	lv_label_set_text(warn_past_label, "");
	past_label = lv_label_create(area);
	lv_obj_set_width(past_label, LV_PCT(100));
	lv_label_set_text(past_label, "");
	link_label = lv_label_create(area);
	lv_obj_set_width(link_label, LV_PCT(100));
	lv_label_set_text(link_label, "");

	/* Asks before forgetting; then the actions, on the right. */
	ask_label = lv_label_create(area);
	lv_obj_set_width(ask_label, LV_PCT(100));
	lv_label_set_text(ask_label, "");
	lv_obj_set_hidden(ask_label, true); /* until asked */
	lv_obj_t *bottom = ui_row(area);

	lv_obj_set_flex_align(bottom, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	icon_button(bottom, "i", on_info);
	icon_button(bottom, LV_SYMBOL_IMAGE, on_chart);
	icon_button(bottom, LV_SYMBOL_LIST, on_history);
	icon_button(bottom, LV_SYMBOL_SETTINGS, on_settings);
	icon_button(bottom, LV_SYMBOL_EDIT, on_name);
	forget_button = icon_button(bottom, LV_SYMBOL_TRASH, on_forget);
	update();
}

const struct ui_screen ui_screen_node = {
	.create = create,
	.update = update,
};
