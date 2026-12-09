/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Settings screen: the groups as tiles, each with a short summary (ui/screens/settings_groups.c):
 *
 *   [ Time            ] [ Nodes           ] [ Network         ]
 *   [ 2026-12-01 14:05] [ 3, 2 active     ] [ Connected,      ]
 *   [ UTC+1           ] [                 ] [ 192.168.0.23    ]
 *   [ Device          ] [ Security        ]
 *   [ Cellar          ] [ PIN set         ]
 *   [ firmware 0.0.1  ] [                 ]
 *
 * A tile is orange while its summary has a warning sign (time not set, a node warning, Wi-Fi problem, no PIN), so
 * what needs attention shows without opening every group. A new group is one more tile (6 without scrolling; the
 * groups have the same tiles). Browsing needs no PIN; changes do when one is set (ui_is_locked()).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/clock.h>
#include <implab/config.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>
#include <implab/pin.h>

#include "../ui_internal.h"

static lv_obj_t *time_value;
static lv_obj_t *nodes_value;
static lv_obj_t *network_value;
static lv_obj_t *device_value;
static lv_obj_t *security_value;

static void update(void)
{
	struct implab_datetime now;
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	char name[IMPLAB_NODE_NAME_MAX + 1];
	int offset;
	enum implab_dst dst;
	char zone[24];
	char text[80];

	if (time_value == NULL) {
		return;
	}
	implab_clock_zone(&offset, &dst);
	ui_zone_text(zone, sizeof(zone), offset, dst);
	if (implab_clock_is_set() && implab_clock_get(&now) == 0) {
		snprintf(text, sizeof(text), "%04u-%02u-%02u %02u:%02u\n%s", now.year, now.month, now.day, now.hour,
			 now.minute, zone);
	} else {
		snprintf(text, sizeof(text), LV_SYMBOL_WARNING " not set\n%s", zone);
	}
	ui_grid_tile_set(time_value, text);

	/* The warnings of the nodes (thresholds, errors, no data), as in the Warnings list. */
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t warnings = 0;

	for (size_t i = 0; i < known; i++) {
		warnings += implab_attention_collect(ids[i], 0, NULL, 0);
	}
	int n = known == 0 ? snprintf(text, sizeof(text), "none")
			   : snprintf(text, sizeof(text), "%u, %u active", (unsigned int)known,
				      (unsigned int)MIN(implab_nodes_ble_active(), known));

	if (warnings > 0 && n > 0 && n < (int)sizeof(text)) {
		snprintf(&text[n], sizeof(text) - n, "\n" LV_SYMBOL_WARNING " %u warning%s", (unsigned int)warnings,
			 warnings == 1 ? "" : "s");
	}
	ui_grid_tile_set(nodes_value, text);

	ui_wifi_state_text(text, sizeof(text));
	ui_grid_tile_set(network_value, text);

	implab_config_name(name, sizeof(name));
	snprintf(text, sizeof(text), "%s\nfirmware %s", name, ui_info()->version);
	ui_grid_tile_set(device_value, text);

	ui_grid_tile_set(security_value, implab_pin_is_set() ? "PIN set" : LV_SYMBOL_WARNING " PIN not set");
}

static void create(lv_obj_t *scr)
{
	time_value = NULL;
	ui_status_bar(scr, "Settings", UI_SCREEN_HOME);
	lv_obj_t *area = ui_content(scr);
	lv_obj_t *grid = ui_grid(area, UI_GRID_SETTINGS);

	time_value = ui_grid_tile(grid, LV_SYMBOL_BELL "  Time", UI_SCREEN_SETTINGS_TIME);
	nodes_value = ui_grid_tile(grid, LV_SYMBOL_BLUETOOTH "  Nodes", UI_SCREEN_NODES);
	network_value = ui_grid_tile(grid, LV_SYMBOL_WIFI "  Network", UI_SCREEN_SETTINGS_NETWORK);
	device_value = ui_grid_tile(grid, LV_SYMBOL_SETTINGS "  Device", UI_SCREEN_SETTINGS_DEVICE);
	security_value = ui_grid_tile(grid, LV_SYMBOL_EYE_CLOSE "  Security", UI_SCREEN_SETTINGS_SECURITY);
	update();
}

const struct ui_screen ui_screen_settings = {
	.create = create,
	.update = update,
};
