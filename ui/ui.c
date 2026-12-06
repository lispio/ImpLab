/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Imp Lab user interface: screen management and shared helpers (see include/implab/ui.h).
 *
 * One screen in memory at a time: ui_show() deletes the old screen before building the new one, so memory
 * use depends on the largest screen, not on the number of screens (also during the change). All widgets
 * are added to the default LVGL focus group, so every screen also works with a rotary encoder (turn +
 * click), not only touch.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <lvgl.h>
#include <lvgl_mem.h>
#include <lvgl_zephyr.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#if defined(CONFIG_THREAD_ANALYZER)
#include <zephyr/debug/thread_analyzer.h>
#endif

#include <implab/clock.h>
#include <implab/config.h>
#include <implab/errors.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>
#include <implab/pin.h>
#include <implab/value.h>
#include <implab/wifi.h>
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
#include <implab/storage.h>
#endif

#include "ui_internal.h"

LOG_MODULE_REGISTER(implab_ui, LOG_LEVEL_INF);

static const struct ui_screen *const screens[UI_SCREEN_COUNT] = {
	[UI_SCREEN_HOME] = &ui_screen_home,
	[UI_SCREEN_SETTINGS] = &ui_screen_settings,
	[UI_SCREEN_INFO] = &ui_screen_info,
	[UI_SCREEN_DATETIME] = &ui_screen_datetime,
	[UI_SCREEN_LOGS] = &ui_screen_logs,
	[UI_SCREEN_TEXT] = &ui_screen_text,
	[UI_SCREEN_PIN] = &ui_screen_pin,
	[UI_SCREEN_PIN_UNLOCK] = &ui_screen_pin_unlock,
	[UI_SCREEN_WIFI] = &ui_screen_wifi,
	[UI_SCREEN_WIFI_SCAN] = &ui_screen_wifi_scan,
	[UI_SCREEN_TIMEZONE] = &ui_screen_timezone,
	[UI_SCREEN_NODES] = &ui_screen_nodes,
	[UI_SCREEN_NODE_JOIN] = &ui_screen_node_join,
	[UI_SCREEN_NODE] = &ui_screen_node,
	[UI_SCREEN_NODE_INFO] = &ui_screen_node_info,
	[UI_SCREEN_NODE_SETTINGS] = &ui_screen_node_settings,
	[UI_SCREEN_WARNINGS] = &ui_screen_warnings,
	[UI_SCREEN_NODE_WARNINGS] = &ui_screen_node_warnings,
	[UI_SCREEN_NODE_WARNING] = &ui_screen_node_warning,
	[UI_SCREEN_NODE_WARNING_EDIT] = &ui_screen_node_warning_edit,
	[UI_SCREEN_NODE_HISTORY] = &ui_screen_node_history,
	[UI_SCREEN_NODE_CHART] = &ui_screen_node_chart,
	[UI_SCREEN_WEB] = &ui_screen_web,
	[UI_SCREEN_SECLOG] = &ui_screen_seclog,
	[UI_SCREEN_SETTINGS_SECURITY] = &ui_screen_settings_security,
	[UI_SCREEN_SETTINGS_TIME] = &ui_screen_settings_time,
	[UI_SCREEN_SETTINGS_NETWORK] = &ui_screen_settings_network,
	[UI_SCREEN_SETTINGS_DEVICE] = &ui_screen_settings_device,
	[UI_SCREEN_ALL_NODES] = &ui_screen_all_nodes,
};

/* After the right PIN the settings stay unlocked until Home is shown or for this long without a touch. */
#define UNLOCK_IDLE_MS (2 * 60 * 1000)

static const struct implab_ui_info *info;
static enum ui_screen_id current = UI_SCREEN_COUNT;

uint64_t ui_screen_mem[(UI_SCREEN_MEM_SIZE + 7) / 8];
struct implab_storage_read ui_read;
static bool ready; /* LVGL started and the first screen exists */
static bool unlocked;
static enum ui_screen_id after_unlock = UI_SCREEN_SETTINGS;
static const struct ui_text_request *text_request;

/* Status bar labels of the current screen (NULL when the bar has no such label). */
static lv_obj_t *bar_clock;
static lv_obj_t *bar_set_time; /* shown instead of the clock while the time is not set */
static lv_obj_t *bar_sd;
static lv_obj_t *bar_nodes;      /* Bluetooth icon and the number of active nodes */
static lv_obj_t *bar_warnings;   /* warning icon and the number of warnings; opens the Warnings screen */
static lv_obj_t *bar_wifi;       /* icon with a red line over it for a problem */
static lv_obj_t *bar_wifi_icon;
static lv_obj_t *bar_wifi_cross;

const struct implab_ui_info *ui_info(void)
{
	return info;
}

