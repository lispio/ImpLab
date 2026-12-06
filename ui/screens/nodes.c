/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nodes screen (Settings -> Nodes): the nodes known to the nexus as tiles, in the places they have on
 * All nodes (the order of every screen: Home, All nodes, Warnings, here), 5 per page:
 *
 *   [<]  Page 1/2           [+] [>]      pages; + adds a node (UI_SCREEN_NODE_JOIN, with the PIN)
 *   [Kitchen ] [Cellar  ] [Garage  ]
 *   [Attic   ] [Garden  ] [Move Gar]     6th tile: while moving, the node and [<] [>] [OK]
 *                         [< > OK  ]
 *
 * A tap on a tile opens the node's screen (UI_SCREEN_NODE: name, readings, forget). Holding a tile moves
 * it (its background turns blue): the arrows of the 6th tile move it one place earlier or later
 * (implab_nodes_move(); the page follows it), a tap on another tile moves that one instead, OK ends. A
 * change, so with the PIN when one is set. The tiles show the name, the node_id and the state.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>

#include <implab/nodes.h>
#include <implab/nodes_ble.h>

#include "../ui_internal.h"

#define SHOWN 5 /* tiles of nodes on a page; the 6th is for moving */

static lv_obj_t *value_labels[SHOWN];
static uint16_t shown_ids[SHOWN];
static size_t shown;
static size_t page;
static uint16_t moving;  /* the node being moved, 0: none */
static bool rebuilding;  /* the screen built again by this screen (a move, a page): moving goes on */

/* "Active 12 s, -60 dBm", or "no data 5 min" with a warning when silent (implab_nodes_silent_ms()). */
void ui_node_state_text(uint16_t node_id, char *text, size_t size)
{
	struct implab_node_last last;

	if (implab_nodes_ble_last(node_id, &last) != 0) {
		snprintf(text, size, LV_SYMBOL_WARNING " no data since start");
		return;
	}
	unsigned int ago = (unsigned int)((k_uptime_get() - last.uptime_ms) / 1000);

	if (implab_nodes_ble_is_active(node_id)) {
		snprintf(text, size, "Active %u s, %d dBm", ago, last.rssi);
	} else if (ago < 60) {
		snprintf(text, size, LV_SYMBOL_WARNING " no data %u s", ago);
	} else if (ago < 3600) {
		snprintf(text, size, LV_SYMBOL_WARNING " no data %u min", ago / 60);
	} else {
		snprintf(text, size, LV_SYMBOL_WARNING " no data %u h", ago / 3600);
	}
}

static void show_last(size_t i)
{
	char text[40];

	ui_node_state_text(shown_ids[i], text, sizeof(text));
	if (strcmp(lv_label_get_text(value_labels[i]), text) != 0) {
		lv_label_set_text(value_labels[i], text);
	}
}

static void rebuild(void)
{
	rebuilding = true;
	ui_show_later(UI_SCREEN_NODES);
}

/* A tap: the node's screen, or while moving, move this one instead. */
static void on_tile(lv_event_t *e)
{
	uint16_t id = (uint16_t)(uintptr_t)lv_event_get_user_data(e);

	if (moving != 0) {
		moving = id;
		rebuild();
		return;
	}
	ui_node_select(id);
	ui_show_later(UI_SCREEN_NODE);
}

/* Holding a tile: move it. */
static void on_hold(lv_event_t *e)
{
	if (ui_is_locked()) {
		ui_unlock_then(UI_SCREEN_NODES);
		return;
	}
	moving = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
	rebuild();
}

/* < or >: one place earlier or later; the page follows the node. */
static void on_move(lv_event_t *e)
{
	int dir = (int)(intptr_t)lv_event_get_user_data(e);
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];

	if (ui_is_locked()) {
		ui_unlock_then(UI_SCREEN_NODES);
		return;
	}
	if (ui_saved(implab_nodes_move(moving, dir)) != 0) { /* -EINVAL: already the first or the last */
		return;
	}
	size_t n = implab_nodes_list(ids, ARRAY_SIZE(ids));

	for (size_t i = 0; i < n; i++) {
		if (ids[i] == moving) {
			page = i / SHOWN;
		}
	}
	rebuild();
}

