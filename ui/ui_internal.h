/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Internal interface of the UI module: screens and shared helpers. Not used outside ui/.
 * All functions here run with the LVGL lock held (from LVGL callbacks or from ui.c under the lock).
 *
 * Layout and readability rules (doc/devices.md, "Home screen"): a status bar on every screen, values
 * about 48 px, buttons at least 56 px high, 24-hour time, ISO date, warnings as icon + text + colour.
 */

#ifndef IMPLAB_UI_INTERNAL_H_
#define IMPLAB_UI_INTERNAL_H_

#include <stdbool.h>

#include <lvgl.h>

#include <implab/clock.h>
#include <implab/storage.h>
#include <implab/warnings.h>
#include <implab/ui.h>

/** Reading values on the tiles: Montserrat 36 px, digits and units only (ui/fonts/README.md). */
LV_FONT_DECLARE(implab_value_36);

/** Minimum height of anything the user touches (about 9 mm on the 3.5" 480x320 display). */
#define UI_TOUCH_MIN 56
/** Status bar height. */
#define UI_BAR_HEIGHT UI_TOUCH_MIN
#define UI_GAP        8

enum ui_screen_id {
	UI_SCREEN_HOME,
	UI_SCREEN_SETTINGS,
	UI_SCREEN_INFO,
	UI_SCREEN_DATETIME,
	UI_SCREEN_LOGS,
	UI_SCREEN_TEXT,       /**< text entry, see ui_text_edit() */
	UI_SCREEN_PIN,        /**< set, change or remove the PIN */
	UI_SCREEN_PIN_UNLOCK, /**< enter the PIN before a protected screen */
	UI_SCREEN_WIFI,       /**< Wi-Fi switch, network, state */
	UI_SCREEN_WIFI_SCAN,  /**< choose the Wi-Fi network */
	UI_SCREEN_TIMEZONE,   /**< offset from UTC and daylight saving time */
	UI_SCREEN_NODES,      /**< the known nodes */
	UI_SCREEN_NODE_JOIN,  /**< add a node (join window) */
	UI_SCREEN_NODE,       /**< one node: name, readings, forget (see ui_node_select()) */
	UI_SCREEN_SETTINGS_TIME,    /**< group: date and time, time zone */
	UI_SCREEN_SETTINGS_NETWORK, /**< group: Wi-Fi */
	UI_SCREEN_SETTINGS_DEVICE,  /**< group: name, logs, info */
	UI_SCREEN_ALL_NODES,        /**< every node, in pages of tiles */
	UI_SCREEN_NODE_INFO,        /**< identifiers, sensors and link of the node of UI_SCREEN_NODE */
	UI_SCREEN_NODE_SETTINGS,    /**< report interval and ping of the node of UI_SCREEN_NODE */
	UI_SCREEN_WARNINGS,         /**< what needs attention now: warnings, sensor errors, no data */
	UI_SCREEN_NODE_WARNINGS,    /**< the warning settings of the node of UI_SCREEN_NODE */
	UI_SCREEN_NODE_WARNING,     /**< the warnings of one sensor of that node (read only) */
	UI_SCREEN_NODE_WARNING_EDIT, /**< editing the warning of one quantity (PIN) */
	UI_SCREEN_NODE_HISTORY,     /**< the warnings and errors of a node, read from the card */
	UI_SCREEN_NODE_CHART,       /**< the chart of one reading of a node, read from the card */
	UI_SCREEN_WEB,              /**< the local page: switch, address, certificate fingerprint */
	UI_SCREEN_SECLOG,           /**< the security log in flash: the Security tab of Logs */
	UI_SCREEN_SETTINGS_SECURITY, /**< group: PIN (later the server's consents and one-time codes) */
	UI_SCREEN_COUNT,
};

/** A screen: create its widgets on @p scr; update is called once per second (may be NULL). */
struct ui_screen {
	void (*create)(lv_obj_t *scr);
	void (*update)(void);
};

