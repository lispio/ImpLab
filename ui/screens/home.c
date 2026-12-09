/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Home screen and All nodes: dashboards of tiles (doc/devices.md, "Home screen"), three per row, two rows,
 * one page of at most 6 tiles, so the screen memory does not grow with the number of nodes.
 *
 * - Home: the nexus's tile, the nodes (not the offline ones, switched off on purpose) and, when there
 *   are more nodes than fit, an "All nodes" tile. The page is built again when the set of nodes changes.
 * - All nodes: every known node, 5 per page, silent ones in grey with a warning; the 6th tile turns the
 *   pages.
 *
 * Nodes in the order set in Settings -> Nodes (implab_nodes_list(); ui/screens/nodes.c). A node tile shows its
 * name and how long ago its data came, with the node's interval when the nexus knows it ("7/10 s"), and
 * its first two quantities. A node is silent ("late") after two missed reports (implab_nodes_silent_ms()):
 * grey with a warning and how long it is quiet ("! 25 s", "! 5 min"). Below the values: LMT, the time of
 * the last message ("LMT 16:05:12", or "LMT 11-22 16:05" on another day), and while the node is not
 * silent, how long the contact lasts without a break ("up 3d 04:12:09", counted every second; it starts
 * again after a silence, a restart of the node or of the nexus). A threshold warning makes the tile
 * orange and takes the place of "up", short ("! Temp >, Hum <"; the details on the node's screen). An offline node is
 * grey with "offline" (only in All nodes). A node with a sensor error is red with its code instead of the values ("E1201",
 * "read error"): error before silent before OK. Touching a tile opens the node's screen.
 * Warnings such as "time not set" are in the status bar, so the tiles never move.
 * Units come from the quantity name for now (implab_quantity_unit()).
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

struct node_tile {
	uint16_t id;
	lv_obj_t *tile;
	lv_obj_t *title; /* name and how long ago the data came */
	lv_obj_t *main;  /* first quantity, large */
	lv_obj_t *second;
	lv_obj_t *lmt;   /* time of the last message */
	lv_obj_t *up;    /* how long the contact lasts */
	bool inactive;
	bool error;
	bool warning; /* orange: a threshold warning */
};

#define PAGE_TILES 6

static struct node_tile tiles[PAGE_TILES];
static size_t tile_count;
static uint16_t home_active[PAGE_TILES]; /* the active nodes Home shows, to notice a change */
static size_t home_active_count;
static size_t all_page;

static void set_text(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0) {
		lv_label_set_text(label, text);
	}
}

static void on_tile(lv_event_t *e)
{
	ui_node_select((uint16_t)(uintptr_t)lv_event_get_user_data(e));
	ui_show_later(UI_SCREEN_NODE);
}