/* Screens that change settings. */
static bool needs_pin(enum ui_screen_id id)
{
	return id == UI_SCREEN_DATETIME || id == UI_SCREEN_TEXT || id == UI_SCREEN_PIN || id == UI_SCREEN_WIFI ||
	       id == UI_SCREEN_WIFI_SCAN || id == UI_SCREEN_TIMEZONE || id == UI_SCREEN_NODE_JOIN ||
	       id == UI_SCREEN_NODE_WARNING_EDIT || id == UI_SCREEN_WEB;
}

bool ui_is_locked(void)
{
	return implab_pin_is_set() && !unlocked;
}

enum ui_screen_id ui_unlocked(void)
{
	unlocked = true;
	return after_unlock;
}

void ui_text_edit(const struct ui_text_request *req)
{
	text_request = req;
	ui_show_later(UI_SCREEN_TEXT);
}

const struct ui_text_request *ui_text_request(void)
{
	return text_request;
}

/*
 * SD state for the status bar: only the icon while the card works and the data limit is below 80%; the
 * use in orange from 80% and in red from 90%; text only when something needs attention; nothing on
 * boards without an SD card.
 */
static void sd_short(char *text, size_t len, lv_color_t *color)
{
	*color = lv_color_black();
	text[0] = '\0';
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
	struct implab_storage_status st;

	implab_storage_status(&st);
	switch (st.card) {
	case IMPLAB_CARD_OK: {
		const struct implab_storage_usage *u = &st.usage;
		unsigned int pct = u->limit_bytes > 0 ? (unsigned int)(u->used_bytes * 100 / u->limit_bytes) : 100;

		if (u->level == IMPLAB_STORAGE_OK) {
			snprintf(text, len, LV_SYMBOL_SD_CARD);
		} else {
			snprintf(text, len, LV_SYMBOL_SD_CARD " %u%%", pct);
			*color = lv_palette_main(u->level == IMPLAB_STORAGE_CRITICAL ? LV_PALETTE_RED
										 : LV_PALETTE_ORANGE);
		}
		break;
	}
	case IMPLAB_CARD_ABSENT:
		snprintf(text, len, LV_SYMBOL_SD_CARD " No SD");
		break;
	case IMPLAB_CARD_NONE:
		break;
	case IMPLAB_CARD_NO_FAT:
		/* Usually a card that did not start properly: taking it out and in again helps. */
		snprintf(text, len, LV_SYMBOL_WARNING " Reinsert SD");
		*color = lv_palette_main(LV_PALETTE_ORANGE);
		break;
	case IMPLAB_CARD_NEWER:
		/* Not an error of the card: its files are of a newer firmware (Warnings and Info say so). */
		snprintf(text, len, LV_SYMBOL_WARNING " SD format");
		*color = lv_palette_main(LV_PALETTE_ORANGE);
		break;
	default:
		snprintf(text, len, LV_SYMBOL_WARNING " SD error");
		*color = lv_palette_main(LV_PALETTE_RED);
		break;
	}
#endif
}

/*
 * Wi-Fi in the status bar, left of the SD card (variant 2): no icon while Wi-Fi is off, grey while
 * connecting (or no network chosen), normal while connected, crossed out in red when there is a problem.
 */
static void set_text_if_changed(lv_obj_t *label, const char *text);

static void update_wifi(void)
{
	struct implab_wifi_status st;

	implab_wifi_status(&st);
	bool hidden = st.state == IMPLAB_WIFI_OFF;
	bool problem = st.state == IMPLAB_WIFI_PROBLEM;
	lv_color_t color = st.state == IMPLAB_WIFI_CONNECTED || st.state == IMPLAB_WIFI_AP ? lv_color_black()
			   : problem                          ? lv_palette_main(LV_PALETTE_RED)
							      : lv_palette_main(LV_PALETTE_GREY);

	if (lv_obj_is_hidden(bar_wifi) != hidden) {
		lv_obj_set_hidden(bar_wifi, hidden);
	}
	if (lv_obj_is_hidden(bar_wifi_cross) == problem) {
		lv_obj_set_hidden(bar_wifi_cross, !problem);
	}
	if (!lv_color_eq(lv_obj_get_style_text_color(bar_wifi_icon, 0), color)) {
		lv_obj_set_style_text_color(bar_wifi_icon, color, 0);
	}
	set_text_if_changed(bar_wifi_icon, st.state == IMPLAB_WIFI_AP ? LV_SYMBOL_WIFI " AP" : LV_SYMBOL_WIFI);
}

/*
 * Nodes over BLE in the status bar, left of Wi-Fi: no icon without joined nodes; the number of active
 * nodes (data within implab_nodes_silent_ms(): two report intervals) when all are active, "active/joined" in orange when some
 * are silent, in red when none sends or a node reports an error. Nodes over other links (LoRa) will get their own icon.
 */