extern const struct ui_screen ui_screen_home;
extern const struct ui_screen ui_screen_settings;
extern const struct ui_screen ui_screen_info;
extern const struct ui_screen ui_screen_datetime;
extern const struct ui_screen ui_screen_logs;
extern const struct ui_screen ui_screen_text;
extern const struct ui_screen ui_screen_pin;
extern const struct ui_screen ui_screen_pin_unlock;
extern const struct ui_screen ui_screen_wifi;
extern const struct ui_screen ui_screen_wifi_scan;
extern const struct ui_screen ui_screen_timezone;
extern const struct ui_screen ui_screen_nodes;
extern const struct ui_screen ui_screen_node_join;
extern const struct ui_screen ui_screen_node;
extern const struct ui_screen ui_screen_settings_time;
extern const struct ui_screen ui_screen_settings_network;
extern const struct ui_screen ui_screen_settings_device;
extern const struct ui_screen ui_screen_all_nodes;
extern const struct ui_screen ui_screen_node_info;
extern const struct ui_screen ui_screen_node_settings;
extern const struct ui_screen ui_screen_warnings;
extern const struct ui_screen ui_screen_node_warnings;
extern const struct ui_screen ui_screen_node_warning;
extern const struct ui_screen ui_screen_node_warning_edit;
extern const struct ui_screen ui_screen_node_history;
extern const struct ui_screen ui_screen_node_chart;
extern const struct ui_screen ui_screen_web;
extern const struct ui_screen ui_screen_seclog;
extern const struct ui_screen ui_screen_settings_security;

/** The tab Logs opens with: the log (@p log) or the events (from the tabs of the Security log screen). */
void ui_logs_view(bool log);

/* What needs attention now (ui/screens/warnings.c), for the status bar, the tiles and the Warnings screen. */
enum ui_warning_type {
	UI_WARNING_ERROR,     /**< sensor error of a node (red) */
	UI_WARNING_THRESHOLD, /**< a value above or below its threshold (orange) */
	UI_WARNING_NO_DATA,   /**< no messages for N report intervals (grey) */
	UI_WARNING_WEB_OPEN,  /**< the local page is on without a PIN: open to the network (the nexus's own) */
	UI_WARNING_SETTINGS_NEWER, /**< settings written by a newer firmware (the nexus's own) */
	UI_WARNING_CARD_NEWER,     /**< a card of a newer format, not written (the nexus's own) */
	UI_WARNING_CARD_FAILED,    /**< the card cannot be written, E4101 (the nexus's own, red) */
};

struct ui_warning {
	uint16_t node_id;
	uint8_t type;     /**< enum ui_warning_type */
	uint8_t quantity; /**< threshold: the place in the node's list */
	uint8_t kind;     /**< threshold: enum implab_warning_kind */
	int32_t code;     /**< error: its code */
	int64_t since_ms; /**< k_uptime_get() when it began (no data: the last message) */
};

/**
 * The warnings of all nodes (of @p node_id only, if not 0), errors first; offline nodes have none. With
 * @p node_id 0 also the nexus's own after the errors (node_id 0 in it). @p out may be NULL to count them. @return their number (at most @p max when @p out is given).
 */
size_t ui_warnings_collect(uint16_t node_id, struct ui_warning *out, size_t max);

/** Short text of a warning without the node: "Temperature > max 25.0 \xc2\xb0C", "E1201 read error", "no data". */
void ui_warning_text(const struct ui_warning *w, char *buf, size_t size);

struct implab_node_command_result;

/** How a command ended: "<check> set_interval done" or "<warning> set_interval E3402 invalid value for the node". */
void ui_command_result_text(const struct implab_node_command_result *r, char *buf, size_t size);

/** A notice over the screen for a few seconds (e.g. "Node 2 is back online"). */
void ui_notice(const char *text);
/**
 * After a change of a setting: when @p err says it was not saved to the flash, the notice
 * "E4201 nexus could not save, try again". -EINVAL (a value not taken) and -ENOENT (no such node) are not
 * save failures and get no notice. @return @p err.
 */
int ui_saved(int err);
/** The node UI_SCREEN_NODE shows (ui/screens/node.c). */
void ui_node_select(uint16_t node_id);

/** The node UI_SCREEN_NODE shows, for UI_SCREEN_NODE_INFO. */
uint16_t ui_node_selected(void);

/** @return false for a reading with no chart (the uptime: a counter, not a measurement). */
bool ui_chart_has_chart(const char *quantity);