static void update_tile(struct node_tile *t)
{
	struct implab_node node;
	struct implab_node_last last;
	char text[64];

	if (implab_nodes_get(t->id, &node) != 0) {
		return;
	}
	bool have = implab_nodes_ble_last(t->id, &last) == 0;
	unsigned int ago = have ? (unsigned int)((k_uptime_get() - last.uptime_ms) / 1000) : 0;
	bool active = implab_nodes_ble_is_active(t->id);
	uint16_t interval = implab_nodes_interval(t->id);
	lv_obj_t *lines[2] = {t->main, t->second};
	struct implab_node_error err = {0};

	implab_nodes_error_get(t->id, &err);

	for (int i = 0; i < 2; i++) {
		const struct implab_node_quantity *q = i < node.count ? &node.quantities[i] : NULL;
		const struct implab_imptalk_value *v = NULL;

		for (uint8_t r = 0; have && q != NULL && r < last.readings.count; r++) {
			if (last.readings.values[r].sensor == q->sensor && last.readings.values[r].quantity == q->quantity) {
				v = &last.readings.values[r];
			}
		}
		if (q == NULL) {
			text[0] = '\0';
		} else if (v == NULL) {
			snprintf(text, sizeof(text), i == 0 ? "--%.23s" : "%.23s --", i == 0 ? implab_quantity_unit(q->name) : q->name);
		} else {
			char value[16];
			const char *unit = implab_quantity_unit(q->name);

			implab_quantity_format(q->name, v->value, q->decimals, value, sizeof(value));
			if (i == 0 || unit[0] != '\0') {
				snprintf(text, sizeof(text), "%s%s", value, unit);
			} else {
				snprintf(text, sizeof(text), "%s %s", q->name, value); /* no unit: the name says what it is */
			}
		}
		set_text(lines[i], text);
	}
	/* LMT: the time of the last message; up: how long the contact lasts without a break (while it lasts). */
	struct implab_datetime when;
	struct implab_datetime today;

	text[0] = '\0';
	if (have && implab_clock_at_uptime(last.uptime_ms, &when, NULL) && implab_clock_get(&today) == 0) {
		if (when.year == today.year && when.month == today.month && when.day == today.day) {
			snprintf(text, sizeof(text), "LMT %02u:%02u:%02u", when.hour, when.minute, when.second);
		} else {
			snprintf(text, sizeof(text), "LMT %02u-%02u %02u:%02u", when.month, when.day, when.hour, when.minute);
		}
	}
	set_text(t->lmt, text);
	text[0] = '\0';
	if (active) {
		char span[20];

		implab_value_format_duration((int32_t)MIN((k_uptime_get() - last.contact_since_ms) / 1000, INT32_MAX), span,
					     sizeof(span));
		snprintf(text, sizeof(text), "up %s", span);
	}
	/* A threshold warning takes the place of "up" (orange tile, unless red for an error). */
	struct implab_node_warning_active act[2 * IMPLAB_IMPTALK_MAX_VALUES];
	struct implab_node_warnings cfg = {0};
	size_t warnings = implab_nodes_warnings_active(t->id, act, ARRAY_SIZE(act));

	implab_nodes_warnings_get(t->id, &cfg);
	if (warnings > 0) {
		/* Short, so it fits: "! Temp >, Hum <" (the details are on the node's screen). */
		int n = snprintf(text, sizeof(text), LV_SYMBOL_WARNING);

		for (size_t i = 0; i < MIN(warnings, (size_t)2) && n > 0 && n < (int)sizeof(text); i++) {
			char name[8];

			implab_quantity_short(node.quantities[act[i].quantity].name, name, sizeof(name));
			n += snprintf(&text[n], sizeof(text) - n, "%s %s %s", i > 0 ? "," : "", name,
				      act[i].kind == IMPLAB_WARNING_ABOVE ? ">" : "<");
		}
		if (warnings > 2 && n > 0 && n < (int)sizeof(text)) {
			snprintf(&text[n], sizeof(text) - n, " +%u", (unsigned int)(warnings - 2));
		}
	}
	set_text(t->up, text);
	bool orange = warnings > 0 && err.code == 0;

	if (t->warning != orange) {
		t->warning = orange;
		if (orange) {
			lv_obj_add_style(t->tile, &ui_style_warning, 0);
		} else {
			lv_obj_remove_style(t->tile, &ui_style_warning, 0);
		}
	}
	if (err.code != 0) {
		snprintf(text, sizeof(text), IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(err.code));
		set_text(t->main, text);
		set_text(t->second, implab_error_text(err.code));
	}
	if (t->error != (err.code != 0)) {
		t->error = err.code != 0;
		if (t->error) {
			lv_obj_add_style(t->tile, &ui_style_error, 0);
			lv_obj_add_style(t->main, &ui_style_error_code, 0);
		} else {
			lv_obj_remove_style(t->tile, &ui_style_error, 0);
			lv_obj_remove_style(t->main, &ui_style_error_code, 0);
		}
	}
	char age[16];

	if (cfg.offline) {
		snprintf(age, sizeof(age), "offline"); /* switched off on purpose: no warning */
	} else if (!have) {
		snprintf(age, sizeof(age), LV_SYMBOL_WARNING " no data");
	} else if (active && interval != 0) {
		snprintf(age, sizeof(age), "%u/%u s", ago, interval);
	} else if (active) {
		snprintf(age, sizeof(age), "%u s", ago);
	} else if (ago < 60) {
		snprintf(age, sizeof(age), LV_SYMBOL_WARNING " %u s", ago);
	} else if (ago < 3600) {
		snprintf(age, sizeof(age), LV_SYMBOL_WARNING " %u min", ago / 60);
	} else {
		snprintf(age, sizeof(age), LV_SYMBOL_WARNING " %u h", ago / 3600);
	}
	snprintf(text, sizeof(text), "%s  %s", node.name, age);
	set_text(t->title, text);

	/* Grey for a silent or offline node, unless it is red for an error or orange for a warning. */
	bool grey = (!active || cfg.offline) && err.code == 0 && !orange;

	if (t->inactive != grey) {
		t->inactive = grey;
		if (!grey) {
			lv_obj_remove_style(t->tile, &ui_style_inactive, 0);
		} else {
			lv_obj_add_style(t->tile, &ui_style_inactive, 0);
		}
	}
}

static void update_tiles(void)
{
	for (size_t i = 0; i < tile_count; i++) {
		update_tile(&tiles[i]);
	}
}

/* On Home: every node but the offline ones (switched off on purpose); a silent one with a warning. */
static bool on_home(uint16_t id)
{
	struct implab_node_warnings cfg;

	return implab_nodes_warnings_get(id, &cfg) != 0 || !cfg.offline;
}

