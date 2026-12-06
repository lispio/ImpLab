/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Joining a node (protected by the PIN): the join window is open for 2 minutes and lists the nodes that
 * ask to join, each a button of two lines: the node type code large (from the request, not signed: a label), the
 * node_uuid small under it (shown in the node's log at its start: which node it really is), and the signal
 * strength. A tap on a node accepts it: the nexus connects and exchanges the keys (include/implab/nodes_ble.h).
 *
 *   [ IL-TH1                         -62 dBm  ✓ ]
 *   [ 41e0e09e-294e...  (known)                 ]
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/nodes_ble.h>

#include "../ui_internal.h"

static struct implab_join_request requests[IMPLAB_NODES_BLE_REQUESTS_MAX];
static size_t listed;
static lv_obj_t *list;
static lv_obj_t *state_label;
/* Shared styles (one for all rows, not a property per object: LVGL memory). */
static lv_style_t row_style;
static lv_style_t type_style;
static bool styles_ready;

static void on_request(lv_event_t *e)
{
	size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);

	if (i < listed) {
		implab_nodes_ble_join_accept(requests[i].uuid);
	}
}

static void show_requests(void)
{
	struct implab_join_request now[IMPLAB_NODES_BLE_REQUESTS_MAX];
	size_t n = implab_nodes_ble_join_requests(now, ARRAY_SIZE(now));

	/* Rebuild the list only when it changes (not for every RSSI change). */
	bool same = n == listed;

	for (size_t i = 0; i < n && same; i++) {
		same = memcmp(now[i].uuid, requests[i].uuid, sizeof(now[i].uuid)) == 0;
	}
	if (same) {
		return;
	}
	memcpy(requests, now, sizeof(now));
	listed = n;
	lv_obj_clean(list);
	if (!styles_ready) {
		lv_style_init(&row_style);
		lv_style_set_height(&row_style, UI_TOUCH_MIN + 16); /* two lines */
		lv_style_init(&type_style);
		lv_style_set_text_font(&type_style, &lv_font_montserrat_24);
		styles_ready = true;
	}
	for (size_t i = 0; i < n; i++) {
		const uint8_t *u = requests[i].uuid;
		char text[48];
		lv_obj_t *value = ui_action_row(list, requests[i].type, on_request, (void *)(uintptr_t)i);
		lv_obj_t *row = lv_obj_get_parent(value);
		lv_obj_t *type = lv_obj_get_child(row, 0);

		lv_obj_add_style(row, &row_style, 0);
		lv_obj_add_style(type, &type_style, 0);
		lv_obj_align(type, LV_ALIGN_TOP_LEFT, 0, 0);

		lv_obj_t *uuid = lv_label_create(row);

		snprintf(text, sizeof(text), "%02x%02x%02x%02x-%02x%02x-%02x%02x...%s", u[0], u[1], u[2], u[3], u[4],
			 u[5], u[6], u[7], requests[i].known ? "  (known)" : "");
		lv_label_set_text(uuid, text);
		lv_obj_align(uuid, LV_ALIGN_BOTTOM_LEFT, 0, 0);
		snprintf(text, sizeof(text), "%d dBm  " LV_SYMBOL_OK, requests[i].rssi);
		lv_label_set_text(value, text);
	}
}

static void update(void)
{
	uint16_t node_id;
	char text[80];

	switch (implab_nodes_ble_join_state(&node_id)) {
	case IMPLAB_JOIN_OPEN:
		show_requests();
		snprintf(text, sizeof(text), listed > 0 ? "Tap the node to add" : "Looking for nodes...");
		break;
	case IMPLAB_JOIN_JOINING:
		snprintf(text, sizeof(text), "Joining...");
		break;
	case IMPLAB_JOIN_DONE:
		snprintf(text, sizeof(text), LV_SYMBOL_OK " Joined as node %u", node_id);
		break;
	case IMPLAB_JOIN_FAILED: {
		/* The code leads to the causes and what to do (doc/devices.md, "Błędy dołączania"). */
		uint16_t why = implab_nodes_ble_join_error();

		snprintf(text, sizeof(text), LV_SYMBOL_WARNING " " IMPLAB_CODE_FMT " %s", IMPLAB_CODE_ARG(why),
			 implab_error_text(why));
		break;
	}
	default:
		snprintf(text, sizeof(text), "Closed (2 minutes passed)");
		break;
	}
	if (strcmp(lv_label_get_text(state_label), text) != 0) {
		lv_label_set_text(state_label, text);
	}
}

static void create(lv_obj_t *scr)
{
	ui_status_bar(scr, "Add node", UI_SCREEN_NODES);

	lv_obj_t *area = ui_content(scr);

	state_label = lv_label_create(area);
	lv_obj_set_width(state_label, LV_PCT(100));
	lv_label_set_text(state_label, "");
	list = ui_column(area);
	listed = 0;
	implab_nodes_ble_join_open();
	update();
}

const struct ui_screen ui_screen_node_join = {
	.create = create,
	.update = update,
};