static void update_nodes(void)
{
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t active = MIN(implab_nodes_ble_active(), known);
	char text[32];
	lv_color_t color = active == 0 || implab_nodes_any_error() ? lv_palette_main(LV_PALETTE_RED)
			   : active == known                       ? lv_color_black()
								   : lv_palette_main(LV_PALETTE_ORANGE);

	if (active == known) {
		snprintf(text, sizeof(text), LV_SYMBOL_BLUETOOTH " %u", (unsigned int)active);
	} else {
		snprintf(text, sizeof(text), LV_SYMBOL_BLUETOOTH " %u/%u", (unsigned int)active, (unsigned int)known);
	}
	if (lv_obj_is_hidden(bar_nodes) != (known == 0)) {
		lv_obj_set_hidden(bar_nodes, known == 0);
	}
	set_text_if_changed(bar_nodes, text);
	if (!lv_color_eq(lv_obj_get_style_text_color(bar_nodes, 0), color)) {
		lv_obj_set_style_text_color(bar_nodes, color, 0);
	}
}

/* Change a label only when its text changes, so an unchanged status bar is not redrawn on every tick. */
static void set_text_if_changed(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0) {
		lv_label_set_text(label, text);
	}
}

/* Warnings in the status bar: hidden without any; the number, orange, red when a sensor error is among them. */
static void update_warnings(void)
{
	struct ui_warning first;
	size_t n = ui_warnings_collect(0, NULL, 0);
	char text[16];

	if (lv_obj_is_hidden(bar_warnings) != (n == 0)) {
		lv_obj_set_hidden(bar_warnings, n == 0);
	}
	if (n == 0) {
		return;
	}
	snprintf(text, sizeof(text), LV_SYMBOL_WARNING " %u", (unsigned int)n);
	set_text_if_changed(bar_warnings, text);
	/* Errors come first in the list. */
	bool error = ui_warnings_collect(0, &first, 1) == 1 &&
		     (first.type == UI_WARNING_ERROR || first.type == UI_WARNING_CARD_FAILED);
	lv_color_t color = lv_palette_main(error ? LV_PALETTE_RED : LV_PALETTE_ORANGE);

	if (!lv_color_eq(lv_obj_get_style_text_color(bar_warnings, 0), color)) {
		lv_obj_set_style_text_color(bar_warnings, color, 0);
	}
}

/* ---- notices: one line over the screen for a few seconds ---- */

#define NOTICE_MS 5000

static lv_obj_t *notice;

static void notice_done(lv_timer_t *t)
{
	ARG_UNUSED(t);
	lv_obj_set_hidden(notice, true);
}

void ui_notice(const char *text)
{
	static lv_timer_t *timer;

	if (notice == NULL) {
		/* On the top layer: it stays when the screen changes. */
		notice = lv_label_create(lv_layer_top());
		lv_obj_set_style_bg_color(notice, lv_color_black(), 0);
		lv_obj_set_style_bg_opa(notice, LV_OPA_COVER, 0);
		lv_obj_set_style_text_color(notice, lv_color_white(), 0);
		lv_obj_set_style_pad_all(notice, UI_GAP, 0);
		lv_obj_align(notice, LV_ALIGN_BOTTOM_MID, 0, -UI_GAP);
		timer = lv_timer_create(notice_done, NOTICE_MS, NULL);
		lv_timer_set_repeat_count(timer, -1);
	}
	lv_label_set_text(notice, text);
	lv_obj_set_hidden(notice, false);
	lv_timer_reset(timer);
}

int ui_saved(int err)
{
	char text[IMPLAB_ERROR_TEXT_MAX + 16];

	if (err != 0 && err != -EINVAL && err != -ENOENT) {
		snprintf(text, sizeof(text), LV_SYMBOL_WARNING " " IMPLAB_CODE_FMT " %s",
			 IMPLAB_CODE_ARG(IMPLAB_ERROR_NEXUS_SAVE), implab_error_text(IMPLAB_ERROR_NEXUS_SAVE));
		ui_notice(text);
	}
	return err;
}

/* A node that was offline sends again: tell it once. */
static void check_back_online(void)
{
	uint16_t id;
	struct implab_node node;

	if (implab_nodes_back_online(&id) && implab_nodes_get(id, &node) == 0) {
		char text[IMPLAB_NODE_NAME_MAX + 24];

		snprintf(text, sizeof(text), "%s is back online", node.name);
		ui_notice(text);
	}
}