/** What ui_chart_fill() found in a chart. */
struct ui_chart_view {
	int32_t lo, hi;           /**< the scale: the data and the thresholds that are on, with some room */
	int32_t min, max, avg;    /**< of the whole time shown */
	uint32_t count;           /**< values in it (0: no data) */
	bool isolated;            /**< a point without neighbours (no line to draw: dots) */
};

/** Fill the series of UI_SCREEN_NODE_CHART from @p c, with the thresholds of @p rule (may be NULL). */
void ui_chart_fill(const struct implab_chart *c, const struct implab_warning_rule *rule, struct ui_chart_view *v);

/*
 * The larger buffers of the screens that read the card (chart, logs, node history). One screen is shown at
 * a time, so they share this memory and one card reading request. The card thread may still be filling the
 * buffers of the screen left: ui_show() cancels its reading, and a screen writes into ui_screen_mem only
 * once implab_storage_read_done(&ui_read) (and sets path, line, user and pos of ui_read before each start).
 * The size is that of the chart screen, the largest; each screen checks that its part fits (BUILD_ASSERT).
 */
#define UI_CHART_SERIES    5
#define UI_SCREEN_MEM_SIZE (sizeof(struct implab_chart) + UI_CHART_SERIES * IMPLAB_CHART_POINTS_MAX * sizeof(int32_t))
extern uint64_t ui_screen_mem[(UI_SCREEN_MEM_SIZE + 7) / 8]; /* uint64_t: aligned for any part */
extern struct implab_storage_read ui_read;

/** A node's state in a few words, e.g. "Active 12 s, -60 dBm" or "no data 5 min" (ui/screens/nodes.c). */
void ui_node_state_text(uint16_t node_id, char *text, size_t size);

/** The time zone in a few words, e.g. "UTC+01:00 EU" (ui/screens/timezone.c). */
void ui_zone_text(char *text, size_t size, int offset_min, enum implab_dst rule);

/** The Wi-Fi state in a few words, e.g. "Connected, 192.168.1.23" (ui/screens/wifi.c). */
void ui_wifi_state_text(char *text, size_t size);

/** Replace the current screen with @p id; the old screen is deleted before the new one is built. */
void ui_show(enum ui_screen_id id);

/** Like ui_show(), but in the next LVGL cycle: for click handlers (the clicked object is deleted). */
void ui_show_later(enum ui_screen_id id);

/*
 * PIN (include/implab/pin.h). Screens that change settings (Date & time, text entry, PIN) need the PIN
 * when one is set: ui_show() opens UI_SCREEN_PIN_UNLOCK first and the requested screen after the right
 * PIN. The settings stay unlocked until the Home screen is shown or for 2 minutes without a touch.
 */

/** @return true if a PIN is set and has not been entered. */
bool ui_is_locked(void);

/** Ask for the PIN, then open @p then (for actions that are not screens, e.g. the Wi-Fi switch). */
void ui_unlock_then(enum ui_screen_id then);

/** The right PIN was entered (or a new one set): unlock. @return the screen to open next. */
enum ui_screen_id ui_unlocked(void);

/** What UI_SCREEN_TEXT edits. */
struct ui_text_request {
	const char *title;          /**< status bar title */
	const char *value;          /**< starting text */
	const char *accepted;       /**< characters that can be typed */
	uint32_t max_len;
	bool (*valid)(const char *text);
	int (*save)(const char *text);
	const char *invalid;        /**< shown while the text is not valid */
	bool password;              /**< hidden text, all printable ASCII characters on the keys */
	bool numeric;               /**< digits only: the number keypad (as for the PIN) instead of the keyboard */
	enum ui_screen_id back;     /**< opened after Save or Cancel */
};

/** Open the text entry for @p req (kept by pointer: static storage). Call from a click handler. */
void ui_text_edit(const struct ui_text_request *req);

/** The current text entry request (NULL if none). */
const struct ui_text_request *ui_text_request(void);

/** Shared data for the screens. */
const struct implab_ui_info *ui_info(void);

/**
 * Status bar at the top of a screen. Home (@p back_to == UI_SCREEN_COUNT): date and time on the left and
 * the settings button on the right. Other screens: a Back button opening @p back_to and the @p title.
 * The SD card state is shown on every screen. The bar refreshes itself once per second.
 */
void ui_status_bar(lv_obj_t *scr, const char *title, enum ui_screen_id back_to);

