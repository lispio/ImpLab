/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * UI screens test (headless display, same LVGL configuration as the nexus):
 *  - every screen can be created and drawn,
 *  - no screen uses more than 90% of the LVGL pool (CONFIG_LV_Z_MEM_POOL_SIZE),
 *  - switching screens does not leak memory (one screen in memory at a time),
 *  - clicking the navigation buttons works (a click deletes the screen that owns the button),
 *  - the Date & time screen: typing on the keypad, invalid dates (leap years), Save sets the clock,
 *  - the Logs screen shows the latest events and log lines,
 *  - the Wi-Fi switch on the Settings screen changes the setting,
 *  - the nexus name typed on the keyboard (keys do not repeat, invalid names are not saved),
 *  - the PIN: set it, protected screens ask for it, wrong PIN, unlocked until Home or 2 minutes idle,
 *  - the Wi-Fi screen and the status bar icon, a password typed with every kind of character,
 *  - the time zone: set on its screen, the time typed as local time, shown as local time.
 */

#include <stdio.h>
#include <string.h>

#include <lvgl.h>
#include <lvgl_mem.h>
#include <lvgl_zephyr.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/settings/settings.h>
#include <zephyr/ztest.h>

#include <implab/clock.h>
#include <implab/config.h>
#include <implab/events.h>
#include <implab/nodes.h>
#include <implab/pin.h>
#include <implab/wifi.h>
#include <implab/ui.h>

#include "ui_internal.h"

#define POOL_LIMIT_PCT 90

static const char *const names[UI_SCREEN_COUNT] = {
	[UI_SCREEN_HOME] = "home",
	[UI_SCREEN_SETTINGS] = "settings",
	[UI_SCREEN_INFO] = "info",
	[UI_SCREEN_DATETIME] = "datetime",
	[UI_SCREEN_LOGS] = "logs",
	[UI_SCREEN_TEXT] = "text",
	[UI_SCREEN_PIN] = "pin",
	[UI_SCREEN_PIN_UNLOCK] = "unlock",
	[UI_SCREEN_WIFI] = "wifi",
	[UI_SCREEN_WIFI_SCAN] = "wifi_scan",
	[UI_SCREEN_TIMEZONE] = "timezone",
	[UI_SCREEN_NODES] = "nodes",
	[UI_SCREEN_NODE_JOIN] = "node_join",
	[UI_SCREEN_NODE] = "node",
	[UI_SCREEN_SETTINGS_TIME] = "s_time",
	[UI_SCREEN_SETTINGS_NETWORK] = "s_network",
	[UI_SCREEN_SETTINGS_DEVICE] = "s_device",
	[UI_SCREEN_ALL_NODES] = "all_nodes",
	[UI_SCREEN_NODE_INFO] = "node_info",
	[UI_SCREEN_NODE_SETTINGS] = "node_settings",
	[UI_SCREEN_WARNINGS] = "warnings",
	[UI_SCREEN_NODE_WARNINGS] = "node_warns",
	[UI_SCREEN_NODE_WARNING] = "node_warn",
	[UI_SCREEN_NODE_WARNING_EDIT] = "warn_edit",
	[UI_SCREEN_NODE_HISTORY] = "node_history",
	[UI_SCREEN_NODE_CHART] = "node_chart",
	[UI_SCREEN_WEB] = "web",
	[UI_SCREEN_SECLOG] = "seclog",
	[UI_SCREEN_SETTINGS_SECURITY] = "s_security",
};

/* A text entry for the pool test (the Settings screen opens its own). */
static char test_text[] = "Imp Nexus";
static const struct ui_text_request test_request = {
	.title = "Test",
	.value = test_text,
	.accepted = "abcdefghijklmnopqrstuvwxyz",
	.max_len = 20,
	.invalid = "Invalid",
	.back = UI_SCREEN_SETTINGS,
};

/* Show a screen, let the LVGL work queue draw it, return the LVGL heap in use. */
static size_t show_and_measure(enum ui_screen_id id)
{
	struct sys_memory_stats stats;

	lvgl_lock();
	ui_show(id);
	lvgl_unlock();
	k_sleep(K_MSEC(200));

	lvgl_lock();
	lvgl_heap_stats(&stats);
	lvgl_unlock();
	return stats.allocated_bytes;
}

ZTEST(implab_ui_screens, test_every_screen_fits_the_pool)
{
	const size_t limit = CONFIG_LV_Z_MEM_POOL_SIZE * POOL_LIMIT_PCT / 100;

	lvgl_lock();
	ui_text_edit(&test_request);
	lvgl_unlock();
	k_sleep(K_MSEC(200));

	for (int id = 0; id < UI_SCREEN_COUNT; id++) {
		size_t used = show_and_measure(id);

		TC_PRINT("screen %-8s: LVGL heap %zu B of %d B\n", names[id], used,
			 CONFIG_LV_Z_MEM_POOL_SIZE);
		zassert_true(used <= limit, "screen %s uses %zu B, limit %zu B", names[id], used, limit);
	}
}

ZTEST(implab_ui_screens, test_switching_screens_does_not_leak)
{
	size_t first = show_and_measure(UI_SCREEN_HOME);

	for (int round = 0; round < 5; round++) {
		show_and_measure(UI_SCREEN_SETTINGS);
		show_and_measure(UI_SCREEN_INFO);
		show_and_measure(UI_SCREEN_DATETIME);
		show_and_measure(UI_SCREEN_LOGS);
	}
	size_t again = show_and_measure(UI_SCREEN_HOME);

	TC_PRINT("home: %zu B at first, %zu B after 10 screen changes\n", first, again);
	/* Small differences come from LVGL caches; a leaked screen would be kilobytes. */
	zassert_true(again <= first + 256, "possible leak: %zu B -> %zu B", first, again);

	/* Peak use, including the moments of changing screens (one screen in memory at a time). */
	struct sys_memory_stats stats;
	const size_t limit = CONFIG_LV_Z_MEM_POOL_SIZE * POOL_LIMIT_PCT / 100;

	lvgl_lock();
	lvgl_heap_stats(&stats);
	lvgl_unlock();
	TC_PRINT("LVGL heap peak: %zu B of %d B\n", stats.max_allocated_bytes, CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(stats.max_allocated_bytes <= limit, "peak %zu B, limit %zu B", stats.max_allocated_bytes,
		     limit);
}

/* Find a button whose label contains @p text, searching the object tree below @p obj. */
static lv_obj_t *find_button(lv_obj_t *obj, const char *text)
{
	uint32_t n = lv_obj_get_child_count(obj);

	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *child = lv_obj_get_child(obj, i);

		if (lv_obj_check_type(child, &lv_button_class)) {
			for (uint32_t j = 0; j < lv_obj_get_child_count(child); j++) {
				lv_obj_t *label = lv_obj_get_child(child, j);

				if (lv_obj_check_type(label, &lv_label_class) &&
				    strstr(lv_label_get_text(label), text) != NULL) {
					return child;
				}
			}
		}
		lv_obj_t *found = find_button(child, text);

		if (found != NULL) {
			return found;
		}
	}
	return NULL;
}

static void tap_tile(const char *text);

/* A virtual finger: an LVGL pointer input device whose position and state the test controls. */
static lv_point_t finger_point;
static bool finger_down;

static void finger_read(lv_indev_t *indev, lv_indev_data_t *data)
{
	ARG_UNUSED(indev);
	data->point = finger_point;
	data->state = finger_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* Press and release the button labelled @p text like a user would (through LVGL input processing). */
static void click(const char *text)
{
	lv_area_t area;

	lvgl_lock();
	lv_obj_t *button = find_button(lv_screen_active(), text);

	if (button != NULL) {
		/* Long lists scroll (e.g. Settings): bring the button into view first, as a user would. */
		lv_obj_scroll_to_view_recursive(button, LV_ANIM_OFF);
		lv_obj_update_layout(button);
		lv_obj_get_coords(button, &area);
	}
	lvgl_unlock();
	TC_PRINT("click \"%s\": %s\n", text, button != NULL ? "found" : "NOT FOUND");
	zassert_not_null(button, "no button \"%s\" on the screen", text);

	lvgl_lock();
	finger_point.x = (area.x1 + area.x2) / 2;
	finger_point.y = (area.y1 + area.y2) / 2;
	finger_down = true;
	lvgl_unlock();
	k_sleep(K_MSEC(150));

	lvgl_lock();
	finger_down = false;
	lvgl_unlock();
	k_sleep(K_MSEC(200));
}

static bool screen_has_button(const char *text)
{
	lvgl_lock();
	bool found = find_button(lv_screen_active(), text) != NULL;

	lvgl_unlock();
	return found;
}

ZTEST(implab_ui_screens, test_click_navigation)
{
	show_and_measure(UI_SCREEN_HOME);
	click(LV_SYMBOL_SETTINGS);
	zassert_true(screen_has_button("Device"), "Settings screen expected");
	click("Device");
	zassert_true(screen_has_button("Info"), "Device group expected");
	click("Info");
	zassert_true(screen_has_button("Back"), "Info screen expected");
	click("Back");
	zassert_true(screen_has_button("Info"), "back in the Device group");
	click("Back");
	zassert_true(screen_has_button("Network"), "back on the Settings screen");
	click("Back");
	zassert_true(screen_has_button(LV_SYMBOL_SETTINGS), "back on the Home screen expected");
	click("Set time");
	zassert_true(screen_has_button("Save"), "the warning opens the Date & time screen");
	click("Back");
	zassert_true(screen_has_button("Time zone"), "back in the Time group");
}

static bool label_shown(const char *text);

/* Settings: the groups as tiles; a tile is orange while its summary warns (here: Security without a PIN). */
ZTEST(implab_ui_screens, test_settings_tiles)
{
	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	show_and_measure(UI_SCREEN_SETTINGS);
	for (int i = 0; i < 5; i++) {
		static const char *const groups[] = {"Time", "Nodes", "Network", "Device", "Security"};

		zassert_true(screen_has_button(groups[i]), "the tile %s", groups[i]);
	}
	/* A grid: 3 tiles in the first row, the 4th below them (a wrong gap put one tile in a row). */
	lvgl_lock();
	lv_obj_update_layout(lv_screen_active());
	int32_t y_time = lv_obj_get_y(find_button(lv_screen_active(), "Time"));
	int32_t y_network = lv_obj_get_y(find_button(lv_screen_active(), "Network"));
	int32_t y_device = lv_obj_get_y(find_button(lv_screen_active(), "Device"));

	lvgl_unlock();
	zassert_equal(y_network, y_time, "Time and Network in one row");
	zassert_true(y_device > y_time, "Device in the next row");

	lvgl_lock();
	lv_obj_t *security = find_button(lv_screen_active(), "Security");
	bool orange = security != NULL && lv_obj_has_state(security, LV_STATE_USER_1);

	lvgl_unlock();
	zassert_true(orange, "no PIN: the Security tile is orange");
	zassert_true(label_shown("PIN not set"), "and says why");

	zassert_ok(implab_pin_set("4829"));
	show_and_measure(UI_SCREEN_SETTINGS);
	lvgl_lock();
	security = find_button(lv_screen_active(), "Security");
	orange = security != NULL && lv_obj_has_state(security, LV_STATE_USER_1);
	lvgl_unlock();
	zassert_false(orange, "a PIN set: not orange");
	zassert_ok(implab_pin_remove());

	/* The Security group: the PIN (its history is the Security tab of Logs). */
	click("Security");
	zassert_true(screen_has_button("PIN"), "the Security group");
	zassert_false(screen_has_button("Security log"), "no security log here: it is a tab of Logs");
}

/* Find the first object of @p cls below @p obj (and, for labels, containing @p text when not NULL). */
static lv_obj_t *find_obj(lv_obj_t *obj, const lv_obj_class_t *cls, const char *text)
{
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
		lv_obj_t *child = lv_obj_get_child(obj, i);

		if (lv_obj_check_type(child, cls) &&
		    (text == NULL || strstr(lv_label_get_text(child), text) != NULL)) {
			return child;
		}
		lv_obj_t *found = find_obj(child, cls, text);

		if (found != NULL) {
			return found;
		}
	}
	return NULL;
}

