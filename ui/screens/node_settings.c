/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Node settings (from the node's screen): what the nexus asks the node to do, as tiles like Settings:
 *
 *   [ Report interval ] [ Ping            ] [ Warnings        ]
 *   [ 10 s            ] [ ask now         ] [ 2 thresholds    ]
 *                                           [ no data after 2 ]
 *
 *   Report interval: 2-3600 s on the number keypad (PIN when one is set); Ping: the node answers with its status
 *   (shown in Node info); Warnings: no data, offline, thresholds (ui/screens/node_warnings.c); the Warnings tile
 *   is orange while the node is offline (switched off on purpose: no warnings at all).
 *
 *   <check> set_interval done              how the last command ended, or its error code (E3402 ...)
 *
 * A command reaches the node after its next message (it listens only then); Node info shows the answer.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/errors.h>
#include <implab/nodes.h>

#include "../ui_internal.h"

static char interval_text[8];
static lv_obj_t *interval_value;
static lv_obj_t *ping_value;
static lv_obj_t *result_label;
static lv_obj_t *warnings_value;

void ui_command_result_text(const struct implab_node_command_result *r, char *buf, size_t size)
{
	const char *name = implab_imptalk_command_name(r->code);

	if (r->result == IMPLAB_SUCCESS) {
		snprintf(buf, size, LV_SYMBOL_OK " %s done", name);
	} else {
		snprintf(buf, size, LV_SYMBOL_WARNING " %s " IMPLAB_CODE_FMT " %s", name, IMPLAB_CODE_ARG(r->result),
			 implab_error_text(r->result));
	}
}

static bool interval_valid(const char *text)
{
	char *end;
	long s = strtol(text, &end, 10);

	return text[0] != '\0' && *end == '\0' && s >= IMPLAB_NODES_INTERVAL_MIN && s <= IMPLAB_NODES_INTERVAL_MAX;
}

static int interval_save(const char *text)
{
	return implab_nodes_command(ui_node_selected(), IMPLAB_IMPTALK_CMD_SET_INTERVAL, (int32_t)atoi(text));
}

static const struct ui_text_request interval_request = {
	.title = "Interval (s)",
	.value = interval_text,
	.accepted = "0123456789",
	.max_len = 4,
	.valid = interval_valid,
	.save = interval_save,
	.invalid = LV_SYMBOL_WARNING " 2 to 3600 s",
	.numeric = true,
	.back = UI_SCREEN_NODE_SETTINGS,
};

static void on_interval(lv_event_t *e)
{
	uint16_t s = implab_nodes_interval(ui_node_selected());

	ARG_UNUSED(e);
	snprintf(interval_text, sizeof(interval_text), "%u", s != 0 ? s : CONFIG_IMPLAB_NODES_ACTIVE_S);
	ui_text_edit(&interval_request); /* the text entry asks for the PIN */
}

static void on_ping(lv_event_t *e)
{
	ARG_UNUSED(e);
	implab_nodes_command(ui_node_selected(), IMPLAB_IMPTALK_CMD_PING, 0);
}

/* "2 thresholds\nno data after 2", "offline" (with a warning sign: the tile turns orange). */
static void warnings_text(uint16_t id, char *buf, size_t size)
{
	struct implab_node_warnings w;
	int rules = 0;

	if (implab_nodes_warnings_get(id, &w) != 0) {
		buf[0] = '\0';
		return;
	}
	if (w.offline) {
		snprintf(buf, size, LV_SYMBOL_WARNING " offline");
		return;
	}
	for (size_t i = 0; i < ARRAY_SIZE(w.rules); i++) {
		rules += (w.rules[i].above_on || w.rules[i].below_on) ? 1 : 0;
	}
	if (rules == 0) {
		snprintf(buf, size, "no thresholds\nno data after %u", w.no_data_n);
	} else {
		snprintf(buf, size, "%d threshold%s\nno data after %u", rules, rules == 1 ? "" : "s", w.no_data_n);
	}
}

static void update(void)
{
	uint16_t id = ui_node_selected();
	uint16_t s = implab_nodes_interval(id);
	uint8_t code;
	char text[32];

	if (interval_value == NULL) {
		return; /* the node is not known */
	}
	bool waiting = implab_nodes_command_waiting(id, &code);

	if (waiting && code == IMPLAB_IMPTALK_CMD_SET_INTERVAL) {
		snprintf(text, sizeof(text), "waiting for the node");
	} else if (s != 0) {
		snprintf(text, sizeof(text), "%u s", s);
	} else {
		snprintf(text, sizeof(text), "not known yet");
	}
	ui_grid_tile_set(interval_value, text);
	ui_grid_tile_set(ping_value, waiting && code == IMPLAB_IMPTALK_CMD_PING ? "waiting for the node" : "ask now");
	warnings_text(id, text, sizeof(text));
	ui_grid_tile_set(warnings_value, text);

	/* How the last command ended (not while the next one waits). */
	struct implab_node_command_result r;
	char result[80] = "";

	if (!waiting && implab_nodes_command_result(id, &r) == 0) {
		ui_command_result_text(&r, result, sizeof(result));
	}
	if (strcmp(lv_label_get_text(result_label), result) != 0) {
		lv_label_set_text(result_label, result);
	}
}

static void create(lv_obj_t *scr)
{
	struct implab_node node;

	interval_value = NULL;
	ui_status_bar(scr, "Node settings", UI_SCREEN_NODE);
	lv_obj_t *area = ui_content(scr);

	if (implab_nodes_get(ui_node_selected(), &node) != 0) {
		lv_label_set_text(lv_label_create(area), "This node is not known");
		return;
	}
	lv_obj_t *grid = ui_grid(area, UI_GRID_SETTINGS);

	interval_value = ui_grid_tile_action(grid, "Report interval", on_interval, NULL);
	ping_value = ui_grid_tile_action(grid, "Ping", on_ping, NULL);
	warnings_value = ui_grid_tile(grid, "Warnings", UI_SCREEN_NODE_WARNINGS);
	result_label = lv_label_create(area);
	lv_obj_set_width(result_label, LV_PCT(100));
	lv_label_set_text(result_label, "");
	update();
}

const struct ui_screen ui_screen_node_settings = {
	.create = create,
	.update = update,
};