static void on_done(lv_event_t *e)
{
	ARG_UNUSED(e);
	moving = 0;
	rebuild();
}

static void on_page(lv_event_t *e)
{
	page = (size_t)((intptr_t)page + (intptr_t)lv_event_get_user_data(e));
	rebuild();
}

static void on_add(lv_event_t *e)
{
	ARG_UNUSED(e);
	moving = 0;
	ui_show_later(UI_SCREEN_NODE_JOIN); /* the join screen asks for the PIN */
}

/* Shared styles: a style set on each object would take LVGL memory for each. */
static lv_style_t row_style;    /* the top row */
static lv_style_t square_style; /* the buttons */
static lv_style_t low_style;    /* the tiles: lower than on Home, under the top row */
static lv_style_t moving_style; /* the tile being moved */
static lv_style_t narrow_style; /* the three buttons of the 6th tile: 44 x 44 to fit its width */

static void styles_init(void)
{
	static bool done;

	if (done) {
		return;
	}
	done = true;
	lv_style_init(&row_style);
	lv_style_set_width(&row_style, LV_PCT(100));
	lv_style_set_height(&row_style, 44);
	lv_style_set_layout(&row_style, LV_LAYOUT_FLEX);
	lv_style_set_flex_flow(&row_style, LV_FLEX_FLOW_ROW);
	lv_style_set_flex_cross_place(&row_style, LV_FLEX_ALIGN_CENTER);
	lv_style_set_flex_track_place(&row_style, LV_FLEX_ALIGN_CENTER);
	lv_style_set_pad_column(&row_style, UI_GAP);
	lv_style_init(&square_style);
	lv_style_set_width(&square_style, UI_TOUCH_MIN);
	lv_style_set_height(&square_style, 44);
	lv_style_set_pad_all(&square_style, 0);
	lv_style_set_layout(&square_style, LV_LAYOUT_FLEX);
	lv_style_set_flex_main_place(&square_style, LV_FLEX_ALIGN_CENTER);
	lv_style_set_flex_cross_place(&square_style, LV_FLEX_ALIGN_CENTER);
	lv_style_set_flex_track_place(&square_style, LV_FLEX_ALIGN_CENTER);
	lv_style_init(&low_style);
	lv_style_set_height(&low_style, (LV_VER_RES - UI_BAR_HEIGHT - 2 * UI_GAP - 44 - 2 * UI_GAP) / 2);
	lv_style_init(&moving_style);
	lv_style_set_bg_color(&moving_style, lv_palette_lighten(LV_PALETTE_BLUE, 3));
	lv_style_set_border_color(&moving_style, lv_palette_main(LV_PALETTE_BLUE));
	lv_style_set_border_width(&moving_style, 3);
	lv_style_init(&narrow_style);
	lv_style_set_width(&narrow_style, 44);
}

static lv_obj_t *square_button(lv_obj_t *parent, const char *symbol, lv_event_cb_t cb, void *user_data,
			       bool enabled)
{
	lv_obj_t *b = lv_button_create(parent);

	lv_obj_add_style(b, &square_style, 0);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
	lv_label_set_text(lv_label_create(b), symbol);
	lv_obj_set_state(b, LV_STATE_DISABLED, !enabled);
	return b;
}