/* Press a point with the virtual finger and release it. */
static void tap(int32_t x, int32_t y)
{
	lvgl_lock();
	finger_point.x = x;
	finger_point.y = y;
	finger_down = true;
	lvgl_unlock();
	k_sleep(K_MSEC(80));
	lvgl_lock();
	finger_down = false;
	lvgl_unlock();
	k_sleep(K_MSEC(80));
}

/* Hold the finger on a point for @p ms. */
static void hold(int32_t x, int32_t y, int ms)
{
	lvgl_lock();
	finger_point.x = x;
	finger_point.y = y;
	finger_down = true;
	lvgl_unlock();
	k_sleep(K_MSEC(ms));
	lvgl_lock();
	finger_down = false;
	lvgl_unlock();
	k_sleep(K_MSEC(80));
}

/* Type @p keys on the Date & time keypad (3 x 4: 1-9, then backspace "<", 0, clear "C"). */
static void type(const char *keys)
{
	static const char layout[] = "123456789<0C";
	lv_area_t area;

	lvgl_lock();
	lv_obj_t *keypad = find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL);

	zassert_not_null(keypad, "no keypad on the screen");
	lv_obj_get_content_coords(keypad, &area);
	lvgl_unlock();

	for (const char *k = keys; *k != '\0'; k++) {
		int i = strchr(layout, *k) - layout;
		int32_t w = lv_area_get_width(&area);
		int32_t h = lv_area_get_height(&area);

		tap(area.x1 + w * (2 * (i % 3) + 1) / 6, area.y1 + h * (2 * (i / 3) + 1) / 8);
	}
}

static const char *value_text(void)
{
	lvgl_lock();
	const char *text = lv_label_get_text(find_obj(lv_screen_active(), &lv_label_class, ":"));

	lvgl_unlock();
	return text;
}

static bool invalid_shown(void)
{
	lvgl_lock();
	lv_obj_t *error = find_obj(lv_screen_active(), &lv_label_class, "Invalid date");
	bool shown = error != NULL && !lv_obj_is_hidden(error);

	lvgl_unlock();
	return shown;
}

static bool save_enabled(void)
{
	lvgl_lock();
	bool enabled = !lv_obj_has_state(find_button(lv_screen_active(), "Save"), LV_STATE_DISABLED);

	lvgl_unlock();
	return enabled;
}

ZTEST(implab_ui_screens, test_datetime_screen_sets_the_clock)
{
	show_and_measure(UI_SCREEN_DATETIME);
	zassert_false(save_enabled(), "Save disabled while the date is incomplete");

	type("2026112");
	zassert_str_equal(value_text(), "2026-11-2_\n__:__");
	zassert_false(invalid_shown());

	type("C202502291200");
	zassert_true(invalid_shown(), "2025-02-29 does not exist");
	zassert_false(save_enabled());

	type("<<<<<<<<");
	zassert_str_equal(value_text(), "2025-__-__\n__:__");
	type("<4022912");
	zassert_str_equal(value_text(), "2024-02-29\n12:__", "got %s", value_text());
	type("00");
	zassert_false(invalid_shown(), "2024-02-29 exists (leap year)");
	zassert_true(save_enabled());

	/* A key held for 1.5 s (or pressed while drawing is paused) types one digit, not many. */
	lv_area_t area;

	type("C");
	lvgl_lock();
	lv_obj_get_content_coords(find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL), &area);
	lvgl_unlock();
	hold(area.x1 + lv_area_get_width(&area) / 6, area.y1 + lv_area_get_height(&area) / 8, 1500);
	zassert_str_equal(value_text(), "1___-__-__\n__:__", "held key repeated: %s", value_text());

	type("C202512312359");
	zassert_true(save_enabled());
	click("Save");
	zassert_true(screen_has_button(LV_SYMBOL_SETTINGS), "Save returns to the Home screen");

	struct implab_datetime now;

	zassert_ok(implab_clock_get(&now));
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_USER);
	TC_PRINT("clock after Save: %04u-%02u-%02u %02u:%02u:%02u\n", now.year, now.month, now.day, now.hour,
		 now.minute, now.second);
	zassert_true(now.year == 2025 && now.month == 12 && now.day == 31 && now.hour == 23 &&
			     now.minute == 59 && now.second <= 2,
		     "clock not set as typed");

	/* With the time set, the status bar shows HH:MM:SS instead of the Set time warning. */
	k_sleep(K_MSEC(300));
	lvgl_lock();
	lv_obj_t *warning = find_button(lv_screen_active(), "Set time");
	lv_obj_t *clock = find_obj(lv_screen_active(), &lv_label_class, "23:59:0");

	zassert_true(warning != NULL && lv_obj_is_hidden(warning), "Set time hidden once the time is set");
	zassert_not_null(clock, "status bar clock with seconds expected");
	TC_PRINT("status bar clock: %s\n", lv_label_get_text(clock));
	lvgl_unlock();
}

static void choose(const char *first, uint32_t index);