/** Content area below the status bar, laid out as a column. */
lv_obj_t *ui_content(lv_obj_t *scr);

/** A full-width button (at least UI_TOUCH_MIN high) that opens screen @p target when clicked. */
lv_obj_t *ui_nav_button(lv_obj_t *parent, const char *text, enum ui_screen_id target);

/**
 * A list row (at least UI_TOUCH_MIN high): @p text on the left, a value on the right; opens @p target.
 * @return the value label, so the screen can update it.
 */
lv_obj_t *ui_list_row(lv_obj_t *parent, const char *text, const char *value, enum ui_screen_id target);

/** Columns of the tiles on Settings and its groups: the same size everywhere (6 tiles without scrolling). */
#define UI_GRID_SETTINGS 3

/** A grid of tiles, @p columns (2 or 3) in a row; more rows scroll. */
lv_obj_t *ui_grid(lv_obj_t *parent, int columns);

/**
 * A tile of a ui_grid(): @p title (icon and name), a short summary below it (2 lines); opens @p target.
 * @return the summary label, for ui_grid_tile_set().
 */
lv_obj_t *ui_grid_tile(lv_obj_t *grid, const char *title, enum ui_screen_id target);

/** A tile like ui_grid_tile() that calls @p on_click (with @p user_data) instead of opening a screen. */
lv_obj_t *ui_grid_tile_action(lv_obj_t *grid, const char *title, lv_event_cb_t on_click, void *user_data);

/** Show @p summary on its tile; the tile is orange while the summary has a warning sign (LV_SYMBOL_WARNING). */
void ui_grid_tile_set(lv_obj_t *summary, const char *text);

/**
 * A list row like ui_list_row() that calls @p on_click (with @p user_data) instead of opening a screen
 * (e.g. an on/off switch). @return the value label (text without the arrow; the screen sets it).
 */
lv_obj_t *ui_action_row(lv_obj_t *parent, const char *text, lv_event_cb_t on_click, void *user_data);

/**
 * A button with @p text in its middle (an LVGL symbol or a word), @p w x @p h px, that calls @p on_click
 * with @p user_data. @return the button (the screen may disable it or give it a larger font).
 */
lv_obj_t *ui_button(lv_obj_t *parent, const char *text, int32_t w, int32_t h, lv_event_cb_t on_click,
		    void *user_data);

/**
 * A row without a look of its own (shared style): full width, as high as its content, the children side by
 * side UI_GAP apart and centred in height.
 */
lv_obj_t *ui_row(lv_obj_t *parent);

/** The same as a column: the children one below the other, UI_GAP apart. */
lv_obj_t *ui_column(lv_obj_t *parent);

/**
 * Write the value of a quantity for the screen: with its decimals ("24.81"), and the quantity "uptime"
 * (seconds) as days and time with "ALM" (at last message: the value the node sent, "3d 04:12:09 ALM").
 * Files keep the raw value.
 */
void ui_format_quantity(const char *quantity, int32_t value, uint8_t decimals, char *buf, size_t size);

/**
 * Unit of a quantity for the screen, from its name for now (" \xc2\xb0C" for temperatures, " %RH" for
 * humidity, "" otherwise); the units of each sensor come with SENSORS.CSV (stage 5).
 */
const char *ui_unit_of(const char *quantity);

/** Readable name of a quantity: "relative_humidity" -> "Humidity", other names "a_b" -> "A b". */
void ui_quantity_name(const char *quantity, char *buf, size_t size);

/** Short name of a quantity for a tile: "Temp", "Hum", "MCU", "Up", else its first 4 letters ("Pres"). */
void ui_quantity_short(const char *quantity, char *buf, size_t size);

/**
 * Shared styles: large reading values (implab_value_36), grey text for a tile without fresh data, a red
 * tile with white text for a node error, and its error code (implab_value_36 has no letters).
 */
extern lv_style_t ui_style_value;
extern lv_style_t ui_style_inactive;
extern lv_style_t ui_style_error;
extern lv_style_t ui_style_warning; /**< orange tile: a threshold warning */
extern lv_style_t ui_style_error_code;

/** A tile for the home dashboard (half the width); returns the tile to put labels into (a column). */
lv_obj_t *ui_tile(lv_obj_t *parent, const char *title);

#endif /* IMPLAB_UI_INTERNAL_H_ */