static void update_status_bar(void)
{
	if (bar_clock != NULL) {
		struct implab_datetime now;

		bool set = implab_clock_is_set() && implab_clock_get(&now) == 0;

		if (set) {
			char text[32];

			snprintf(text, sizeof(text), "%02u:%02u:%02u  %04u-%02u-%02u", now.hour, now.minute,
				 now.second, now.year, now.month, now.day);
			set_text_if_changed(bar_clock, text);
		}
		/* The warning takes the clock's place, so the tiles below never move. */
		lv_obj_set_hidden(bar_clock, !set);
		lv_obj_set_hidden(bar_set_time, set);
	}
	if (bar_sd != NULL) {
		char text[24];
		lv_color_t color;

		sd_short(text, sizeof(text), &color);
		set_text_if_changed(bar_sd, text);
		if (!lv_color_eq(lv_obj_get_style_text_color(bar_sd, 0), color)) {
			lv_obj_set_style_text_color(bar_sd, color, 0);
		}
	}
	if (bar_wifi != NULL) {
		update_wifi();
	}
	if (bar_nodes != NULL) {
		update_nodes();
	}
	if (bar_warnings != NULL) {
		update_warnings();
	}
}

void ui_show(enum ui_screen_id id)
{
	if (id >= UI_SCREEN_COUNT) {
		return;
	}
	if (id == UI_SCREEN_HOME) {
		unlocked = false;
	}
	if (needs_pin(id) && ui_is_locked()) {
		after_unlock = id;
		id = UI_SCREEN_PIN_UNLOCK;
	}
	/*
	 * One screen in memory at a time, also during the change: make an empty screen active, delete the
	 * old screen with all its widgets, and only then build the new one. Building the new screen first
	 * would briefly need memory for two full screens.
	 */
	lv_obj_t *old = lv_screen_active();
	lv_obj_t *scr = lv_obj_create(NULL);

	/* The card reading of the screen left stops at its next line (the next screen waits for it: ui_read). */
	implab_storage_read_cancel(&ui_read);

	lv_group_remove_all_objs(lv_group_get_default());
	lv_screen_load(scr);
	if (old != NULL) {
		lv_obj_delete(old);
	}
	bar_clock = NULL;
	bar_set_time = NULL;
	bar_sd = NULL;
	bar_nodes = NULL;
	bar_warnings = NULL;
	bar_wifi = NULL;
	bar_wifi_icon = NULL;
	bar_wifi_cross = NULL;
	screens[id]->create(scr);
	current = id;
	update_status_bar();
	if (screens[id]->update != NULL) {
		screens[id]->update();
	}
}

static void show_async(void *id)
{
	ui_show((enum ui_screen_id)(uintptr_t)id);
}

/*
 * A click must not change the screen directly: that deletes the clicked button while LVGL is still
 * processing its event, and LVGL then uses the deleted object (crash). The change is deferred to the
 * next LVGL cycle instead.
 */
static void on_nav_clicked(lv_event_t *e)
{
	lv_async_call(show_async, lv_event_get_user_data(e));
}

void ui_show_later(enum ui_screen_id id)
{
	lv_async_call(show_async, (void *)(uintptr_t)id);
}

void ui_unlock_then(enum ui_screen_id then)
{
	after_unlock = then;
	ui_show_later(UI_SCREEN_PIN_UNLOCK);
}

static lv_obj_t *nav_target(lv_obj_t *obj, enum ui_screen_id target)
{
	lv_obj_add_event_cb(obj, on_nav_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)target);
	return obj;
}

/* Width of the Back button; the Home button follows it. */
#define BACK_WIDTH 90