ZTEST(implab_ui_screens, test_logs_screen)
{
	implab_event(IMPLAB_EVENT_CARD_REMOVED, NULL);
	log_flush(); /* the log thread passes the event's log line on */

	show_and_measure(UI_SCREEN_SETTINGS_DEVICE);
	click("Logs");
	zassert_true(screen_has_button(LV_SYMBOL_LEFT), "Logs screen expected: [<] [Events | Log] [>]");
	k_sleep(K_MSEC(1100)); /* no card here: the entries from RAM */

	lvgl_lock();
	lv_obj_t *events = find_obj(lv_screen_active(), &lv_label_class, "card_removed");

	lvgl_unlock();
	zassert_not_null(events, "the event is listed");

	choose("Events", 1); /* Log */
	k_sleep(K_MSEC(1200)); /* refreshed once per second */
	lvgl_lock();
	lv_obj_t *line = find_obj(lv_screen_active(), &lv_label_class, "event card_removed");

	if (line != NULL) {
		TC_PRINT("log view: %.60s...\n", lv_label_get_text(line));
	}
	lvgl_unlock();
	zassert_not_null(line, "the event's log line is shown");

	/* A full log view (1 KB of text) still fits the pool. */
	for (int i = 0; i < 40; i++) {
		implab_event(IMPLAB_EVENT_VALUES_LOST, "count=%d filling the log view", i);
	}
	log_flush();
	k_sleep(K_MSEC(1500)); /* the screen refreshes once per second */

	struct sys_memory_stats stats;
	const size_t limit = CONFIG_LV_Z_MEM_POOL_SIZE * POOL_LIMIT_PCT / 100;

	lvgl_lock();
	lvgl_heap_stats(&stats);
	lvgl_unlock();
	TC_PRINT("full log view: LVGL heap %zu B, peak %zu B of %d B\n", stats.allocated_bytes,
		 stats.max_allocated_bytes, CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(stats.max_allocated_bytes <= limit, "peak %zu B, limit %zu B", stats.max_allocated_bytes,
		     limit);
	click("Back");
	zassert_true(screen_has_button("Logs"), "back in the Device group");
}

static bool label_shown(const char *text);
static void click_exact(const char *text);

/* The Security tab of Logs: newest first with numbers, older pages, only audit events, no PIN; tabs back. */
ZTEST(implab_ui_screens, test_security_log_screen)
{
	for (int i = 0; i < 12; i++) {
		implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=test n=%02d", i);
	}
	implab_event(IMPLAB_EVENT_NODE_SILENT, "node=99 quiet_s=5"); /* not an audit event */

	show_and_measure(UI_SCREEN_SETTINGS_DEVICE);
	click("Logs");
	choose("Events", 2); /* Security */
	k_sleep(K_MSEC(200)); /* the tab shows its screen at the next turn of the screen thread */
	zassert_true(label_shown("Kept #"), "the security log: the numbers kept");
	zassert_true(label_shown("setting_changed S0000 setting=test n=11"), "the newest entry, with its code");
	zassert_true(label_shown("setting=test n=02"), "10 on the first page");
	zassert_false(label_shown("setting=test n=01"), "not on the first page");
	zassert_false(label_shown("node=99"), "an ordinary event is not in the security log");

	click_exact(LV_SYMBOL_LEFT);
	zassert_true(label_shown("setting=test n=01"), "older entries");
	zassert_false(label_shown("setting=test n=11"), "the newest is not on the older page");
	click_exact(LV_SYMBOL_RIGHT);
	zassert_true(label_shown("setting=test n=11"), "back to the newest");

	TC_PRINT("Security log: LVGL heap %zu B of %d B\n", show_and_measure(UI_SCREEN_SECLOG),
		 CONFIG_LV_Z_MEM_POOL_SIZE);
	/* The Events tab: back on Logs; Back from either leads to the Device group. */
	choose("Events", 0);
	k_sleep(K_MSEC(200));
	zassert_false(label_shown("Kept #"), "Events: the Logs screen again");
	choose("Events", 2);
	k_sleep(K_MSEC(200));
	zassert_true(label_shown("Kept #"), "the Security tab again");
	click("Back");
	zassert_true(screen_has_button("Logs"), "Back: the Device group");
}

static void *suite_setup(void)
{
	static const struct implab_ui_info info = {"test", "test", "test"};

	/* Settings in the simulated flash (they may be left from an earlier run; the tests do not assume). */
	zassert_ok(implab_config_init());
	zassert_ok(implab_ui_init(&info));

	lvgl_lock();
	lv_indev_t *finger = lv_indev_create();

	lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(finger, finger_read);
	lvgl_unlock();
	return NULL;
}

/* Text of the value label (second label) of the row button labelled @p text. */
static const char *row_value(const char *text)
{
	lvgl_lock();
	lv_obj_t *row = find_button(lv_screen_active(), text);
	const char *value = row != NULL ? lv_label_get_text(lv_obj_get_child(row, 1)) : NULL;

	lvgl_unlock();
	zassert_not_null(value, "no row \"%s\" on the screen", text);
	return value != NULL ? value : "";
}

static bool label_shown(const char *text);

static void tap_matrix(int nth, uint32_t index);

ZTEST(implab_ui_screens, test_wifi_switch)
{
	bool was = implab_config_wifi();

	implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF);
	show_and_measure(UI_SCREEN_SETTINGS_NETWORK);
	click("Wi-Fi");
	zassert_true(screen_has_button("Network"), "Wi-Fi screen expected");
	tap_matrix(0, IMPLAB_WIFI_MODE_CLIENT);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_CLIENT, "one tap switches once");
	tap_matrix(0, IMPLAB_WIFI_MODE_OFF);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_OFF);

	/* Choosing a network needs the client mode (a scan sends on the radio). */
	click("Network");
	zassert_true(label_shown("Choose Client"), "no scan while off");
	implab_config_set_wifi(true);
	click("Network");
	zassert_true(screen_has_button("Scan again"), "network list expected");
	click("Back");
	zassert_true(screen_has_button("Network"), "back on the Wi-Fi screen");

	/* Status bar: no Wi-Fi icon while Wi-Fi is off, a grey icon while it is on (not connected yet). */
	implab_config_set_wifi(false);
	show_and_measure(UI_SCREEN_HOME);
	lvgl_lock();
	lv_obj_t *icon = find_obj(lv_screen_active(), &lv_label_class, LV_SYMBOL_WIFI);
	lv_obj_t *box = icon != NULL ? lv_obj_get_parent(icon) : NULL;
	bool hidden = box != NULL && lv_obj_is_hidden(box);

	lvgl_unlock();
	zassert_not_null(icon);
	zassert_true(hidden, "no icon while Wi-Fi is off");

	implab_config_set_wifi(true);
	implab_ui_tick(); /* the application calls it every 250 ms */
	lvgl_lock();
	hidden = lv_obj_is_hidden(box);
	bool grey = lv_color_eq(lv_obj_get_style_text_color(icon, 0), lv_palette_main(LV_PALETTE_GREY));

	lvgl_unlock();
	zassert_false(hidden, "icon while Wi-Fi is on");
	zassert_true(grey, "grey while not connected");

	/* Forget network: two taps, then no network; not possible without one. */
	char net[IMPLAB_WIFI_SSID_MAX + 1];

	zassert_ok(implab_config_set_wifi_network("Home net", 3, "correct horse"));
	show_and_measure(UI_SCREEN_WIFI);
	click("Forget network");
	zassert_true(label_shown("Tap again to forget"));
	zassert_true(implab_config_wifi_network(net, sizeof(net), NULL), "not on the first tap");
	click("Forget network");
	zassert_false(implab_config_wifi_network(net, sizeof(net), NULL));
	zassert_str_equal(row_value("Network"), "not set  " LV_SYMBOL_RIGHT);
	lvgl_lock();
	bool disabled = lv_obj_has_state(find_button(lv_screen_active(), "Forget network"), LV_STATE_DISABLED);

	lvgl_unlock();
	zassert_true(disabled, "nothing to forget");

	if (!IS_ENABLED(CONFIG_IMPLAB_UI_WIFI_AP)) {
		implab_config_set_wifi(was); /* the rest is the own network (test_basic_network without it) */
		return;
	}

	/* Own network: asked first, then the name, the password field and New password instead of the client's rows. */
	enum implab_wifi_mode before = implab_config_wifi_mode();

	show_and_measure(UI_SCREEN_WIFI);
	tap_matrix(0, IMPLAB_WIFI_MODE_AP);
	zassert_true(label_shown("Tap Own network again"));
	zassert_equal(implab_config_wifi_mode(), before, "not on the first tap");
	tap_matrix(0, IMPLAB_WIFI_MODE_AP);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_AP);
	zassert_true(label_shown("Password"));
	zassert_true(label_shown("implab"), "the network is named like the nexus");
	zassert_true(label_shown("Own network,"), "the state line");
	lvgl_lock();
	bool forget_hidden = lv_obj_is_hidden(find_button(lv_screen_active(), "Forget network"));

	lvgl_unlock();
	zassert_true(forget_hidden, "a client's row, hidden");
	click("New password");
	zassert_true(label_shown("Tap again for a new password"));

	/* "AP" next to the Wi-Fi icon in the status bar. */
	implab_ui_tick();
	lvgl_lock();
	bool ap = find_obj(lv_screen_active(), &lv_label_class, LV_SYMBOL_WIFI " AP") != NULL;

	lvgl_unlock();
	zassert_true(ap, "AP in the status bar");
	tap_matrix(0, IMPLAB_WIFI_MODE_OFF);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_OFF, "off at once");
	implab_config_set_wifi(was);
}

/* Press the key @p text of the keyboard on the screen (as the keyboard's own key handling sees a press). */
static void key(const char *text)
{
	lvgl_lock();
	lv_obj_t *kb = find_obj(lv_screen_active(), &lv_keyboard_class, NULL);
	bool found = false;

	if (kb == NULL) {
		kb = find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL); /* the number keypad */
	}
	zassert_not_null(kb, "no keyboard on the screen");
	for (uint32_t i = 0; lv_buttonmatrix_get_button_text(kb, i) != NULL; i++) {
		if (strcmp(lv_buttonmatrix_get_button_text(kb, i), text) == 0) {
			lv_buttonmatrix_set_selected_button(kb, i);
			lv_obj_send_event(kb, LV_EVENT_VALUE_CHANGED, NULL);
			found = true;
			break;
		}
	}
	lvgl_unlock();
	zassert_true(found, "no key \"%s\"", text);
	k_sleep(K_MSEC(50));
}

static void key_string(const char *text)
{
	for (const char *c = text; *c != '\0'; c++) {
		char one[2] = {*c, '\0'};

		if (*c >= 'A' && *c <= 'Z') {
			key("ABC");
			key(one);
			key("abc");
		} else if (*c >= '0' && *c <= '9') {
			key("1#");
			key(one);
			key("abc");
		} else {
			key(one);
		}
	}
}

static const char *field_text(void)
{
	lvgl_lock();
	const char *text = lv_textarea_get_text(find_obj(lv_screen_active(), &lv_textarea_class, NULL));

	lvgl_unlock();
	return text;
}

static bool label_shown(const char *text)
{
	lvgl_lock();
	lv_obj_t *label = find_obj(lv_screen_active(), &lv_label_class, text);
	bool shown = label != NULL && !lv_obj_is_hidden(label);

	lvgl_unlock();
	return shown;
}

/* Is the nexus's own warning (the local page without a PIN) in the list? */
static bool web_open_warned(void)
{
	struct implab_attention w[8];
	size_t n = implab_attention_collect(0, 0, w, ARRAY_SIZE(w));

	for (size_t i = 0; i < n; i++) {
		if (w[i].type == IMPLAB_ATTENTION_WEB_OPEN) {
			return true;
		}
	}
	return false;
}

/*
 * The local page screen: on without a PIN only after the warning, then the nexus's own warning; off at once;
 * the two taps for a new certificate (no page on the PC build).
 */
