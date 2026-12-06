/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Groups of the Settings screen, as tiles like Settings itself (ui_grid(), the same size), each with what it is now:
 * Time (Date & time, Time zone), Network (Wi-Fi, Web page), Device (Name, Logs, Info),
 * Security (PIN; later the server's consents and one-time codes; its history is the Security tab of Logs). Back from a screen of a group returns to the group, back from a group to Settings.
 * New settings go into these groups (the server's consent list and one-time codes into Security), a new group is a
 * new tile on Settings.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/clock.h>
#include <implab/config.h>
#include <implab/pin.h>

#include "../ui_internal.h"

/* ---- Time ---- */

static lv_obj_t *datetime_value;
static lv_obj_t *zone_value;

static void time_update(void)
{
	struct implab_datetime now;
	int offset;
	enum implab_dst dst;
	char text[32];

	if (datetime_value == NULL) {
		return;
	}
	if (implab_clock_is_set() && implab_clock_get(&now) == 0) {
		snprintf(text, sizeof(text), "%04u-%02u-%02u\n%02u:%02u", now.year, now.month, now.day, now.hour,
			 now.minute);
	} else {
		snprintf(text, sizeof(text), LV_SYMBOL_WARNING " not set");
	}
	ui_grid_tile_set(datetime_value, text);
	implab_clock_zone(&offset, &dst);
	ui_zone_text(text, sizeof(text), offset, dst);
	ui_grid_tile_set(zone_value, text);
}

static void time_create(lv_obj_t *scr)
{
	datetime_value = NULL;
	ui_status_bar(scr, "Time", UI_SCREEN_SETTINGS);
	lv_obj_t *grid = ui_grid(ui_content(scr), UI_GRID_SETTINGS);

	datetime_value = ui_grid_tile(grid, LV_SYMBOL_EDIT "  Date & time", UI_SCREEN_DATETIME);
	zone_value = ui_grid_tile(grid, LV_SYMBOL_GPS "  Time zone", UI_SCREEN_TIMEZONE);
	time_update();
}

const struct ui_screen ui_screen_settings_time = {
	.create = time_create,
	.update = time_update,
};

/* ---- Network ---- */

static lv_obj_t *wifi_value;
static lv_obj_t *web_value;

static void network_update(void)
{
	char text[64];

	if (wifi_value == NULL) {
		return;
	}
	ui_wifi_state_text(text, sizeof(text));
	ui_grid_tile_set(wifi_value, text);
	if (web_value != NULL) {
		/* Open without a PIN: everyone in the network can read the card (also a warning on Home). */
		ui_grid_tile_set(web_value, !implab_config_web()  ? "Off"
					    : implab_pin_is_set() ? "On"
								  : "On\n" LV_SYMBOL_WARNING " open, no PIN");
	}
}

static void network_create(lv_obj_t *scr)
{
	wifi_value = NULL;
	ui_status_bar(scr, "Network", UI_SCREEN_SETTINGS);
	lv_obj_t *grid = ui_grid(ui_content(scr), UI_GRID_SETTINGS);

	wifi_value = ui_grid_tile(grid, LV_SYMBOL_WIFI "  Wi-Fi", UI_SCREEN_WIFI);
	/* The local page is an add-on (CONFIG_IMPLAB_UI_WEB): no tile in a firmware without it. */
	web_value = IS_ENABLED(CONFIG_IMPLAB_UI_WEB) ? ui_grid_tile(grid, LV_SYMBOL_UPLOAD "  Web page", UI_SCREEN_WEB)
						     : NULL;
	network_update();
}

const struct ui_screen ui_screen_settings_network = {
	.create = network_create,
	.update = network_update,
};

/* ---- Device ---- */

static char name[IMPLAB_NODE_NAME_MAX + 1];

static bool name_valid(const char *text)
{
	return implab_node_name_is_valid(text);
}

static int name_save(const char *text)
{
	return ui_saved(implab_config_set_name(text));
}

static const struct ui_text_request name_request = {
	.title = "Imp Nexus name",
	.value = name,
	.accepted = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-.",
	.max_len = IMPLAB_NODE_NAME_MAX,
	.valid = name_valid,
	.save = name_save,
	.invalid = LV_SYMBOL_WARNING " Invalid name",
	.back = UI_SCREEN_SETTINGS_DEVICE,
};

static void on_name(lv_event_t *e)
{
	ARG_UNUSED(e);
	implab_config_name(name, sizeof(name));
	ui_text_edit(&name_request);
}

static void device_create(lv_obj_t *scr)
{
	char text[48];

	ui_status_bar(scr, "Device", UI_SCREEN_SETTINGS);
	lv_obj_t *grid = ui_grid(ui_content(scr), UI_GRID_SETTINGS);

	implab_config_name(name, sizeof(name));
	ui_grid_tile_set(ui_grid_tile_action(grid, LV_SYMBOL_HOME "  Name", on_name, NULL), name);
	ui_grid_tile_set(ui_grid_tile(grid, LV_SYMBOL_FILE "  Logs", UI_SCREEN_LOGS), "events, log");
	snprintf(text, sizeof(text), "firmware %s", ui_info()->version);
	ui_grid_tile_set(ui_grid_tile(grid, LV_SYMBOL_LIST "  Info", UI_SCREEN_INFO), text);
}

const struct ui_screen ui_screen_settings_device = {
	.create = device_create,
	.update = NULL,
};

/* ---- Security ---- */

static void security_create(lv_obj_t *scr)
{
	ui_status_bar(scr, "Security", UI_SCREEN_SETTINGS);
	lv_obj_t *grid = ui_grid(ui_content(scr), UI_GRID_SETTINGS);

	ui_grid_tile_set(ui_grid_tile(grid, LV_SYMBOL_EYE_CLOSE "  PIN", UI_SCREEN_PIN),
			 implab_pin_is_set() ? "set" : LV_SYMBOL_WARNING " not set");
}

const struct ui_screen ui_screen_settings_security = {
	.create = security_create,
	.update = NULL,
};