void ui_status_bar(lv_obj_t *scr, const char *title, enum ui_screen_id back_to)
{
	lv_obj_t *bar = lv_obj_create(scr);

	lv_obj_set_size(bar, LV_PCT(100), UI_BAR_HEIGHT);
	lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_set_style_radius(bar, 0, 0);
	lv_obj_set_style_border_width(bar, 0, 0);
	lv_obj_set_style_pad_hor(bar, UI_GAP, 0);
	lv_obj_set_style_pad_ver(bar, 0, 0);
	lv_obj_set_style_bg_color(bar, lv_palette_lighten(LV_PALETTE_GREY, 3), 0);
	lv_obj_set_scrollable(bar, false);

	if (back_to < UI_SCREEN_COUNT) {
		lv_obj_t *back = nav_target(lv_button_create(bar), back_to);

		lv_obj_set_size(back, BACK_WIDTH, UI_TOUCH_MIN - UI_GAP);
		lv_obj_align(back, LV_ALIGN_LEFT_MID, 0, 0);
		lv_obj_t *text = lv_label_create(back);

		lv_label_set_text(text, LV_SYMBOL_LEFT " Back");
		lv_obj_center(text);

		/* Home in one tap, where Back does not lead there. */
		if (back_to != UI_SCREEN_HOME) {
			lv_obj_t *home = nav_target(lv_button_create(bar), UI_SCREEN_HOME);

			lv_obj_set_size(home, UI_TOUCH_MIN, UI_TOUCH_MIN - UI_GAP);
			lv_obj_align(home, LV_ALIGN_LEFT_MID, BACK_WIDTH + UI_GAP, 0);
			lv_obj_t *icon = lv_label_create(home);

			lv_obj_set_style_text_font(icon, &lv_font_montserrat_24, 0);
			lv_label_set_text(icon, LV_SYMBOL_HOME);
			lv_obj_center(icon);
		}

		/* Between the buttons and the icons: a long title (a node name) ends with "...". */
		lv_obj_t *label = lv_label_create(bar);

		lv_obj_set_style_text_font(label, &lv_font_montserrat_24, 0);
		lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
		int side = BACK_WIDTH + UI_GAP + (back_to != UI_SCREEN_HOME ? UI_TOUCH_MIN + UI_GAP : 0);

		lv_obj_set_width(label, LV_HOR_RES - 2 * side);
		lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
		lv_label_set_text(label, title);
		lv_obj_center(label);
	} else {
		bar_clock = lv_label_create(bar);
		lv_obj_set_style_text_font(bar_clock, &lv_font_montserrat_24, 0);
		lv_obj_align(bar_clock, LV_ALIGN_LEFT_MID, 0, 0);

		/* Warning as icon + text + colour; opens the Date & time screen. */
		bar_set_time = nav_target(lv_button_create(bar), UI_SCREEN_DATETIME);
		lv_obj_set_height(bar_set_time, UI_TOUCH_MIN - UI_GAP);
		lv_obj_align(bar_set_time, LV_ALIGN_LEFT_MID, 0, 0);
		lv_obj_set_style_bg_color(bar_set_time, lv_palette_main(LV_PALETTE_ORANGE), 0);
		lv_obj_t *warning = lv_label_create(bar_set_time);

		lv_label_set_text(warning, LV_SYMBOL_WARNING " Set time");
		lv_obj_center(warning);

		lv_obj_t *settings = nav_target(lv_button_create(bar), UI_SCREEN_SETTINGS);

		lv_obj_set_size(settings, UI_TOUCH_MIN, UI_TOUCH_MIN - UI_GAP);
		lv_obj_align(settings, LV_ALIGN_RIGHT_MID, 0, 0);
		lv_obj_t *icon = lv_label_create(settings);

		lv_obj_set_style_text_font(icon, &lv_font_montserrat_24, 0);
		lv_label_set_text(icon, LV_SYMBOL_SETTINGS);
		lv_obj_center(icon);
	}

	/*
	 * Device state icons (Wi-Fi, SD card) in a row: left of the settings button on Home, at the right edge
	 * on the other screens. A hidden icon takes no space.
	 */
	lv_obj_t *icons = lv_obj_create(bar);

	lv_obj_remove_style_all(icons);
	lv_obj_set_size(icons, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(icons, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(icons, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(icons, UI_GAP, 0);
	lv_obj_align(icons, LV_ALIGN_RIGHT_MID, back_to < UI_SCREEN_COUNT ? 0 : -(UI_TOUCH_MIN + UI_GAP), 0);

	/* The line over the icon: from its bottom left to its top right corner. */
	static const lv_point_precise_t cross[] = {{0, 16}, {18, 0}};

	bar_warnings = nav_target(lv_label_create(icons), UI_SCREEN_WARNINGS);
	lv_obj_set_clickable(bar_warnings, true);
	lv_obj_set_ext_click_area(bar_warnings, UI_GAP); /* a small label: a larger area to touch */
	lv_label_set_text(bar_warnings, "");
	lv_obj_set_hidden(bar_warnings, true);

	bar_nodes = lv_label_create(icons);
	lv_label_set_text(bar_nodes, "");
	lv_obj_set_hidden(bar_nodes, true);

	bar_wifi = lv_obj_create(icons);
	lv_obj_remove_style_all(bar_wifi);
	lv_obj_set_size(bar_wifi, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	bar_wifi_icon = lv_label_create(bar_wifi);
	lv_label_set_text(bar_wifi_icon, LV_SYMBOL_WIFI);
	lv_obj_set_style_text_color(bar_wifi_icon, lv_palette_main(LV_PALETTE_GREY), 0);
	bar_wifi_cross = lv_line_create(bar_wifi);
	lv_line_set_points(bar_wifi_cross, cross, ARRAY_SIZE(cross));
	lv_obj_set_style_line_width(bar_wifi_cross, 2, 0);
	lv_obj_set_style_line_color(bar_wifi_cross, lv_palette_main(LV_PALETTE_RED), 0);
	lv_obj_set_floating(bar_wifi_cross, true);
	lv_obj_set_hidden(bar_wifi_cross, true);
	lv_obj_set_hidden(bar_wifi, true);
	bar_sd = lv_label_create(icons);
}

lv_obj_t *ui_content(lv_obj_t *scr)
{
	lv_obj_t *area = lv_obj_create(scr);

	lv_obj_set_size(area, LV_PCT(100), LV_VER_RES - UI_BAR_HEIGHT);
	lv_obj_align(area, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_style_radius(area, 0, 0);
	lv_obj_set_style_border_width(area, 0, 0);
	lv_obj_set_style_pad_all(area, UI_GAP, 0);
	lv_obj_set_style_pad_gap(area, UI_GAP, 0);
	lv_obj_set_flex_flow(area, LV_FLEX_FLOW_ROW_WRAP);
	return area;
}

lv_obj_t *ui_nav_button(lv_obj_t *parent, const char *text, enum ui_screen_id target)
{
	lv_obj_t *button = nav_target(lv_button_create(parent), target);

	lv_obj_set_size(button, LV_PCT(100), UI_TOUCH_MIN);
	lv_obj_t *label = lv_label_create(button);

	lv_label_set_text(label, text);
	lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
	return button;
}

#define TILE_HEIGHT 120

lv_obj_t *ui_grid(lv_obj_t *parent, int columns)
{
	lv_obj_t *grid = lv_obj_create(parent);

	lv_obj_remove_style_all(grid);
	lv_obj_set_size(grid, LV_PCT(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	/* From the left with a fixed gap: a tile has the same place on every screen, also in a short last row. */
	lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(grid, UI_GAP, 0);
	lv_obj_set_style_pad_column(grid, UI_GAP, 0); /* pixels: LVGL takes no percentage here */
	/*
	 * The tile width for this many columns, leaving room for the gaps (3 x 31 % + 2 x 8 px, 2 x 48 % + 8 px, under
	 * the width of the screen, so a row never wraps early): kept in the grid for its tiles.
	 */
	lv_obj_set_user_data(grid, (void *)(intptr_t)(columns <= 2 ? LV_PCT(48) : LV_PCT(31)));
	return grid;
}

static lv_obj_t *tile_fill(lv_obj_t *grid, lv_obj_t *tile, const char *title);

lv_obj_t *ui_grid_tile(lv_obj_t *grid, const char *title, enum ui_screen_id target)
{
	return tile_fill(grid, nav_target(lv_button_create(grid), target), title);
}

lv_obj_t *ui_grid_tile_action(lv_obj_t *grid, const char *title, lv_event_cb_t on_click, void *user_data)
{
	lv_obj_t *tile = lv_button_create(grid);

	lv_obj_add_event_cb(tile, on_click, LV_EVENT_CLICKED, user_data);
	return tile_fill(grid, tile, title);
}

/* The size and the two labels of a tile. @return the summary label. */
static lv_obj_t *tile_fill(lv_obj_t *grid, lv_obj_t *tile, const char *title)
{
	lv_obj_set_size(tile, (int32_t)(intptr_t)lv_obj_get_user_data(grid), TILE_HEIGHT);
	lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(tile, UI_GAP, 0);

	lv_obj_t *name = lv_label_create(tile);

	lv_label_set_text(name, title);

	lv_obj_t *summary = lv_label_create(tile);
	const lv_font_t *font = lv_obj_get_style_text_font(summary, LV_PART_MAIN);

	/* Two lines at most; a longer summary ends with "...". */
	lv_obj_set_size(summary, LV_PCT(100), 2 * lv_font_get_line_height(font));
	lv_label_set_long_mode(summary, LV_LABEL_LONG_MODE_DOTS);
	lv_label_set_text(summary, "");
	return summary;
}

void ui_grid_tile_set(lv_obj_t *summary, const char *text)
{
	lv_obj_t *tile = lv_obj_get_parent(summary);
	bool warning = strstr(text, LV_SYMBOL_WARNING) != NULL;

	if (strcmp(lv_label_get_text(summary), text) != 0) {
		lv_label_set_text(summary, text);
	}
	/* LV_STATE_USER_1 marks a tile with the warning style, so the style changes only with the state. */
	if (lv_obj_has_state(tile, LV_STATE_USER_1) != warning) {
		lv_obj_set_state(tile, LV_STATE_USER_1, warning);
		if (warning) {
			lv_obj_add_style(tile, &ui_style_warning, 0);
		} else {
			lv_obj_remove_style(tile, &ui_style_warning, 0);
		}
	}
}

lv_obj_t *ui_list_row(lv_obj_t *parent, const char *text, const char *value, enum ui_screen_id target)
{
	lv_obj_t *row = nav_target(lv_button_create(parent), target);

	lv_obj_set_size(row, LV_PCT(100), UI_TOUCH_MIN);
	lv_obj_t *label = lv_label_create(row);

	lv_label_set_text(label, text);
	lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);

	lv_obj_t *value_label = lv_label_create(row);

	lv_label_set_text_fmt(value_label, "%s  " LV_SYMBOL_RIGHT, value);
	lv_obj_align(value_label, LV_ALIGN_RIGHT_MID, 0, 0);
	return value_label;
}

void ui_format_quantity(const char *quantity, int32_t value, uint8_t decimals, char *buf, size_t size)
{
	if (strcmp(quantity, "uptime") == 0 && decimals == 0) {
		/* "ALM" (at last message): the node's uptime when it sent it, not counted on between messages. */
		int n = implab_value_format_duration(value, buf, size);

		if (n > 0) {
			snprintf(&buf[n], size - n, " ALM");
		}
	} else {
		implab_value_format(value, decimals, buf, size);
	}
}

const char *ui_unit_of(const char *quantity)
{
	if (strstr(quantity, "temperature") != NULL) {
		return " \xc2\xb0" "C";
	}
	if (strstr(quantity, "humidity") != NULL) {
		return " %RH";
	}
	return "";
}

void ui_quantity_name(const char *quantity, char *buf, size_t size)
{
	static const char *const names[][2] = {
		{"relative_humidity", "Humidity"},
		{"mcu_temperature", "MCU temperature"},
	};

	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		if (strcmp(quantity, names[i][0]) == 0) {
			snprintf(buf, size, "%s", names[i][1]);
			return;
		}
	}
	snprintf(buf, size, "%s", quantity);
	for (char *c = buf; *c != '\0'; c++) {
		if (*c == '_') {
			*c = ' ';
		}
	}
	if (buf[0] >= 'a' && buf[0] <= 'z') {
		buf[0] = (char)(buf[0] - 'a' + 'A');
	}
}

void ui_quantity_short(const char *quantity, char *buf, size_t size)
{
	static const char *const names[][2] = {
		{"temperature", "Temp"},
		{"relative_humidity", "Hum"},
		{"mcu_temperature", "MCU"},
		{"uptime", "Up"},
	};

	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		if (strcmp(quantity, names[i][0]) == 0) {
			snprintf(buf, size, "%s", names[i][1]);
			return;
		}
	}
	snprintf(buf, size, "%.4s", quantity);
	if (buf[0] >= 'a' && buf[0] <= 'z') {
		buf[0] = (char)(buf[0] - 'a' + 'A');
	}
}

lv_obj_t *ui_button(lv_obj_t *parent, const char *text, int32_t w, int32_t h, lv_event_cb_t on_click,
		    void *user_data)
{
	lv_obj_t *b = lv_button_create(parent);
	lv_obj_t *label = lv_label_create(b);

	lv_obj_set_size(b, w, h);
	lv_obj_add_event_cb(b, on_click, LV_EVENT_CLICKED, user_data);
	lv_label_set_text(label, text);
	lv_obj_center(label);
	return b;
}

static lv_style_t row_style;
static lv_style_t column_style;

static lv_obj_t *bare(lv_obj_t *parent, lv_style_t *style)
{
	lv_obj_t *obj = lv_obj_create(parent);

	lv_obj_remove_style_all(obj);
	lv_obj_add_style(obj, style, 0);
	return obj;
}

lv_obj_t *ui_row(lv_obj_t *parent)
{
	return bare(parent, &row_style);
}

lv_obj_t *ui_column(lv_obj_t *parent)
{
	return bare(parent, &column_style);
}

lv_obj_t *ui_action_row(lv_obj_t *parent, const char *text, lv_event_cb_t on_click, void *user_data)
{
	lv_obj_t *row = lv_button_create(parent);

	lv_obj_add_event_cb(row, on_click, LV_EVENT_CLICKED, user_data);
	lv_obj_set_size(row, LV_PCT(100), UI_TOUCH_MIN);
	lv_obj_t *label = lv_label_create(row);

	lv_label_set_text(label, text);
	lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);

	lv_obj_t *value_label = lv_label_create(row);

	lv_label_set_text(value_label, "");
	lv_obj_align(value_label, LV_ALIGN_RIGHT_MID, 0, 0);
	return value_label;
}

/*
 * Shared styles: a style property set on one object takes LVGL memory for that object, a shared style
 * none (node stage: each tile with its own properties took 2.5 KB, nine tiles did not fit the pool).
 */
static lv_style_t tile_style;
lv_style_t ui_style_value;
lv_style_t ui_style_inactive;
lv_style_t ui_style_error;
lv_style_t ui_style_warning;
lv_style_t ui_style_error_code;

static void styles_init(void)
{
	/*
	 * Tiles: three per row and two rows visible (480x320: 149x120 px); more tiles scroll. The size is
	 * fixed, so every tile keeps its place whatever it shows.
	 */
	lv_style_init(&tile_style);
	lv_style_set_width(&tile_style, (LV_HOR_RES - 4 * UI_GAP) / 3);
	lv_style_set_height(&tile_style, (LV_VER_RES - UI_BAR_HEIGHT - 3 * UI_GAP) / 2);
	lv_style_set_layout(&tile_style, LV_LAYOUT_FLEX);
	lv_style_set_flex_flow(&tile_style, LV_FLEX_FLOW_COLUMN);
	lv_style_set_pad_all(&tile_style, 6);
	lv_style_set_pad_row(&tile_style, 2);

	lv_style_init(&ui_style_value);
	lv_style_set_text_font(&ui_style_value, &implab_value_36);

	/* ui_row(), ui_column(): containers without a look of their own. */
	lv_style_init(&row_style);
	lv_style_set_width(&row_style, LV_PCT(100));
	lv_style_set_height(&row_style, LV_SIZE_CONTENT);
	lv_style_set_layout(&row_style, LV_LAYOUT_FLEX);
	lv_style_set_flex_flow(&row_style, LV_FLEX_FLOW_ROW);
	lv_style_set_flex_cross_place(&row_style, LV_FLEX_ALIGN_CENTER);
	lv_style_set_pad_gap(&row_style, UI_GAP);
	lv_style_init(&column_style);
	lv_style_set_width(&column_style, LV_PCT(100));
	lv_style_set_height(&column_style, LV_SIZE_CONTENT);
	lv_style_set_layout(&column_style, LV_LAYOUT_FLEX);
	lv_style_set_flex_flow(&column_style, LV_FLEX_FLOW_COLUMN);
	lv_style_set_pad_gap(&column_style, UI_GAP);

	/* Text colour is inherited: on a tile it greys all its labels. */
	lv_style_init(&ui_style_inactive);
	lv_style_set_text_color(&ui_style_inactive, lv_palette_main(LV_PALETTE_GREY));

	lv_style_init(&ui_style_error);
	lv_style_set_bg_color(&ui_style_error, lv_palette_main(LV_PALETTE_RED));
	lv_style_set_bg_opa(&ui_style_error, LV_OPA_COVER);
	lv_style_set_text_color(&ui_style_error, lv_color_white());

	lv_style_init(&ui_style_warning);
	lv_style_set_bg_color(&ui_style_warning, lv_palette_main(LV_PALETTE_ORANGE));
	lv_style_set_bg_opa(&ui_style_warning, LV_OPA_COVER);
	lv_style_set_text_color(&ui_style_warning, lv_color_black());

	lv_style_init(&ui_style_error_code);
	lv_style_set_text_font(&ui_style_error_code, &lv_font_montserrat_24);
}

lv_obj_t *ui_tile(lv_obj_t *parent, const char *title)
{
	lv_obj_t *tile = lv_obj_create(parent);

	lv_obj_add_style(tile, &tile_style, 0);
	lv_obj_set_scrollable(tile, false);

	lv_obj_t *label = lv_label_create(tile);

	lv_label_set_text(label, title);
	return tile;
}

int implab_ui_init(const struct implab_ui_info *device_info)
{
	const struct device *display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

	if (!device_is_ready(display)) {
		LOG_ERR("display not ready");
		return -ENODEV;
	}

	int ret = lvgl_init();

	if (ret != 0) {
		LOG_ERR("LVGL init failed (%d)", ret);
		return ret;
	}
	info = device_info;

	lvgl_lock();
	styles_init();
	lv_group_set_default(lv_group_create());
	ui_show(UI_SCREEN_HOME);
	lvgl_unlock();
	ready = true;

	display_blanking_off(display);
	LOG_INF("display %dx%d ready", (int)lv_display_get_horizontal_resolution(lv_display_get_default()),
		(int)lv_display_get_vertical_resolution(lv_display_get_default()));
	return 0;
}

void implab_ui_tick(void)
{
	static int64_t last_second = -1;

	if (!ready) {
		return;
	}
	int64_t second = k_uptime_get() / 1000;

	lvgl_lock();
	if (unlocked && lv_display_get_inactive_time(NULL) > UNLOCK_IDLE_MS) {
		unlocked = false;
		if (current != UI_SCREEN_HOME) {
			ui_show(UI_SCREEN_HOME);
		}
	}
	/* Every tick, so the seconds on the clock change on time; the label is redrawn only when they do. */
	update_status_bar();
	check_back_online();
	if (second != last_second && current < UI_SCREEN_COUNT && screens[current]->update != NULL) {
		screens[current]->update();
	}
	last_second = second;
	lvgl_unlock();
}

void implab_ui_pause(void)
{
	if (ready) {
		lvgl_lock();
	}
}

void implab_ui_resume(void)
{
	if (ready) {
		lvgl_unlock();
	}
}

void implab_ui_log_memory(void)
{
	if (!ready) {
		return;
	}
	/* Measurement tools are enabled per board (boards/<board>.conf). */
#if defined(CONFIG_SYS_HEAP_RUNTIME_STATS)
	struct sys_memory_stats stats;

	lvgl_heap_stats(&stats);
	LOG_INF("LVGL heap: used %zu B, max used %zu B, free %zu B", stats.allocated_bytes,
		stats.max_allocated_bytes, stats.free_bytes);
#endif
#if defined(CONFIG_THREAD_ANALYZER)
	thread_analyzer_print(0);
#endif
}