ZTEST(implab_ui_screens, test_web_screen)
{
	if (!IS_ENABLED(CONFIG_IMPLAB_UI_WEB)) {
		ztest_test_skip(); /* without the add-on: test_basic_network */
	}
	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	implab_config_set_web(false);
	show_and_measure(UI_SCREEN_SETTINGS_NETWORK);
	zassert_not_null(strstr(row_value("Web page"), "Off"));
	click("Web page");
	zassert_str_equal(row_value("Web page"), "Off");
	zassert_true(label_shown("No certificate yet"));
	zassert_false(web_open_warned());

	/* Without a PIN: the warning first, on only with the second tap. */
	click("Web page");
	zassert_str_equal(row_value("Web page"), "Off");
	zassert_true(label_shown("Tap again to switch it on"));
	click("Web page");
	zassert_str_equal(row_value("Web page"), "On");
	zassert_true(implab_config_web());
	zassert_true(label_shown("Not in this firmware"), "no local page on this build");
	zassert_true(label_shown("No PIN: open to everyone in the network"));

	/* While it is open, the nexus's own warning, which leads to this screen. */
	zassert_true(web_open_warned());
	show_and_measure(UI_SCREEN_WARNINGS);
	zassert_true(label_shown("Web page without PIN"));
	click("Web page without PIN");
	zassert_true(label_shown("Certificate") || label_shown("No certificate yet"), "the Web page screen");

	/* A new certificate only on the second tap. */
	click("New certificate");
	zassert_true(label_shown("Tap again"));
	click("New certificate");
	zassert_false(label_shown("Tap again"));

	click("Web page");
	zassert_false(implab_config_web(), "off at once, no question");
	zassert_false(web_open_warned());
	show_and_measure(UI_SCREEN_SETTINGS_NETWORK);
	zassert_not_null(strstr(row_value("Web page"), "Off"));
}

/* Without the add-on (implab.ui.screens.basic): no Web page row and no warning for it, the Wi-Fi modes Off and
 * Client only, and the own network kept in the settings by another firmware shows as Off. */
ZTEST(implab_ui_screens, test_basic_network)
{
	if (IS_ENABLED(CONFIG_IMPLAB_UI_WEB) || IS_ENABLED(CONFIG_IMPLAB_UI_WIFI_AP)) {
		ztest_test_skip(); /* with the add-on: test_web_screen, test_wifi_switch */
	}
	enum implab_wifi_mode was = implab_config_wifi_mode();

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	implab_config_set_web(true); /* kept from a firmware with the page, no PIN */
	show_and_measure(UI_SCREEN_SETTINGS_NETWORK);
	zassert_true(screen_has_button("Wi-Fi"));
	zassert_false(screen_has_button("Web page"), "no row for the local page");
	zassert_false(web_open_warned(), "no warning for a page this firmware has not");
	implab_config_set_web(false);

	implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_AP);
	show_and_measure(UI_SCREEN_WIFI);
	lvgl_lock();
	lv_obj_t *modes = find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL);
	uint32_t count = 0;

	while (modes != NULL && lv_buttonmatrix_get_button_text(modes, count) != NULL) {
		count++;
	}
	bool off = modes != NULL && lv_buttonmatrix_has_button_ctrl(modes, IMPLAB_WIFI_MODE_OFF,
								    LV_BUTTONMATRIX_CTRL_CHECKED);
	lv_obj_t *password = find_button(lv_screen_active(), "New password");
	bool password_shown = password != NULL && !lv_obj_is_hidden(password);

	lvgl_unlock();
	zassert_equal(count, 2, "Off and Client only");
	zassert_true(off, "the own network shows as Off");
	zassert_false(label_shown("Password"), "no own network view");
	zassert_false(password_shown, "no New password");
	tap_matrix(0, IMPLAB_WIFI_MODE_CLIENT);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_CLIENT);
	implab_config_set_wifi_mode(was);
}

/* Is the nexus's own warning of settings from a newer firmware in the list (with its text)? */
static bool settings_newer_warned(void)
{
	struct implab_attention w[32];
	size_t n = implab_attention_collect(0, 0, w, ARRAY_SIZE(w));
	char text[48];

	for (size_t i = 0; i < n; i++) {
		if (w[i].type == IMPLAB_ATTENTION_SETTINGS_NEWER) {
			implab_attention_text(&w[i], text, sizeof(text));
			zassert_str_equal(text, "Settings from a newer firmware");
			return true;
		}
	}
	return false;
}

/* Settings written by a newer firmware (back on an older one): the nexus's own warning until they are not. */
ZTEST(implab_ui_screens, test_settings_newer_warning)
{
	uint8_t newer = IMPLAB_CONFIG_FORMAT + 1;
	uint8_t current = IMPLAB_CONFIG_FORMAT;

	zassert_false(settings_newer_warned());
	zassert_ok(settings_save_one("implab/format", &newer, sizeof(newer)));
	zassert_ok(implab_config_init()); /* as at the next start */
	zassert_true(settings_newer_warned());
	zassert_ok(settings_save_one("implab/format", &current, sizeof(current)));
	zassert_ok(implab_config_init());
	zassert_false(settings_newer_warned());
}

ZTEST(implab_ui_screens, test_nexus_name)
{
	char name[IMPLAB_NODE_NAME_MAX + 1];

	implab_config_set_name("Imp Nexus");
	show_and_measure(UI_SCREEN_SETTINGS_DEVICE);
	click("Name");
	zassert_str_equal(field_text(), "Imp Nexus", "the field starts with the current name");

	/* Every key of every keyboard mode types once per press, also when held. */
	lvgl_lock();
	lv_obj_t *kb = find_obj(lv_screen_active(), &lv_keyboard_class, NULL);

	for (int mode = LV_KEYBOARD_MODE_TEXT_LOWER; mode <= LV_KEYBOARD_MODE_SPECIAL; mode++) {
		lv_keyboard_set_mode(kb, mode);
		for (uint32_t i = 0; lv_buttonmatrix_get_button_text(kb, i) != NULL; i++) {
			zassert_true(lv_buttonmatrix_has_button_ctrl(kb, i, LV_BUTTONMATRIX_CTRL_NO_REPEAT),
				     "key \"%s\" repeats", lv_buttonmatrix_get_button_text(kb, i));
		}
	}
	lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
	lvgl_unlock();

	for (int i = 0; i < (int)sizeof("Imp Nexus") - 1; i++) {
		key(LV_SYMBOL_BACKSPACE);
	}
	zassert_str_equal(field_text(), "");
	zassert_true(label_shown("Invalid name"), "an empty name is not valid");
	key_string("-Lab");
	zassert_true(label_shown("Invalid name"), "a name may not start with -");
	key(LV_SYMBOL_OK);
	k_sleep(K_MSEC(200));
	lvgl_lock();
	kb = find_obj(lv_screen_active(), &lv_keyboard_class, NULL);
	lvgl_unlock();
	zassert_not_null(kb, "OK does nothing");

	for (int i = 0; i < 4; i++) {
		key(LV_SYMBOL_BACKSPACE);
	}
	key_string("Fermentor 2");
	zassert_str_equal(field_text(), "Fermentor 2");
	zassert_false(label_shown("Invalid name"));
	key(LV_SYMBOL_OK);
	k_sleep(K_MSEC(200));
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Fermentor 2");
	zassert_true(screen_has_button("Fermentor 2"), "Settings shows the new name");

	/* The keyboard key cancels: the name stays. */
	click("Name");
	key("x");
	key(LV_SYMBOL_KEYBOARD);
	k_sleep(K_MSEC(200));
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Fermentor 2");
}

/* The PIN keypad has the Date & time layout with OK in place of "C": type("4829C") enters 4829. */
static bool on_unlock_screen(void)
{
	return label_shown("Enter PIN");
}

ZTEST(implab_ui_screens, test_pin)
{
	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	show_and_measure(UI_SCREEN_SETTINGS_SECURITY);
	zassert_not_null(strstr(row_value("PIN"), "not set"), "PIN not set by default");

	/* Set: twice, the second time different first. */
	click("PIN");
	zassert_true(label_shown("New PIN"));
	type("12C");
	zassert_true(label_shown("4 to 8 digits"));
	type("<<4829C");
	zassert_true(label_shown("Repeat"));
	type("4828C");
	zassert_true(label_shown("differ"));
	type("4829C4829C");
	k_sleep(K_MSEC(200));
	zassert_true(implab_pin_is_set());
	zassert_true(screen_has_button("PIN"), "back in the Security group");
	zassert_is_null(strstr(row_value("PIN"), "not set"));

	/* Still unlocked right after setting it; Home locks. */
	show_and_measure(UI_SCREEN_SETTINGS_TIME);
	click("Date & time");
	zassert_true(screen_has_button("Save"), "no PIN asked right after setting it");
	show_and_measure(UI_SCREEN_HOME);

	/* A protected screen asks for the PIN; a wrong one is refused. */
	click(LV_SYMBOL_SETTINGS);
	zassert_true(screen_has_button("Time"), "Settings open without the PIN");
	click("Time");
	click("Date & time");
	zassert_true(on_unlock_screen(), "PIN asked before Date & time");
	type("1111C");
	zassert_true(label_shown("Wrong PIN"));
	type("4829C");
	k_sleep(K_MSEC(200));
	zassert_true(screen_has_button("Save"), "the right PIN opens Date & time");

	/* The Wi-Fi switch asks for the PIN too and switches only after it. */
	bool wifi = implab_config_wifi();

	show_and_measure(UI_SCREEN_HOME);
	show_and_measure(UI_SCREEN_SETTINGS_NETWORK);
	click("Wi-Fi");
	zassert_true(on_unlock_screen(), "PIN asked before the Wi-Fi screen");
	zassert_equal(implab_config_wifi(), wifi, "not switched without the PIN");
	type("4829C");
	k_sleep(K_MSEC(200));
	tap_matrix(0, wifi ? IMPLAB_WIFI_MODE_OFF : IMPLAB_WIFI_MODE_CLIENT);
	zassert_equal(implab_config_wifi(), !wifi, "switched once unlocked");
	implab_config_set_wifi(wifi);

	/* 2 minutes without a touch: locked again and back Home. */
	k_sleep(K_SECONDS(121));
	implab_ui_tick();
	k_sleep(K_MSEC(200));
	zassert_true(screen_has_button(LV_SYMBOL_SETTINGS), "back Home after 2 minutes idle");
	zassert_true(ui_is_locked());

	/* Remove (after the PIN). */
	show_and_measure(UI_SCREEN_SETTINGS_SECURITY);
	click("PIN");
	type("4829C");
	k_sleep(K_MSEC(200));
	click("Remove PIN");
	k_sleep(K_MSEC(200));
	zassert_false(implab_pin_is_set());
	zassert_not_null(strstr(row_value("PIN"), "not set"));
}

