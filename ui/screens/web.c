/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Local page screen (protected by the PIN, as Wi-Fi): the on/off switch, where to find the page, the
 * session in use, and the fingerprint of the nexus's certificate to compare with the one the browser
 * shows.
 *
 *   Web page                                  On  >
 *   https://192.168.1.23/
 *   https://implab-1a2b.local/                 the name in the network (mDNS)
 *   In use from 192.168.1.40 for 3 min
 *   Certificate (SHA-256):
 *   AB:CD:EF:01:23:45:67:89:...   (2 lines of 16 pairs)
 *   [End session]        [New certificate]    the second: two taps
 *
 * Without a PIN the page is open to everyone in the network: switching it on then needs a second tap after
 * the warning, and the Warnings list keeps saying so. The first switch-on makes the certificate (lib/web),
 * which takes a moment.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/config.h>
#include <implab/pin.h>
#include <implab/web.h>
#include <implab/webcert.h>
#include <implab/websession.h>
#include <implab/wifi.h>

#include "../ui_internal.h"

#define FP_PAIRS_PER_LINE 16

#if defined(CONFIG_IMPLAB_WEB_PORT)
#define PORT CONFIG_IMPLAB_WEB_PORT
#else
#define PORT 443 /* no local page on this build */
#endif

enum ask {
	ASK_NONE,
	ASK_OPEN, /* switch on without a PIN */
	ASK_NEW,  /* a new certificate */
};

static lv_obj_t *switch_value;
static lv_obj_t *state_label;
static lv_obj_t *session_label;
static lv_obj_t *fp_label;
static lv_obj_t *ask_label;
static lv_obj_t *end_button;
static enum ask asked;

static void state_text(char *text, size_t size)
{
	struct implab_wifi_status st;

	if (!implab_config_web()) {
		snprintf(text, size, "Off");
		return;
	}
	if (!IS_ENABLED(CONFIG_IMPLAB_WEB)) {
		snprintf(text, size, "Not in this firmware");
		return;
	}
	if (!implab_web_running()) {
		snprintf(text, size, LV_SYMBOL_WARNING " Not started");
		return;
	}
	implab_wifi_status(&st);
	if (st.state != IMPLAB_WIFI_CONNECTED && st.state != IMPLAB_WIFI_AP) {
		snprintf(text, size, "On, waiting for Wi-Fi");
	} else {
		char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];
		char port[8] = "";

		implab_config_device_name(name, sizeof(name));
		if (PORT != 443) {
			snprintf(port, sizeof(port), ":%d", PORT);
		}
		/* The address, and the name for mDNS (implab-1a2b.local) */
		snprintf(text, size, "https://%s%s/\nhttps://%s.local%s/", st.address, port, name, port);
	}
}

/* Who uses the page now. */
static void session_text(char *text, size_t size, bool *active)
{
	char ip[IMPLAB_WEB_IP_TEXT] = "";
	uint32_t age_s = 0;
	uint32_t idle_s = 0;

	*active = implab_web_session(ip, &age_s, &idle_s);
	if (!implab_config_web()) {
		text[0] = '\0';
	} else if (!implab_pin_is_set()) {
		snprintf(text, size, LV_SYMBOL_WARNING " No PIN: open to everyone in the network");
	} else if (!*active) {
		snprintf(text, size, "Not in use");
	} else if (age_s < 60) {
		snprintf(text, size, "In use from %s for %u s", ip, (unsigned int)age_s);
	} else {
		snprintf(text, size, "In use from %s for %u min", ip, (unsigned int)(age_s / 60));
	}
}

/* The fingerprint in lines of 16 pairs, or why there is none. */
static void show_fingerprint(void)
{
	char fp[IMPLAB_WEBCERT_FINGERPRINT_TEXT];
	char text[IMPLAB_WEBCERT_FINGERPRINT_TEXT + 32];
	size_t n;

	implab_webcert_fingerprint_text(fp, sizeof(fp));
	if (fp[0] == '\0') {
		lv_label_set_text(fp_label, "No certificate yet: made when the page is switched on");
		return;
	}
	n = (size_t)snprintf(text, sizeof(text), "Certificate (SHA-256):");
	for (size_t i = 0; i < IMPLAB_WEBCERT_FINGERPRINT_LEN; i += FP_PAIRS_PER_LINE) {
		/* "AB:CD:...:GH" of this line, without the colon after its last pair */
		n += (size_t)snprintf(&text[n], sizeof(text) - n, "\n%.*s", FP_PAIRS_PER_LINE * 3 - 1, &fp[i * 3]);
	}
	lv_label_set_text(fp_label, text);
}

