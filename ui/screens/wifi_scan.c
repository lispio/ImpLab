/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Choosing the Wi-Fi network: a scan lists the networks in range (strongest first: open, WPA2-Personal, mixed
 * WPA2/WPA3 joined as WPA2). A WPA3-only network this firmware cannot join is listed greyed out with "WPA3 only:
 * not supported" and cannot be chosen (lib/wifi, joinable). A tap on a secured network asks for its password
 * (hidden text entry); an open one is used as it is. Then the nexus connects (lib/wifi).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/config.h>
#include <implab/wifi.h>

#include "../ui_internal.h"

static struct implab_wifi_network nets[IMPLAB_WIFI_SCAN_MAX];
static size_t shown;
static bool listed;
static struct implab_wifi_network chosen;
static lv_obj_t *list;
static lv_obj_t *state_label;

static bool password_valid(const char *text)
{
	return implab_config_wifi_password_is_valid(text, false);
}

static int password_save(const char *text)
{
	int err = ui_saved(implab_config_set_wifi_network(chosen.ssid, chosen.security, text));

	implab_wifi_apply();
	return err;
}

static const struct ui_text_request password_request = {
	.title = "Password",
	.value = "",
	.accepted = NULL,
	.max_len = IMPLAB_WIFI_PASSWORD_MAX,
	.valid = password_valid,
	.save = password_save,
	.invalid = LV_SYMBOL_WARNING " 8 to 63 characters",
	.back = UI_SCREEN_WIFI,
	.password = true,
};

static void on_network(lv_event_t *e)
{
	size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);

	if (i >= shown || !nets[i].joinable) {
		return;
	}
	chosen = nets[i];
	if (chosen.security == 0) { /* open */
		ui_saved(implab_config_set_wifi_network(chosen.ssid, chosen.security, ""));
		implab_wifi_apply();
		ui_show_later(UI_SCREEN_WIFI);
	} else {
		ui_text_edit(&password_request);
	}
}

static void start_scan(void)
{
	listed = false;
	shown = 0;
	lv_obj_clean(list);
	lv_label_set_text(state_label, implab_wifi_scan() == 0 ? "Scanning..." : LV_SYMBOL_WARNING " Cannot scan");
}

static void on_again(lv_event_t *e)
{
	ARG_UNUSED(e);
	start_scan();
}

static void update(void)
{
	bool done;

	if (listed) {
		return;
	}
	shown = implab_wifi_scan_results(nets, ARRAY_SIZE(nets), &done);
	if (!done) {
		return;
	}
	listed = true;
	lv_label_set_text(state_label, shown > 0 ? "" : "No networks found");
	for (size_t i = 0; i < shown; i++) {
		char text[IMPLAB_WIFI_SSID_MAX + 24];

		lv_obj_t *value = ui_action_row(list, nets[i].ssid, on_network, (void *)(uintptr_t)i);

		if (!nets[i].joinable) {
			lv_obj_add_state(lv_obj_get_parent(value), LV_STATE_DISABLED);
			lv_label_set_text(value, "WPA3 only: not supported");
			continue;
		}
		snprintf(text, sizeof(text), "%d dBm  %s", nets[i].rssi,
			 nets[i].security == 0 ? "open" : LV_SYMBOL_EYE_CLOSE);
		lv_label_set_text(value, text);
	}
}

static void create(lv_obj_t *scr)
{
	ui_status_bar(scr, "Networks", UI_SCREEN_WIFI);

	lv_obj_t *area = ui_content(scr);

	state_label = lv_label_create(area);
	lv_obj_set_width(state_label, LV_PCT(60));

	lv_obj_t *again = lv_button_create(area);

	lv_obj_add_event_cb(again, on_again, LV_EVENT_CLICKED, NULL);
	lv_obj_t *text = lv_label_create(again);

	lv_label_set_text(text, LV_SYMBOL_REFRESH "  Scan again");

	list = ui_column(area);
	start_scan();
}

const struct ui_screen ui_screen_wifi_scan = {
	.create = create,
	.update = update,
};