static void add_node_tile(lv_obj_t *area, uint16_t id)
{
	struct implab_node node;
	struct node_tile *t = &tiles[tile_count++];

	t->id = id;
	t->inactive = false;
	t->error = false;
	t->warning = false;
	implab_nodes_get(id, &node);
	t->tile = ui_tile(area, node.name);
	t->title = lv_obj_get_child(t->tile, 0);
	/* One line: a long name ends with "...". */
	lv_label_set_long_mode(t->title, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_width(t->title, LV_PCT(100));
	lv_obj_set_clickable(t->tile, true);
	lv_obj_add_event_cb(t->tile, on_tile, LV_EVENT_CLICKED, (void *)(uintptr_t)id);
	t->main = lv_label_create(t->tile);
	lv_obj_add_style(t->main, &ui_style_value, 0);
	lv_label_set_text(t->main, "");
	t->second = lv_label_create(t->tile);
	lv_label_set_text(t->second, "");
	t->lmt = lv_label_create(t->tile);
	lv_label_set_text(t->lmt, "");
	t->up = lv_label_create(t->tile);
	lv_label_set_text(t->up, "");
	update_tile(t);
}

/* ---- Home ---- */

static size_t active_nodes(uint16_t *out, size_t max, size_t *known)
{
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t n = 0;

	*known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	for (size_t i = 0; i < *known && n < max; i++) {
		if (on_home(ids[i])) {
			out[n++] = ids[i];
		}
	}
	return n;
}

static void home_update(void)
{
	uint16_t now[PAGE_TILES];
	size_t known;
	size_t n = active_nodes(now, ARRAY_SIZE(now), &known);

	/* A node became active or silent: build the page again. */
	if (n != home_active_count || memcmp(now, home_active, n * sizeof(now[0])) != 0) {
		ui_show_later(UI_SCREEN_HOME);
		return;
	}
	update_tiles();
}

static void on_all(lv_event_t *e)
{
	ARG_UNUSED(e);
	all_page = 0;
	ui_show_later(UI_SCREEN_ALL_NODES);
}

static void home_create(lv_obj_t *scr)
{
	size_t known;

	ui_status_bar(scr, NULL, UI_SCREEN_COUNT);
	lv_obj_t *area = ui_content(scr);

	/* Nexus tile: the nexus's own temperature and humidity sensor (stage 5). */
	lv_obj_t *tile = ui_tile(area, "Imp Nexus - no reading");
	lv_obj_t *temperature = lv_label_create(tile);

	lv_obj_add_style(temperature, &ui_style_value, 0);
	lv_label_set_text(temperature, "--.- \xc2\xb0" "C");

	lv_obj_t *humidity = lv_label_create(tile);

	lv_obj_set_style_text_font(humidity, &lv_font_montserrat_24, 0);
	lv_label_set_text(humidity, "-- %RH");

	/* Nexus + up to 5 active nodes; with more nodes, 4 and the All nodes tile. */
	home_active_count = active_nodes(home_active, ARRAY_SIZE(home_active), &known);
	bool all_tile = known > PAGE_TILES - 1 || home_active_count < known;
	size_t shown = MIN(home_active_count, (size_t)(all_tile ? PAGE_TILES - 2 : PAGE_TILES - 1));

	tile_count = 0;
	for (size_t i = 0; i < shown; i++) {
		add_node_tile(area, home_active[i]);
	}
	if (all_tile) {
		char text[24];
		lv_obj_t *all = ui_tile(area, "All nodes");
		lv_obj_t *count = lv_label_create(all);

		lv_obj_set_clickable(all, true);
		lv_obj_add_event_cb(all, on_all, LV_EVENT_CLICKED, NULL);
		lv_obj_add_style(count, &ui_style_value, 0);
		lv_label_set_text_fmt(count, "%u", (unsigned int)known);
		snprintf(text, sizeof(text), "%u active", (unsigned int)implab_nodes_ble_active());
		lv_label_set_text(lv_label_create(all), text);
	}
}

const struct ui_screen ui_screen_home = {
	.create = home_create,
	.update = home_update,
};

/* ---- All nodes ---- */

static void on_page(lv_event_t *e)
{
	int step = (int)(intptr_t)lv_event_get_user_data(e);

	all_page = (size_t)((int)all_page + step);
	ui_show_later(UI_SCREEN_ALL_NODES);
}

static void page_button(lv_obj_t *parent, const char *symbol, int step, bool enabled)
{
	lv_obj_set_state(ui_button(parent, symbol, 60, UI_TOUCH_MIN, on_page, (void *)(intptr_t)step), LV_STATE_DISABLED,
			 !enabled);
}

static void all_create(lv_obj_t *scr)
{
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t pages = MAX((size_t)1, (known + PAGE_TILES - 2) / (PAGE_TILES - 1));
	char title[24];

	all_page = MIN(all_page, pages - 1);
	ui_status_bar(scr, "All nodes", UI_SCREEN_HOME);
	lv_obj_t *area = ui_content(scr);

	tile_count = 0;
	for (size_t i = all_page * (PAGE_TILES - 1); i < known && tile_count < PAGE_TILES - 1; i++) {
		add_node_tile(area, ids[i]);
	}
	if (known == 0) {
		lv_label_set_text(lv_label_create(area), "No nodes yet: Settings -> Nodes -> Add node");
		return;
	}
	/* The 6th tile turns the pages. */
	snprintf(title, sizeof(title), "Page %u/%u", (unsigned int)all_page + 1, (unsigned int)pages);
	lv_obj_t *nav = ui_tile(area, title);
	lv_obj_t *row = ui_row(nav);

	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	page_button(row, LV_SYMBOL_LEFT, -1, all_page > 0);
	page_button(row, LV_SYMBOL_RIGHT, 1, all_page + 1 < pages);
}

const struct ui_screen ui_screen_all_nodes = {
	.create = all_create,
	.update = update_tiles,
};