static char saved_password[IMPLAB_WIFI_PASSWORD_MAX + 1];

static bool test_password_valid(const char *text)
{
	return implab_config_wifi_password_is_valid(text, false);
}

static int test_password_save(const char *text)
{
	strcpy(saved_password, text);
	return 0;
}

static const struct ui_text_request test_password = {
	.title = "Wi-Fi password",
	.value = "",
	.max_len = IMPLAB_WIFI_PASSWORD_MAX,
	.valid = test_password_valid,
	.save = test_password_save,
	.invalid = "8 to 63 characters",
	.back = UI_SCREEN_SETTINGS,
	.password = true,
};

ZTEST(implab_ui_screens, test_password_entry)
{
	show_and_measure(UI_SCREEN_SETTINGS);
	lvgl_lock();
	ui_text_edit(&test_password);
	lvgl_unlock();
	k_sleep(K_MSEC(200));

	/* Every printable ASCII character is on one of the pages, every key types once per press. */
	char seen[128] = {0};

	lvgl_lock();
	lv_obj_t *kb = find_obj(lv_screen_active(), &lv_keyboard_class, NULL);
	lv_obj_t *field = find_obj(lv_screen_active(), &lv_textarea_class, NULL);
	bool hidden = lv_textarea_get_password_mode(field);
	static const lv_keyboard_mode_t modes[] = {LV_KEYBOARD_MODE_TEXT_LOWER, LV_KEYBOARD_MODE_TEXT_UPPER,
						   LV_KEYBOARD_MODE_SPECIAL, LV_KEYBOARD_MODE_USER_1};

	for (size_t m = 0; m < ARRAY_SIZE(modes); m++) {
		lv_keyboard_set_mode(kb, modes[m]);
		for (uint32_t i = 0; lv_buttonmatrix_get_button_text(kb, i) != NULL; i++) {
			const char *t = lv_buttonmatrix_get_button_text(kb, i);

			zassert_true(lv_buttonmatrix_has_button_ctrl(kb, i, LV_BUTTONMATRIX_CTRL_NO_REPEAT),
				     "key \"%s\" repeats", t);
			if (strlen(t) == 1) {
				seen[(unsigned char)t[0]] = 1;
			}
		}
	}
	lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
	lvgl_unlock();
	zassert_true(hidden, "the password is hidden");
	for (int c = ' '; c <= '~'; c++) {
		zassert_true(seen[c], "no key for '%c'", c);
	}

	/* Letters, a digit, symbols from both pages. */
	key("p");
	key("ABC");
	key("W");
	key("1#");
	key("7");
	key("!");
	key("#+=");
	key("\\");
	key("{");
	key("abc");
	key("x");
	zassert_str_equal(field_text(), "pW7!\\{x");
	zassert_true(label_shown("8 to 63"), "7 characters are too few");
	key(LV_SYMBOL_EYE_OPEN);
	lvgl_lock();
	hidden = lv_textarea_get_password_mode(field);
	lvgl_unlock();
	zassert_false(hidden, "the eye shows it");
	key("y");
	zassert_false(label_shown("8 to 63"));
	key(LV_SYMBOL_OK);
	k_sleep(K_MSEC(200));
	zassert_str_equal(saved_password, "pW7!\\{xy");
	zassert_true(screen_has_button("Network"), "back on Settings");
}

/* Choose button @p index in the row of choices whose first button is @p first. */
static void choose(const char *first, uint32_t index)
{
	lvgl_lock();
	lv_obj_t *scr = lv_screen_active();
	lv_obj_t *found = NULL;
	/* Rows of choices are button matrices; pick the one starting with @p first. */
	lv_obj_t *stack[64];
	int top = 0;

	stack[top++] = scr;
	while (top > 0 && found == NULL) {
		lv_obj_t *obj = stack[--top];

		if (lv_obj_check_type(obj, &lv_buttonmatrix_class) &&
		    strcmp(lv_buttonmatrix_get_button_text(obj, 0), first) == 0) {
			found = obj;
			break;
		}
		for (uint32_t i = 0; i < lv_obj_get_child_count(obj) && top < (int)ARRAY_SIZE(stack); i++) {
			stack[top++] = lv_obj_get_child(obj, i);
		}
	}
	if (found != NULL) {
		lv_buttonmatrix_set_selected_button(found, index);
		lv_buttonmatrix_set_button_ctrl(found, index, LV_BUTTONMATRIX_CTRL_CHECKED);
		lv_obj_send_event(found, LV_EVENT_VALUE_CHANGED, NULL);
	}
	lvgl_unlock();
	zassert_not_null(found, "no choice \"%s\"", first);
}

ZTEST(implab_ui_screens, test_time_zone)
{
	int offset;
	enum implab_dst dst;

	implab_config_set_zone(0, IMPLAB_DST_NONE);
	show_and_measure(UI_SCREEN_SETTINGS_TIME);
	click("Time zone");
	zassert_true(label_shown("UTC+00:00"), "Time zone screen expected");
	click(LV_SYMBOL_PLUS);
	zassert_true(label_shown("UTC+01:00"), "one hour per press");

	/* Minutes: India +05:30, Newfoundland -03:30. */
	for (int i = 0; i < 4; i++) {
		click(LV_SYMBOL_PLUS);
	}
	choose(":00", 1); /* :30 */
	zassert_true(label_shown("UTC+05:30"));
	for (int i = 0; i < 8; i++) {
		click(LV_SYMBOL_MINUS);
	}
	zassert_true(label_shown("UTC-03:30"), "the minutes count towards the hours");
	choose(":00", 0);
	for (int i = 0; i < 4; i++) {
		click(LV_SYMBOL_PLUS);
	}
	zassert_true(label_shown("UTC+01:00"));

	/* Daylight saving time: EU (the second of None / EU / US). */
	choose("None", 1);
	click("Save");
	implab_clock_zone(&offset, &dst);
	zassert_equal(offset, 60);
	zassert_equal(dst, IMPLAB_DST_EU);
	zassert_not_null(strstr(row_value("Time zone"), "UTC+01:00 EU"));

	/* The time is typed as local time: 2026-11-23 16:00 in Central Europe is 15:00 UTC. */
	click("Date & time");
	zassert_true(label_shown("Local time, UTC+01:00 EU"));
	type("C202611231600");
	click("Save");
	int64_t utc = implab_clock_utc();
	struct implab_datetime now;

	zassert_ok(implab_clock_get(&now));
	zassert_true(now.hour == 16 && now.utc_offset == 60, "local %02u:%02u %+d", now.hour, now.minute,
		     now.utc_offset);
	zassert_equal(utc / 60 % (24 * 60), 15 * 60, "UTC 15:00");
	zassert_not_null(find_obj(lv_screen_active(), &lv_label_class, "16:00:0"), "status bar in local time");

	implab_config_set_zone(0, IMPLAB_DST_NONE);
}

static void click_exact(const char *text);

/* Select the @p n-th value field of the screen (as a touch on it does): buttons with user data. */
static void select_textarea(int n)
{
	lv_obj_t *stack[64];
	lv_obj_t *found = NULL;
	int top = 0;

	lvgl_lock();
	stack[top++] = lv_screen_active();
	/* In the order of the screen: depth first, children in order. */
	while (top > 0 && found == NULL) {
		lv_obj_t *obj = stack[--top];

		if (lv_obj_check_type(obj, &lv_button_class) && lv_obj_get_user_data(obj) != NULL && n-- == 0) {
			found = obj;
			break;
		}
		for (int i = (int)lv_obj_get_child_count(obj) - 1; i >= 0 && top < (int)ARRAY_SIZE(stack); i--) {
			stack[top++] = lv_obj_get_child(obj, i);
		}
	}
	if (found != NULL) {
		lv_obj_send_event(found, LV_EVENT_CLICKED, NULL);
	}
	lvgl_unlock();
	zassert_not_null(found, "no text field %d", n);
}