static lv_obj_t *tile(lv_obj_t *parent, const char *title)
{
	lv_obj_t *t = ui_tile(parent, title);

	lv_obj_add_style(t, &low_style, 0);
	lv_label_set_long_mode(lv_obj_get_child(t, 0), LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_width(lv_obj_get_child(t, 0), LV_PCT(100));
	return t;
}

static void create(lv_obj_t *scr)
{
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t pages = MAX((size_t)1, (known + SHOWN - 1) / SHOWN);
	struct implab_node node;
	char text[IMPLAB_NODE_NAME_MAX + 16];

	styles_init();
	if (!rebuilding || implab_nodes_get(moving, &node) != 0) {
		moving = 0; /* opened anew, or the node is gone */
	}
	rebuilding = false;
	ui_status_bar(scr, "Nodes", UI_SCREEN_SETTINGS);
	/* Back from the join screen ends the join window. */
	implab_nodes_ble_join_close();

	lv_obj_t *area = ui_content(scr);

	page = MIN(page, pages - 1);
	lv_obj_t *top = lv_obj_create(area);

	lv_obj_remove_style_all(top);
	lv_obj_add_style(top, &row_style, 0);
	square_button(top, LV_SYMBOL_LEFT, on_page, (void *)(intptr_t)-1, page > 0);
	lv_obj_t *label = lv_label_create(top);

	lv_label_set_text_fmt(label, "Page %u/%u", (unsigned int)page + 1, (unsigned int)pages);
	lv_obj_set_flex_grow(label, 1);
	square_button(top, LV_SYMBOL_PLUS, on_add, NULL, true);
	square_button(top, LV_SYMBOL_RIGHT, on_page, (void *)(intptr_t)1, page + 1 < pages);

	shown = 0;
	for (size_t i = page * SHOWN; i < known && shown < SHOWN; i++, shown++) {
		shown_ids[shown] = ids[i];
		implab_nodes_get(ids[i], &node);
		lv_obj_t *t = tile(area, node.name);

		if (node.id == moving) {
			lv_obj_add_style(t, &moving_style, 0);
		}
		lv_obj_set_clickable(t, true);
		lv_obj_add_event_cb(t, on_tile, LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)node.id);
		lv_obj_add_event_cb(t, on_hold, LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)node.id);
		lv_label_set_text_fmt(lv_label_create(t), "(%u)", node.id);
		value_labels[shown] = lv_label_create(t);
		lv_obj_set_width(value_labels[shown], LV_PCT(100));
		lv_label_set_text(value_labels[shown], "");
		show_last(shown);
	}
	if (known == 0) {
		lv_label_set_text(lv_label_create(area), "No nodes yet: + adds one");
		return;
	}
	/* The 6th tile: moving. */
	size_t at = 0;

	for (size_t i = 0; i < known; i++) {
		at = ids[i] == moving ? i : at;
	}
	if (moving == 0 || implab_nodes_get(moving, &node) != 0) {
		lv_obj_t *hint = tile(area, "Order");

		lv_obj_set_width(lv_label_create(hint), LV_PCT(100));
		lv_label_set_text(lv_obj_get_child(hint, 1), "Hold a node to move it");
		return;
	}
	snprintf(text, sizeof(text), "Move %s", node.name);
	lv_obj_t *move = tile(area, text);
	lv_obj_t *row = lv_obj_create(move);

	lv_obj_remove_style_all(row);
	lv_obj_add_style(row, &row_style, 0);
	lv_obj_set_style_pad_column(row, 0, 0); /* 3 x 44 px in the 137 px inside the tile: spread out */
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_add_style(square_button(row, LV_SYMBOL_LEFT, on_move, (void *)(intptr_t)-1, at > 0), &narrow_style, 0);
	lv_obj_add_style(square_button(row, LV_SYMBOL_RIGHT, on_move, (void *)(intptr_t)1, at + 1 < known), &narrow_style,
			 0);
	lv_obj_add_style(square_button(row, LV_SYMBOL_OK, on_done, NULL, true), &narrow_style, 0);
}

static void update(void)
{
	for (size_t i = 0; i < shown; i++) {
		show_last(i);
	}
}

const struct ui_screen ui_screen_nodes = {
	.create = create,
	.update = update,
};
