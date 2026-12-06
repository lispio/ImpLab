/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Wi-Fi screen (protected by the PIN): the mode, then what belongs to it.
 *
 *   [ Off | Client | Own network ]
 *   Client:       Network  Home net  >        chosen from a scan (UI_SCREEN_WIFI_SCAN), so Wi-Fi on
 *                 Connected, 192.168.1.23
 *                 [Forget network]            two taps: removes the network and its password
 *   Own network:  Network  implab-1a2b
 *                 Password Ab3dEf7hJk9m       for the devices that join (the screen is behind the PIN)
 *                 Own network, 192.168.4.1, 1 joined
 *                 [New password]              two taps: the devices joined have to join again
 *
 * Off = no connection, no attempts and no scans. Switching to the own network asks first (a second tap):
 * Imp Nexus leaves the network it is joined to. The own network is an add-on (CONFIG_IMPLAB_UI_WIFI_AP):
 * without it the buttons are [ Off | Client ], and the mode kept from a firmware with it shows as Off.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/config.h>
#include <implab/wifi.h>

#include "../ui_internal.h"

enum ask {
	ASK_NONE,
	ASK_FORGET,   /* "Forget network" tapped once */
	ASK_OWN,      /* "Own network" chosen once */
	ASK_PASSWORD, /* "New password" tapped once */
};

#if defined(CONFIG_IMPLAB_UI_WIFI_AP)
static const char *const modes[] = {"Off", "Client", "Own network", ""};
#define LAST_MODE IMPLAB_WIFI_MODE_AP
#else
static const char *const modes[] = {"Off", "Client", ""};
#define LAST_MODE IMPLAB_WIFI_MODE_CLIENT
#endif

static lv_obj_t *mode_matrix;
static lv_obj_t *network_row;
static lv_obj_t *network_value;
static lv_obj_t *ap_label;
static lv_obj_t *state_label;
static lv_obj_t *forget_button;
static lv_obj_t *password_button;
static enum ask asked;

void ui_wifi_state_text(char *text, size_t size)
{
	struct implab_wifi_status st;

	implab_wifi_status(&st);
	switch (st.state) {
	case IMPLAB_WIFI_OFF:
		snprintf(text, size, "Off");
		break;
	case IMPLAB_WIFI_NO_NETWORK:
		snprintf(text, size, "No network chosen");
		break;
	case IMPLAB_WIFI_CONNECTING:
		snprintf(text, size, "Connecting...");
		break;
	case IMPLAB_WIFI_CONNECTED:
		snprintf(text, size, "Connected, %s", st.address);
		break;
	case IMPLAB_WIFI_AP:
		snprintf(text, size, "Own network, %s, %u joined", st.address, (unsigned int)st.clients);
		break;
	default:
		snprintf(text, size, LV_SYMBOL_WARNING " %s", implab_wifi_problem_text(st.problem));
		break;
	}
}

static void set_if_changed(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0) {
		lv_label_set_text(label, text);
	}
}

/* A question in the state line until the next tap. */
static void ask(enum ask what, const char *text)
{
	asked = what;
	lv_label_set_text(state_label, text);
}

/* The mode as the buttons show it: the own network only in a firmware with it (the nexus is off otherwise). */
static enum implab_wifi_mode shown_mode(void)
{
	enum implab_wifi_mode mode = implab_config_wifi_mode();

	return mode > LAST_MODE ? IMPLAB_WIFI_MODE_OFF : mode;
}

static void show(void)
{
	enum implab_wifi_mode mode = shown_mode();
	bool own = mode == IMPLAB_WIFI_MODE_AP;
	char ssid[IMPLAB_WIFI_SSID_MAX + 1];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];
	char text[IMPLAB_WIFI_SSID_MAX + IMPLAB_WIFI_PASSWORD_MAX + 32];
	bool have = implab_config_wifi_network(ssid, sizeof(ssid), NULL);

	/* Only when it differs: setting it redraws the buttons. */
	if (!lv_buttonmatrix_has_button_ctrl(mode_matrix, mode, LV_BUTTONMATRIX_CTRL_CHECKED)) {
		lv_buttonmatrix_set_button_ctrl(mode_matrix, mode, LV_BUTTONMATRIX_CTRL_CHECKED);
	}
	lv_obj_set_hidden(network_row, own);
	lv_obj_set_hidden(forget_button, own);
	lv_obj_set_hidden(ap_label, !own);
	lv_obj_set_hidden(password_button, !own);

	snprintf(text, sizeof(text), "%s  " LV_SYMBOL_RIGHT, have ? ssid : "not set");
	set_if_changed(network_value, text);
	lv_obj_set_state(forget_button, LV_STATE_DISABLED, !have);

	if (own) {
		implab_config_device_name(name, sizeof(name));
		if (implab_config_ap_password(pw, sizeof(pw))) {
			snprintf(text, sizeof(text), "Network   %s\nPassword  %s", name, pw);
		} else {
			snprintf(text, sizeof(text), "Network   %s\nPassword  made when it starts", name);
		}
		memset(pw, 0, sizeof(pw));
		set_if_changed(ap_label, text);
	}
	if (asked == ASK_NONE) {
		ui_wifi_state_text(text, sizeof(text));
		set_if_changed(state_label, text);
	}
}