ZTEST(implab_ui_screens, test_nodes_screen)
{
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 1, .sensor_name = "sys", .name = "mcu_temperature"},
	};
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x42};
	uint8_t node_key[IMPLAB_IMPTALK_KEY_LEN] = {1};
	uint16_t id;

	zassert_ok(implab_nodes_add(uuid, node_key, list, 1, &id));
	show_and_measure(UI_SCREEN_SETTINGS);
	click("Nodes");
	zassert_true(label_shown("Hold a node to move it"), "Nodes screen expected");
	zassert_true(label_shown("node-"), "the node is listed");
	click_exact(LV_SYMBOL_PLUS);
	zassert_true(label_shown("Looking for nodes") || label_shown("Closed"), "join window (no radio here)");
	click("Back");
	zassert_true(label_shown("Hold a node to move it"), "back on the Nodes screen");

	/* Status bar: the Bluetooth icon with active/joined nodes (no radio here: none active, red). */
	show_and_measure(UI_SCREEN_HOME);
	zassert_not_null(find_obj(lv_screen_active(), &lv_label_class, LV_SYMBOL_BLUETOOTH " 0/"), "node icon");

	/* Node screen: rename, then forget (two taps); joining again would give a new node_id. */
	struct implab_node node;
	char title[IMPLAB_NODE_NAME_MAX + 16];

	zassert_ok(implab_nodes_get(id, &node));
	/* The tile of this node (the simulated flash may keep nodes of earlier runs). */
	snprintf(title, sizeof(title), "(%u)", node.id);
	show_and_measure(UI_SCREEN_NODES);
	tap_tile(title);
	zassert_true(screen_has_button(LV_SYMBOL_TRASH), "node screen expected");
	zassert_true(label_shown(node.name), "the name in the status bar");
	zassert_true(label_shown("MCU temperature"), "readable quantity names");
	click_exact(LV_SYMBOL_EDIT);
	for (int i = 0; i < 8; i++) {
		key(LV_SYMBOL_BACKSPACE);
	}
	key_string("Cellar");
	key(LV_SYMBOL_OK);
	k_sleep(K_MSEC(200));
	zassert_true(label_shown("Cellar"), "new name on the node screen");

	/* Info: identifiers and sensors; Back returns to the node. */
	click_exact("i");
	zassert_true(label_shown("42000000-0000-0000-0000-000000000000"), "the whole node_uuid");
	zassert_true(label_shown("sys: mcu_temperature (1)"), "sensors and quantities");
	zassert_true(label_shown("none since start"), "no messages here (no radio)");
	zassert_true(label_shown("not asked since start"), "no status yet");
	zassert_false(screen_has_button("Ping"), "Node info only shows information");
	zassert_true(label_shown("not known yet"), "the interval is not known before an answer");

	/* Node settings: ping, and a new interval on the number keypad, queued as commands for the node. */
	uint8_t code;

	click("Back");
	click_exact(LV_SYMBOL_SETTINGS);
	zassert_true(screen_has_button("Report interval"), "Node settings from the node screen");
	click("Ping");
	zassert_true(implab_nodes_command_waiting(id, &code) && code == IMPLAB_IMPTALK_CMD_PING, "ping queued");
	click("Report interval");
	zassert_is_null(find_obj(lv_screen_active(), &lv_keyboard_class, NULL), "no letters for a number");
	for (int i = 0; i < 4; i++) {
		key(LV_SYMBOL_BACKSPACE);
	}
	key("3");
	key("0");
	key(LV_SYMBOL_OK);
	k_sleep(K_MSEC(200));
	zassert_true(implab_nodes_command_waiting(id, &code) && code == IMPLAB_IMPTALK_CMD_SET_INTERVAL,
		     "set_interval queued");
	zassert_true(label_shown("waiting for the node"), "back on Node settings, waiting for the node");

	/* The node refuses it: Node settings shows how the command ended, with its code. */
	struct implab_imptalk_command sent;
	struct implab_imptalk_status answer = {.result = IMPLAB_ERROR_CMD_INVALID};

	zassert_ok(implab_nodes_command_next(id, &sent));
	answer.cmd_counter = sent.counter;
	zassert_ok(implab_nodes_status(id, &answer, k_uptime_get()));
	show_and_measure(UI_SCREEN_NODE_SETTINGS);
	zassert_true(label_shown("set_interval E3402 invalid value for the node"), "the result with its code");
	/* Sent again: waiting once more (for the rest of this test), and the old result is not shown meanwhile. */
	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_SET_INTERVAL, 30));
	show_and_measure(UI_SCREEN_NODE_SETTINGS);
	zassert_false(label_shown("E3402"), "no old result while the next command waits");

	/* Warnings of the node: the list of its quantities, thresholds on the keypad with "." and "-". */
	struct implab_node_warnings w;

	click("Warnings");
	zassert_true(screen_has_button("No data after"), "the node's warnings");
	zassert_true(label_shown("2 messages"), "default: 2 missed messages");
	zassert_true(screen_has_button("MCU temperature"), "one row per sensor, with its quantities");
	click("Board"); /* sensor "sys": the node's own state */
	zassert_true(label_shown("no warning"), "read only first: one row per quantity, no keypad");
	zassert_is_null(find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL), "no keypad while reading");
	click("MCU temperature");
	zassert_not_null(find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL), "editing one quantity");
	struct sys_memory_stats edit_stats;

	lvgl_lock();
	lv_obj_invalidate(lv_screen_active());
	lv_refr_now(NULL);
	lvgl_heap_stats(&edit_stats);
	lvgl_unlock();
	TC_PRINT("Warning of one quantity, editing: LVGL heap %zu B of %d B\n", edit_stats.allocated_bytes,
		 CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(edit_stats.allocated_bytes <= CONFIG_LV_Z_MEM_POOL_SIZE * POOL_LIMIT_PCT / 100);
	/* The first field (min) is selected. */
	key("4");
	key("5");
	key(".");
	key("5");
	key(LV_SYMBOL_OK);
	zassert_true(label_shown("Saved"));
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_true(w.rules[0].below_on && w.rules[0].below == 455, "min 45.5 kept as 455 (1 decimal)");
	select_textarea(1); /* max */
	key("5");
	key("0");
	key(LV_SYMBOL_OK);
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_true(w.rules[0].above_on && w.rules[0].above == 500, "max 50.0");
	key(LV_SYMBOL_BACKSPACE);
	key(LV_SYMBOL_BACKSPACE);
	key("4");
	key("0");
	key(LV_SYMBOL_OK);
	zassert_true(label_shown("min under max"), "max 40 is not over min 45.5: refused");
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_equal(w.rules[0].above, 500, "not kept");
	click("Back");
	zassert_true(label_shown("45.5 - 50.0 " "\xc2\xb0" "C"), "back on the sensor, with the range");
	/* Editing again: the screen is built anew (no pointer into the old one may be used). */
	click("MCU temperature");
	select_textarea(2); /* +/- */
	key(LV_SYMBOL_OK);
	zassert_true(label_shown("Saved"), "the second time too");
	click("Back");
	click("Back");
	click("Back");
	/* History: from the node screen (no card here: it says so). */
	click("Back");
	click_exact(LV_SYMBOL_LIST);
	zassert_true(screen_has_button(LV_SYMBOL_LEFT) && screen_has_button(LV_SYMBOL_RIGHT), "the history screen");
	zassert_not_null(find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL), "the filter between them");
	zassert_true(label_shown("No card"), "no card here");
	click("Back");
	zassert_true(screen_has_button(LV_SYMBOL_TRASH), "Back: the node screen");
	click_exact(LV_SYMBOL_SETTINGS);
	click("Warnings");
	click("Offline");
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_true(w.offline, "offline switched on");
	zassert_true(label_shown("On"), "shown");
	click("Offline");
	click("Back");
	show_and_measure(UI_SCREEN_NODE_INFO);
	zassert_true(label_shown("not known yet (the node tells it after its next start)"), "no node information yet");
	/* What the node tells about itself (signed node information): its type, description, firmware, board. */
	const struct implab_imptalk_node_info info = {.firmware = {0, 0, 2, 0},
						      .type = "IL-TH1",
						      .board = "xiao_esp32c6",
						      .link = "BLE",
						      .interval_s = 10,
						      .description = "temperature and humidity (AHT10)"};

	zassert_ok(implab_nodes_info_set(id, &info));
	show_and_measure(UI_SCREEN_NODE_INFO);
	zassert_true(label_shown("IL-TH1\ntemperature and humidity (AHT10)"), "the type and its description");
	zassert_true(label_shown("0.0.2, xiao_esp32c6, BLE, mains"), "firmware, board, link, power");
	struct implab_imptalk_node_info with_build = info;

	strcpy(with_build.build, "0123456789ab-dirty");
	zassert_ok(implab_nodes_info_set(id, &with_build));
	show_and_measure(UI_SCREEN_NODE_INFO);
	zassert_true(label_shown("0.0.2 (0123456789ab-dirty), xiao_esp32c6, BLE, mains"), "the build after the version");
	zassert_true(label_shown("set_interval sent, waiting"), "Node info shows it too");
	zassert_true(label_shown("MCU temperature 45.5 - 50.0 " "\xc2\xb0" "C (+/- 0.0, delay 0 s)"),
		     "Node info: every warning set, with its values");
	TC_PRINT("Node info: LVGL heap %zu B of %d B\n", show_and_measure(UI_SCREEN_NODE_INFO),
		 CONFIG_LV_Z_MEM_POOL_SIZE);
	click("Back");
	zassert_true(screen_has_button(LV_SYMBOL_TRASH), "back on the node screen");
	click_exact(LV_SYMBOL_TRASH);
	zassert_true(label_shown("forget only on Imp Nexus"), "asks first: a silent node (no radio here)");
	zassert_ok(implab_nodes_get(id, &node), "not forgotten after one tap");
	click_exact(LV_SYMBOL_TRASH);
	k_sleep(K_MSEC(200));
	zassert_equal(implab_nodes_get(id, &node), -ENOENT, "forgotten");
	zassert_true(label_shown("Page 1/"), "back on the Nodes screen");
}

