/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Device settings in flash (include/implab/config.h): defaults on empty flash, values written to flash,
 * invalid names rejected, nothing written when a value does not change, damaged stored values ignored,
 * events without the values, the version of the settings layout.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include <implab/config.h>
#include <implab/events.h>

/* Read a stored value straight from flash. */
struct stored {
	char value[32];
	ssize_t len;
};

static int read_stored(const char *key, size_t len, settings_read_cb read, void *arg, void *param)
{
	struct stored *s = param;

	ARG_UNUSED(key);
	s->len = len < sizeof(s->value) ? read(arg, s->value, len) : -1;
	return 0;
}

static struct stored stored(const char *key)
{
	struct stored s = {.len = -1};

	settings_load_subtree_direct(key, read_stored, &s);
	return s;
}

/* Take the waiting events; return how many setting_changed events there were, last detail in @p detail. */
static int setting_events(char *detail, size_t size)
{
	struct implab_event_rec ev;
	int n = 0;

	while (implab_events_peek(&ev)) {
		if (ev.code == IMPLAB_EVENT_SETTING_CHANGED) {
			n++;
			strncpy(detail, ev.detail, size - 1);
			detail[size - 1] = '\0';
		}
		implab_events_commit();
	}
	return n;
}

/*
 * Empty flash, as on a new device (the simulated flash may keep data between runs). Only once, before
 * the settings are first loaded: erasing it under a mounted ZMS breaks ZMS's view of it.
 */
void test_config_start(void)
{
	static bool started;
	const struct flash_area *fa;

	if (started) {
		return;
	}
	zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &fa));
	zassert_ok(flash_area_erase(fa, 0, fa->fa_size));
	flash_area_close(fa);
	zassert_ok(implab_config_init());
	started = true;
}

static void *setup(void)
{
	test_config_start();
	return NULL;
}

ZTEST(implab_config, test_1_defaults_on_empty_flash)
{
	char name[IMPLAB_NODE_NAME_MAX + 1];

	/* The PIN suite may run first; it changes no setting of this suite. */

	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, IMPLAB_CONFIG_DEFAULT_NAME);
	zassert_false(implab_config_wifi(), "Wi-Fi off by default");
	zassert_false(implab_config_web(), "the local page off by default");
	zassert_equal(stored("implab/name").len, -1, "nothing written yet");
}

ZTEST(implab_config, test_2_changes_are_written_to_flash)
{
	char name[IMPLAB_NODE_NAME_MAX + 1];
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	setting_events(detail, sizeof(detail));
	zassert_ok(implab_config_set_name("Fermentor 1"));
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Fermentor 1");

	struct stored s = stored("implab/name");

	zassert_equal(s.len, 11);
	zassert_mem_equal(s.value, "Fermentor 1", 11);

	zassert_ok(implab_config_set_wifi(true));
	zassert_true(implab_config_wifi());
	s = stored("implab/wifi");
	zassert_equal(s.len, 1);
	zassert_equal(s.value[0], 1);

	/* The events name the setting, never its value. */
	zassert_equal(setting_events(detail, sizeof(detail)), 2);
	zassert_str_equal(detail, "setting=wifi");

	zassert_ok(implab_config_set_wifi(false));
	zassert_false(implab_config_wifi());
	zassert_equal(stored("implab/wifi").value[0], 0);

	/* Forgetting the network: gone from RAM and flash, the event without its name. */
	char net[IMPLAB_WIFI_SSID_MAX + 1];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];

	zassert_ok(implab_config_set_wifi_network("Home net", 3, "correct horse"));
	zassert_true(implab_config_wifi_network(net, sizeof(net), NULL));
	setting_events(detail, sizeof(detail));
	zassert_ok(implab_config_forget_wifi_network());
	zassert_false(implab_config_wifi_network(net, sizeof(net), NULL));
	implab_config_wifi_password(pw, sizeof(pw));
	zassert_str_equal(pw, "");
	zassert_equal(stored("implab/ssid").len, -1);
	zassert_equal(stored("implab/psk").len, -1);
	zassert_equal(setting_events(detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "setting=wifi_network", "never the name");
	zassert_ok(implab_config_forget_wifi_network(), "none to forget: fine");
	zassert_equal(setting_events(detail, sizeof(detail)), 0);

	zassert_ok(implab_config_set_web(true));
	zassert_true(implab_config_web());
	s = stored("implab/webpage");
	zassert_equal(s.len, 1);
	zassert_equal(s.value[0], 1);
	zassert_equal(setting_events(detail, sizeof(detail)), 1, "webpage on");
	zassert_str_equal(detail, "setting=webpage");
	zassert_ok(implab_config_set_web(false));
	zassert_false(implab_config_web());
}

ZTEST(implab_config, test_3_invalid_names_rejected)
{
	static const char *const bad[] = {"", "-x", "a,b", "Fermentor\n", "123456789012345678901", "Ferment\xc3\xb3r"};
	char name[IMPLAB_NODE_NAME_MAX + 1];

	zassert_ok(implab_config_set_name("Lab"));
	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		zassert_equal(implab_config_set_name(bad[i]), -EINVAL, "\"%s\" accepted", bad[i]);
	}
	zassert_equal(implab_config_set_name(NULL), -EINVAL);
	zassert_ok(implab_config_set_name("12345678901234567890"), "20 characters are allowed");
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "12345678901234567890");
}