static void set_mode(enum implab_wifi_mode mode)
{
	asked = ASK_NONE;
	ui_saved(implab_config_set_wifi_mode(mode));
	implab_wifi_apply();
	show();
}

static void on_mode(lv_event_t *e)
{
	uint32_t i = lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e));
	enum implab_wifi_mode now = shown_mode();

	if (i > LAST_MODE || i == (uint32_t)now) {
		show();
		return;
	}
	if (i == IMPLAB_WIFI_MODE_AP && asked != ASK_OWN) {
		/* Asked first: still the old mode on the buttons until the second tap. */
		lv_buttonmatrix_set_button_ctrl(mode_matrix, now, LV_BUTTONMATRIX_CTRL_CHECKED);
		ask(ASK_OWN, "Tap Own network again: Imp Nexus leaves the network it is joined to and starts its own");
		return;
	}
	set_mode((enum implab_wifi_mode)i);
}

static void on_forget(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (asked != ASK_FORGET) {
		ask(ASK_FORGET, "Tap again to forget the network and its password");
		return;
	}
	asked = ASK_NONE;
	ui_saved(implab_config_forget_wifi_network()); /* not saved: the password may stay in the flash */
	implab_wifi_apply(); /* disconnects: no network to connect to */
	show();
}

static void on_password(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (asked != ASK_PASSWORD) {
		ask(ASK_PASSWORD, "Tap again for a new password: the devices joined have to join again with it");
		return;
	}
	asked = ASK_NONE;
	implab_wifi_ap_new_password();
	show();
}

static void on_network(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (implab_config_wifi_mode() == IMPLAB_WIFI_MODE_CLIENT) {
		ui_show_later(UI_SCREEN_WIFI_SCAN);
	} else {
		ask(ASK_NONE, LV_SYMBOL_WARNING " Choose Client to choose a network");
	}
}

static void create(lv_obj_t *scr)
{
	asked = ASK_NONE;
	ui_status_bar(scr, "Wi-Fi", UI_SCREEN_SETTINGS_NETWORK);

	lv_obj_t *area = ui_content(scr);

	mode_matrix = lv_buttonmatrix_create(area);
	lv_buttonmatrix_set_map(mode_matrix, modes);
	lv_buttonmatrix_set_button_ctrl_all(mode_matrix, LV_BUTTONMATRIX_CTRL_CHECKABLE);
	lv_buttonmatrix_set_one_checked(mode_matrix, true);
	lv_buttonmatrix_set_button_ctrl(mode_matrix, shown_mode(), LV_BUTTONMATRIX_CTRL_CHECKED);
	lv_obj_set_size(mode_matrix, LV_PCT(100), UI_TOUCH_MIN);
	lv_obj_add_event_cb(mode_matrix, on_mode, LV_EVENT_VALUE_CHANGED, NULL);

	network_value = ui_action_row(area, LV_SYMBOL_LIST "  Network", on_network, NULL);
	network_row = lv_obj_get_parent(network_value);
	ap_label = lv_label_create(area);
	lv_obj_set_width(ap_label, LV_PCT(100));
	lv_label_set_text(ap_label, "");
	state_label = lv_label_create(area);
	lv_obj_set_width(state_label, LV_PCT(100));
	lv_label_set_long_mode(state_label, LV_LABEL_LONG_WRAP);
	lv_label_set_text(state_label, "");
	forget_button = ui_button(area, LV_SYMBOL_TRASH "  Forget network", LV_PCT(100), UI_TOUCH_MIN, on_forget, NULL);
	password_button = ui_button(area, LV_SYMBOL_REFRESH "  New password", LV_PCT(100), UI_TOUCH_MIN, on_password,
				    NULL);
	show();
}

const struct ui_screen ui_screen_wifi = {
	.create = create,
	.update = show,
};