/* Tap the tile whose title contains @p text (tiles are not buttons). */
static void tap_tile(const char *text)
{
	lv_area_t area;

	lvgl_lock();
	lv_obj_t *title = find_obj(lv_screen_active(), &lv_label_class, text);
	lv_obj_t *tile = title != NULL ? lv_obj_get_parent(title) : NULL;

	if (tile != NULL) {
		lv_obj_get_coords(tile, &area);
	}
	lvgl_unlock();
	zassert_not_null(tile, "no tile \"%s\"", text);
	tap((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
	k_sleep(K_MSEC(200));
}

/* Press the button whose label is exactly @p text (e.g. the page arrows; Back also has an arrow). */
static void click_exact(const char *text)
{
	lv_obj_t *stack[64];
	lv_obj_t *button = NULL;
	lv_area_t area;
	int top = 0;

	lvgl_lock();
	stack[top++] = lv_screen_active();
	while (top > 0 && button == NULL) {
		lv_obj_t *obj = stack[--top];

		if (lv_obj_check_type(obj, &lv_label_class) && strcmp(lv_label_get_text(obj), text) == 0 &&
		    lv_obj_check_type(lv_obj_get_parent(obj), &lv_button_class)) {
			button = lv_obj_get_parent(obj);
			lv_obj_get_coords(button, &area);
		}
		for (uint32_t i = 0; i < lv_obj_get_child_count(obj) && top < (int)ARRAY_SIZE(stack); i++) {
			stack[top++] = lv_obj_get_child(obj, i);
		}
	}
	lvgl_unlock();
	zassert_not_null(button, "no button \"%s\"", text);
	tap((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
	k_sleep(K_MSEC(200));
}

ZTEST(implab_ui_screens, test_home_tiles)
{
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 1, .sensor_name = "sys", .name = "mcu_temperature"},
		{.sensor = 0, .quantity = 1, .decimals = 0, .sensor_name = "sys", .name = "uptime"},
	};
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {2};
	uint16_t added[CONFIG_IMPLAB_NODES_MAX];
	size_t n = 0;
	const size_t limit = CONFIG_LV_Z_MEM_POOL_SIZE * POOL_LIMIT_PCT / 100;

	/* As many nodes as the nexus takes (the simulated flash may keep some from earlier runs). */
	for (uint8_t i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x70, i};
		uint16_t id;

		if (implab_nodes_add(uuid, key, list, ARRAY_SIZE(list), &id) == 0) {
			added[n++] = id;
		}
	}

	/* Home: no tile for silent nodes (no radio here: all are silent), the All nodes tile instead. */
	size_t used = show_and_measure(UI_SCREEN_HOME);

	TC_PRINT("Home: LVGL heap %zu B of %d B\n", used, CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(label_shown("no data"), "silent nodes are on Home, with a warning");
	zassert_true(label_shown("0 active"), "the All nodes tile");

	/* All nodes: 5 per page, silent ones shown with a warning, the 6th tile turns the pages. */
	tap_tile("All nodes");
	zassert_true(label_shown("Page 1/"), "All nodes screen expected");
	zassert_true(label_shown("no data"), "silent nodes are listed here");

	struct sys_memory_stats stats;

	lvgl_lock();
	lvgl_heap_stats(&stats);
	lvgl_unlock();
	TC_PRINT("All nodes, one full page: LVGL heap %zu B of %d B\n", stats.allocated_bytes,
		 CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(stats.allocated_bytes <= limit, "uses %zu B, limit %zu B", stats.allocated_bytes, limit);
	click_exact(LV_SYMBOL_RIGHT);
	zassert_true(label_shown("Page 2/"), "next page");
	click_exact(LV_SYMBOL_LEFT);
	zassert_true(label_shown("Page 1/"), "back to the first page");

	/* A node tile opens the node's screen, without the PIN. */
	struct implab_node node;

	zassert_ok(implab_nodes_get(added[0], &node));
	tap_tile(node.name);
	zassert_true(screen_has_button(LV_SYMBOL_TRASH), "node screen from its tile");

	/* A sensor error: the node is on Home (also silent), red with its code; the node screen says it. */
	struct implab_imptalk_readings e2 = {
		.count = 1,
		.values = {{.sensor = 0, .quantity = IMPLAB_IMPTALK_ERROR_QUANTITY, .value = IMPLAB_ERROR_SENSOR_READ}}};
	struct implab_imptalk_readings ok = {0};

	zassert_ok(implab_nodes_error_update(added[0], &e2, k_uptime_get()));
	used = show_and_measure(UI_SCREEN_HOME);
	TC_PRINT("Home with an error tile: LVGL heap %zu B of %d B\n", used, CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(label_shown("E1201"), "the error code on the tile");
	zassert_true(label_shown("read error"), "the error text on the tile");
	tap_tile(node.name);
	zassert_true(label_shown("Error E1201 read error since"), "the error on the node screen");
	zassert_ok(implab_nodes_error_update(added[0], &ok, k_uptime_get()));
	show_and_measure(UI_SCREEN_NODE); /* built again: shows the state now */
	zassert_true(label_shown("Last error: E1201 read error"), "the error that ended");
	zassert_false(label_shown("Error E1201 read error since"), "no current error");

	/* Home in one tap from a screen whose Back leads elsewhere. */
	click_exact(LV_SYMBOL_HOME);
	zassert_true(screen_has_button(LV_SYMBOL_SETTINGS), "Home");

	/* A threshold warning: an orange tile on Home, counted in the status bar, listed on Warnings. */
	struct implab_node_warnings cfg;
	struct implab_imptalk_readings hot = {.count = 1, .values = {{.sensor = 0, .quantity = 0, .value = 500}}};

	zassert_ok(implab_nodes_warnings_get(added[1], &cfg));
	cfg.rules[0] = (struct implab_warning_rule){.above_on = true, .above = 450};
	zassert_ok(implab_nodes_warnings_set(added[1], &cfg));
	implab_nodes_warnings_readings(added[1], &hot, k_uptime_get());
	zassert_equal(implab_attention_collect(added[1], 0, NULL, 0), 1, "one warning of this node");
	used = show_and_measure(UI_SCREEN_HOME);
	TC_PRINT("Home with a warning tile: LVGL heap %zu B of %d B\n", used, CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(label_shown(LV_SYMBOL_WARNING " MCU >"), "short on the tile");
	zassert_ok(implab_nodes_get(added[1], &node));
	tap_tile(node.name);
	zassert_true(label_shown("MCU temperature > max 45.0 " "\xc2\xb0" "C"), "in full on the node screen");
	zassert_false(label_shown("Last warning"), "none ended yet");
	struct implab_imptalk_readings cool = {.count = 1, .values = {{.sensor = 0, .quantity = 0, .value = 400}}};

	implab_nodes_warnings_readings(added[1], &cool, k_uptime_get());
	show_and_measure(UI_SCREEN_NODE);
	zassert_true(label_shown("Last warning: MCU temperature > max 45.0"), "the last warning of the node");
	implab_nodes_warnings_readings(added[1], &hot, k_uptime_get()); /* active again */
	show_and_measure(UI_SCREEN_WARNINGS);
	zassert_true(screen_has_button(": MCU temperature > max 45.0"), "listed on Warnings");

	/* More warnings than fit: pages. */
	for (size_t i = 0; i < n; i++) {
		zassert_ok(implab_nodes_warnings_get(added[i], &cfg));
		cfg.rules[0] = (struct implab_warning_rule){.above_on = true, .above = 450};
		cfg.rules[1] = (struct implab_warning_rule){.above_on = true, .above = 0};
		zassert_ok(implab_nodes_warnings_set(added[i], &cfg));
		struct implab_imptalk_readings both = {
			.count = 2, .values = {{.sensor = 0, .quantity = 0, .value = 500}, {.sensor = 0, .quantity = 1, .value = 9}}};

		implab_nodes_warnings_readings(added[i], &both, k_uptime_get());
	}
	used = show_and_measure(UI_SCREEN_WARNINGS);
	TC_PRINT("Warnings, a full page: LVGL heap %zu B of %d B\n", used, CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(label_shown("Page 1/"), "pages");
	click_exact(LV_SYMBOL_RIGHT);
	zassert_true(label_shown("Page 2/"), "the next page");

	/* Offline: no tile on Home, no warnings; sending again makes it online, with a notice. */
	zassert_ok(implab_nodes_warnings_get(added[1], &cfg));
	cfg.offline = true;
	zassert_ok(implab_nodes_warnings_set(added[1], &cfg));
	zassert_equal(implab_attention_collect(added[1], 0, NULL, 0), 0, "offline: no warnings");
	show_and_measure(UI_SCREEN_ALL_NODES);
	zassert_true(label_shown("offline"), "grey with offline in All nodes");
	implab_nodes_warnings_readings(added[1], &hot, k_uptime_get());
	implab_ui_tick(); /* the application calls it every 250 ms */
	lvgl_lock();
	lv_obj_t *notice = find_obj(lv_layer_top(), &lv_label_class, "is back online");
	bool notice_shown = notice != NULL && !lv_obj_is_hidden(notice);

	lvgl_unlock();
	zassert_true(notice_shown, "the notice, over the screen");

	for (size_t i = 0; i < n; i++) {
		implab_nodes_remove(added[i]);
	}
}

/* Tap button @p index of the button matrix number @p nth (0: the first) on the screen. */
static void tap_matrix(int nth, uint32_t index)
{
	lv_obj_t *stack[64];
	lv_obj_t *found = NULL;
	lv_area_t area;
	int top = 0;
	int seen = 0;

	lvgl_lock();
	/* In screen order: the children pushed last to first. */
	stack[top++] = lv_screen_active();
	while (top > 0 && found == NULL) {
		lv_obj_t *obj = stack[--top];

		if (lv_obj_check_type(obj, &lv_buttonmatrix_class) && seen++ == nth) {
			found = obj;
			break;
		}
		for (int32_t i = (int32_t)lv_obj_get_child_count(obj) - 1; i >= 0 && top < 64; i--) {
			stack[top++] = lv_obj_get_child(obj, i);
		}
	}
	if (found != NULL) {
		lv_obj_get_coords(found, &area);
	}
	uint32_t count = 0;

	if (found != NULL) {
		while (lv_buttonmatrix_get_button_text(found, count) != NULL) {
			count++;
		}
	}
	lvgl_unlock();
	zassert_not_null(found, "no button matrix %d", nth);
	zassert_true(index < count);
	int32_t w = (area.x2 - area.x1) / (int32_t)count;

	tap(area.x1 + w * (int32_t)index + w / 2, (area.y1 + area.y2) / 2);
	k_sleep(K_MSEC(200));
}

/* The chart: an icon on the node screen, one reading at a time (no uptime), no card here. */
ZTEST(implab_ui_screens, test_node_chart)
{
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 2, .sensor_name = "i2c0-38", .name = "temperature"},
		{.sensor = 0, .quantity = 1, .decimals = 1, .sensor_name = "i2c0-38", .name = "relative_humidity"},
		{.sensor = 1, .quantity = 2, .decimals = 0, .sensor_name = "sys", .name = "uptime"},
	};
	const struct implab_datetime now = {.year = 2026, .month = 11, .day = 25, .hour = 12};
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x43};
	uint8_t node_key[IMPLAB_IMPTALK_KEY_LEN] = {3};
	uint16_t id;

	zassert_ok(implab_clock_set(&now));
	zassert_ok(implab_nodes_add(uuid, node_key, list, ARRAY_SIZE(list), &id));
	ui_node_select(id);
	show_and_measure(UI_SCREEN_NODE);
	click_exact(LV_SYMBOL_IMAGE);
	zassert_true(label_shown(": Temperature"), "the first reading");
	zassert_true(label_shown("No card"), "no card here");
	zassert_not_null(find_obj(lv_screen_active(), &lv_chart_class, NULL), "the chart");
	lvgl_lock();
	lv_obj_t *qm = find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL);
	bool two = qm != NULL && lv_buttonmatrix_get_button_text(qm, 0) != NULL &&
		   strcmp(lv_buttonmatrix_get_button_text(qm, 0), "Temp") == 0 &&
		   strcmp(lv_buttonmatrix_get_button_text(qm, 1), "Hum") == 0 &&
		   lv_buttonmatrix_get_button_text(qm, 2) == NULL;
	lvgl_unlock();
	zassert_true(two, "Temp and Hum, no uptime");
	TC_PRINT("Chart: LVGL heap %zu B of %d B\n", show_and_measure(UI_SCREEN_NODE_CHART), CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(show_and_measure(UI_SCREEN_NODE_CHART) <= CONFIG_LV_Z_MEM_POOL_SIZE * POOL_LIMIT_PCT / 100);

	/* The other reading, then another range: kept while on this node. */
	tap_matrix(0, 1);
	zassert_true(label_shown(": Humidity"), "Hum chosen");
	tap_matrix(1, 2);
	zassert_true(label_shown("No card"), "7 d: no card either");
	click("Back");
	zassert_true(screen_has_button(LV_SYMBOL_TRASH), "Back: the node screen");
	click_exact(LV_SYMBOL_IMAGE);
	zassert_true(label_shown(": Humidity"), "the choice kept");
	lvgl_lock();
	qm = find_obj(lv_screen_active(), &lv_buttonmatrix_class, NULL);
	lv_obj_t *rm = lv_obj_get_child(lv_obj_get_parent(qm), 1); /* [readings] [ranges] */
	bool week = lv_buttonmatrix_has_button_ctrl(rm, 2, LV_BUTTONMATRIX_CTRL_CHECKED);
	lvgl_unlock();
	zassert_true(week, "the range kept: 7 d");
	click("Back");
	implab_nodes_remove(id);
}

/* The series and the numbers of a chart, as the card thread leaves it. */
ZTEST(implab_ui_screens, test_node_chart_fill)
{
	static struct implab_chart c;
	struct implab_warning_rule rule = {.above_on = true, .above = 300};
	struct ui_chart_view v;

	memset(&c, 0, sizeof(c));
	c.points = 60;
	c.p[10] = (struct implab_chart_point){.count = 2, .min = 200, .max = 220, .sum = 420};
	c.p[11] = (struct implab_chart_point){.count = 1, .min = 230, .max = 230, .sum = 230};
	ui_chart_fill(&c, &rule, &v);
	zassert_equal(v.count, 3);
	zassert_equal(v.min, 200);
	zassert_equal(v.max, 230);
	zassert_equal(v.avg, 217, "650 / 3, rounded");
	zassert_false(v.isolated, "two points next to each other: a line");
	zassert_equal(v.lo, 190, "the data and the max threshold, with a tenth of room");
	zassert_equal(v.hi, 310);

	c.p[30] = (struct implab_chart_point){.count = 1, .min = -50, .max = -50, .sum = -50};
	ui_chart_fill(&c, NULL, &v);
	zassert_true(v.isolated, "a point alone: dots");
	zassert_equal(v.min, -50);
	zassert_equal(v.hi, 230 + 28, "no thresholds: only the data");

	memset(&c, 0, sizeof(c));
	c.points = 96;
	ui_chart_fill(&c, NULL, &v);
	zassert_equal(v.count, 0, "no data");
}

/* Hold the tile whose title contains @p text: moving it. */
static void hold_tile(const char *text)
{
	lv_area_t area;

	lvgl_lock();
	lv_obj_t *title = find_obj(lv_screen_active(), &lv_label_class, text);
	lv_obj_t *t = title != NULL ? lv_obj_get_parent(title) : NULL;

	if (t != NULL) {
		lv_obj_get_coords(t, &area);
	}
	lvgl_unlock();
	zassert_not_null(t, "no tile \"%s\"", text);
	hold((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, 800);
	k_sleep(K_MSEC(200));
}

/* Tap button @p i (0 <, 1 >, 2 OK) of the moving tile, wherever it is on this page. */
static void tap_move(int i)
{
	lv_area_t a;

	lvgl_lock();
	lv_obj_t *title = find_obj(lv_screen_active(), &lv_label_class, "Move ");
	lv_obj_t *row = title != NULL ? lv_obj_get_child(lv_obj_get_parent(title), 1) : NULL;

	if (row != NULL) {
		lv_obj_get_coords(lv_obj_get_child(row, i), &a);
	}
	lvgl_unlock();
	zassert_not_null(row, "not moving");
	tap((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2);
	k_sleep(K_MSEC(200));
}

/* Settings -> Nodes: tiles as on All nodes, 5 a page; holding one moves it (PIN when set). */
ZTEST(implab_ui_screens, test_nodes_order)
{
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 1, .sensor_name = "sys", .name = "mcu_temperature"},
	};
	uint8_t node_key[IMPLAB_IMPTALK_KEY_LEN] = {4};
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	uint16_t added[6];
	char id_text[12];
	size_t n = implab_nodes_list(ids, ARRAY_SIZE(ids));

	for (size_t i = 0; i < n; i++) {
		implab_nodes_remove(ids[i]); /* the simulated flash may keep nodes of earlier runs */
	}
	for (uint8_t i = 0; i < ARRAY_SIZE(added); i++) {
		uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x50, i};

		zassert_ok(implab_nodes_add(uuid, node_key, list, 1, &added[i]));
	}
	show_and_measure(UI_SCREEN_NODES);
	zassert_true(label_shown("Page 1/2"));
	snprintf(id_text, sizeof(id_text), "(%u)", added[5]);
	zassert_false(label_shown(id_text), "the 6th node on the next page");

	/* A tap opens the node; holding moves it. */
	snprintf(id_text, sizeof(id_text), "(%u)", added[0]);
	tap_tile(id_text);
	zassert_true(screen_has_button(LV_SYMBOL_TRASH), "a tap: the node screen");
	click("Back");
	click("Back");
	click("Nodes");
	hold_tile(id_text);
	zassert_true(label_shown("Move "), "holding: moving it");
	struct sys_memory_stats stats;

	lvgl_lock();
	lvgl_heap_stats(&stats);
	lvgl_unlock();
	TC_PRINT("Nodes, a full page, moving: LVGL heap %zu B of %d B\n", stats.allocated_bytes,
		 CONFIG_LV_Z_MEM_POOL_SIZE);
	zassert_true(stats.allocated_bytes <= CONFIG_LV_Z_MEM_POOL_SIZE * POOL_LIMIT_PCT / 100);
	show_and_measure(UI_SCREEN_NODES);
	zassert_true(label_shown("Hold a node"), "built anew from outside: not moving any more");
	hold_tile(id_text);
	lvgl_lock();
	lv_obj_t *move_title = find_obj(lv_screen_active(), &lv_label_class, "Move ");
	lv_obj_t *row = move_title != NULL ? lv_obj_get_child(lv_obj_get_parent(move_title), 1) : NULL;
	bool first_off = row != NULL && lv_obj_has_state(lv_obj_get_child(row, 0), LV_STATE_DISABLED);

	lvgl_unlock();
	zassert_true(first_off, "the first one: no earlier place");
	tap_move(1);
	implab_nodes_list(ids, ARRAY_SIZE(ids));
	zassert_true(ids[0] == added[1] && ids[1] == added[0], "one place later");
	zassert_true(label_shown("Move "), "still moving");
	for (int i = 0; i < 4; i++) {
		tap_move(1);
	}
	implab_nodes_list(ids, ARRAY_SIZE(ids));
	zassert_equal(ids[5], added[0], "the last place");
	zassert_true(label_shown("Page 2/2"), "the page follows the node");
	tap_move(2);
	zassert_true(label_shown("Hold a node"), "OK: done");

	/* With a PIN: asked first, nothing moved. */
	zassert_ok(implab_pin_set("1234"));
	show_and_measure(UI_SCREEN_HOME); /* locked again */
	show_and_measure(UI_SCREEN_NODES);
	hold_tile(id_text);
	zassert_true(on_unlock_screen(), "the PIN asked");
	zassert_ok(implab_pin_remove());

	for (size_t i = 0; i < ARRAY_SIZE(added); i++) {
		implab_nodes_remove(added[i]);
	}
}

ZTEST_SUITE(implab_ui_screens, NULL, suite_setup, NULL, NULL, NULL);