ZTEST(implab_config, test_4_nothing_written_when_unchanged)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	zassert_ok(implab_config_set_name("Lab"));
	zassert_ok(implab_config_set_wifi(false));
	setting_events(detail, sizeof(detail));

	zassert_ok(implab_config_set_name("Lab"));
	zassert_ok(implab_config_set_wifi(false));
	zassert_equal(setting_events(detail, sizeof(detail)), 0, "no change, no write");
}

ZTEST(implab_config, test_5_damaged_stored_values_ignored)
{
	char name[IMPLAB_NODE_NAME_MAX + 1];
	uint8_t wifi = 7;

	zassert_ok(implab_config_set_name("Lab"));
	zassert_ok(implab_config_set_wifi(true));
	zassert_ok(settings_save_one("implab/name", "bad,name", 8));
	zassert_ok(settings_save_one("implab/wifi", &wifi, 1));

	/* As at the next start: the stored values are read again and rejected. */
	zassert_ok(implab_config_init());
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Lab", "invalid stored name not used");
	zassert_true(implab_config_wifi(), "invalid stored Wi-Fi value not used");
}

ZTEST(implab_config, test_6_short_buffer)
{
	char name[4];

	zassert_ok(implab_config_set_name("Fermentor 1"));
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Fer");
}

ZTEST(implab_config, test_7_wifi_mode_and_own_network)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];

	/* The mode: off, client, own network; stored as 0, 1, 2 under "wifi" (0/1 as before). */
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_AP));
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_AP);
	zassert_true(implab_config_wifi(), "on in every mode but off");
	zassert_equal(stored("implab/wifi").value[0], 2);
	zassert_ok(implab_config_set_wifi(true));
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_AP, "switching on keeps the own network");
	zassert_ok(implab_config_set_wifi(false));
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_OFF);
	zassert_ok(implab_config_set_wifi(true));
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_CLIENT);
	zassert_equal(stored("implab/wifi").value[0], 1);
	zassert_equal(implab_config_set_wifi_mode((enum implab_wifi_mode)3), -EINVAL);
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));

	/* The own network's password: kept, the event without it. */
	setting_events(detail, sizeof(detail));
	zassert_false(implab_config_ap_password(pw, sizeof(pw)), "none yet");
	zassert_equal(implab_config_set_ap_password("short"), -EINVAL);
	zassert_ok(implab_config_set_ap_password("Ab3dEf7hJk9m"));
	zassert_true(implab_config_ap_password(pw, sizeof(pw)));
	zassert_str_equal(pw, "Ab3dEf7hJk9m");
	zassert_equal(stored("implab/appsk").len, 12);
	zassert_equal(setting_events(detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "setting=ap_password", "never the password");

	/* The name for the network and the local page: "implab-" and 4 hex digits of the board id. */
	implab_config_device_name(name, sizeof(name));
	zassert_equal(strncmp(name, "implab", 6), 0, "%s", name);
	zassert_true(strlen(name) == 6 || strlen(name) == 11, "%s", name);
}

/*
 * The version of the settings layout: written at the first start; settings of a newer firmware (back on an
 * older one) give a warning and an event, are not overwritten, and the known ones are still used.
 */
ZTEST(implab_config, test_8_settings_format)
{
	uint8_t newer = IMPLAB_CONFIG_FORMAT + 1;
	uint8_t current = IMPLAB_CONFIG_FORMAT;
	struct stored s = stored("implab/format");
	struct implab_event_rec ev;
	char expected[16];
	char name[IMPLAB_NODE_NAME_MAX + 1];
	int found = 0;

	zassert_equal(s.len, 1, "written at the first start");
	zassert_equal((uint8_t)s.value[0], IMPLAB_CONFIG_FORMAT);
	zassert_false(implab_config_format_newer());

	zassert_ok(implab_config_set_name("Lab"));
	zassert_ok(settings_save_one("implab/format", &newer, sizeof(newer)));
	while (implab_events_peek(&ev)) {
		implab_events_commit();
	}
	zassert_ok(implab_config_init()); /* as at the next start */
	zassert_true(implab_config_format_newer());
	snprintf(expected, sizeof(expected), "format=%u", newer);
	while (implab_events_peek(&ev)) {
		if (ev.code == IMPLAB_EVENT_SETTINGS_NEWER) {
			found++;
			zassert_str_equal(ev.detail, expected);
		}
		implab_events_commit();
	}
	zassert_equal(found, 1, "one event at start");
	s = stored("implab/format");
	zassert_equal((uint8_t)s.value[0], newer, "not overwritten");
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Lab", "the known settings still used");

	/* Back to this layout: no warning. */
	zassert_ok(settings_save_one("implab/format", &current, sizeof(current)));
	zassert_ok(implab_config_init());
	zassert_false(implab_config_format_newer());
}

ZTEST_SUITE(implab_config, NULL, setup, NULL, NULL, NULL);