static void set_if_changed(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0) {
		lv_label_set_text(label, text);
	}
}

static void show(void)
{
	char text[96]; /* two addresses, see state_text() */
	bool active;

	set_if_changed(switch_value, implab_config_web() ? "On" : "Off");
	state_text(text, sizeof(text));
	set_if_changed(state_label, text);
	session_text(text, sizeof(text), &active);
	set_if_changed(session_label, text);
	lv_obj_set_state(end_button, LV_STATE_DISABLED, !active);
}

/* A question under the buttons; NULL hides it. */
static void ask(enum ask what, const char *text)
{
	asked = what;
	if (text != NULL) {
		lv_label_set_text(ask_label, text);
	}
	lv_obj_set_hidden(ask_label, text == NULL);
}

/* Shown at once, before work that keeps the screen still for a moment (making a certificate). */
static void say_now(const char *text)
{
	lv_label_set_text(state_label, text);
	lv_refr_now(NULL);
}

static void on_switch(lv_event_t *e)
{
	char fp[IMPLAB_WEBCERT_FINGERPRINT_TEXT];
	bool on = !implab_config_web();

	ARG_UNUSED(e);
	if (on && !implab_pin_is_set() && asked != ASK_OPEN) {
		ask(ASK_OPEN, LV_SYMBOL_WARNING " No PIN: anyone in this network could open the page and download the "
						"card's files. Tap again to switch it on, or set a PIN first.");
		return;
	}
	ask(ASK_NONE, NULL);
	implab_webcert_fingerprint_text(fp, sizeof(fp));
	if (on && fp[0] == '\0' && IS_ENABLED(CONFIG_IMPLAB_WEB)) {
		say_now("Making the certificate..."); /* about 0.4 s on the XIAO ESP32-C6 */
	}
	implab_web_set(on);
	show();
	show_fingerprint();
}

static void on_end(lv_event_t *e)
{
	ARG_UNUSED(e);
	implab_web_end_session();
	show();
}

static void on_new(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (asked != ASK_NEW) {
		ask(ASK_NEW, "Tap again for a new certificate: the browser warns again, with the new fingerprint");
		return;
	}
	ask(ASK_NONE, NULL);
	say_now("Making the certificate...");
	implab_web_renew();
	show();
	show_fingerprint();
}

static void create(lv_obj_t *scr)
{
	asked = ASK_NONE;
	ui_status_bar(scr, "Web page", UI_SCREEN_SETTINGS_NETWORK);

	lv_obj_t *area = ui_content(scr);

	switch_value = ui_action_row(area, LV_SYMBOL_UPLOAD "  Web page", on_switch, NULL);
	state_label = lv_label_create(area);
	lv_obj_set_width(state_label, LV_PCT(100));
	lv_label_set_text(state_label, "");
	session_label = lv_label_create(area);
	lv_obj_set_width(session_label, LV_PCT(100));
	lv_label_set_text(session_label, "");
	fp_label = lv_label_create(area);
	lv_obj_set_width(fp_label, LV_PCT(100));
	lv_label_set_long_mode(fp_label, LV_LABEL_LONG_MODE_WRAP);
	ask_label = lv_label_create(area);
	lv_obj_set_width(ask_label, LV_PCT(100));
	lv_label_set_long_mode(ask_label, LV_LABEL_LONG_MODE_WRAP);
	lv_label_set_text(ask_label, "");
	lv_obj_set_hidden(ask_label, true);

	lv_obj_t *buttons = ui_row(area);

	end_button = ui_button(buttons, LV_SYMBOL_CLOSE "  End session", LV_PCT(48), UI_TOUCH_MIN, on_end, NULL);
	ui_button(buttons, LV_SYMBOL_REFRESH "  New certificate", LV_PCT(48), UI_TOUCH_MIN, on_new, NULL);
	show();
	show_fingerprint();
}

const struct ui_screen ui_screen_web = {
	.create = create,
	.update = show,
};
