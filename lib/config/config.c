/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Device settings in flash (see include/implab/config.h). Keys: "implab/format" (uint8_t), "implab/name",
 * "implab/wifi", the Wi-Fi network "implab/ssid", "implab/wsec" (uint8_t), "implab/psk", the time zone
 * "implab/tzoff" (int16_t minutes), "implab/tzdst" (uint8_t), the local page "implab/webpage" (uint8_t; its
 * key and certificate are under "implab/web/", lib/web).
 */

/* strnlen() */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <string.h>

#include <stdio.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>

LOG_MODULE_REGISTER(implab_config, LOG_LEVEL_INF);

static char name[IMPLAB_NODE_NAME_MAX + 1] = IMPLAB_CONFIG_DEFAULT_NAME;
static uint8_t wifi_mode; /* enum implab_wifi_mode */
static char ap_psk[IMPLAB_WIFI_PASSWORD_MAX + 1];
static bool web;
static char ssid[IMPLAB_WIFI_SSID_MAX + 1];
static uint8_t wifi_security;
static char psk[IMPLAB_WIFI_PASSWORD_MAX + 1];
static bool saved_ok; /* the settings subsystem started; otherwise changes stay in RAM */
static uint8_t format; /* the stored layout version, 0 = none yet */
static K_MUTEX_DEFINE(lock);

/* Called by settings_load() for every stored "implab/..." key. A bad value keeps the default. */
static int on_load(const char *key, size_t len, settings_read_cb read, void *arg)
{
	const char *next;

	if (settings_name_steq(key, "format", &next) && next == NULL) {
		uint8_t value;

		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len && value != 0) {
			format = value;
		} else {
			LOG_WRN("stored settings format not valid, ignored");
		}
		return 0;
	}
	if (settings_name_steq(key, "name", &next) && next == NULL) {
		char value[IMPLAB_NODE_NAME_MAX + 1] = {0};

		if (len < sizeof(value) && read(arg, value, len) == (ssize_t)len && implab_node_name_is_valid(value)) {
			strcpy(name, value);
		} else {
			LOG_WRN("stored setting name not valid, ignored");
		}
		return 0;
	}
	if (settings_name_steq(key, "tzoff", &next) && next == NULL) {
		int16_t value;
		int offset;
		enum implab_dst dst;

		implab_clock_zone(&offset, &dst);
		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len &&
		    implab_clock_offset_is_valid(value)) {
			implab_clock_set_zone(value, dst);
		}
		return 0;
	}
	if (settings_name_steq(key, "tzdst", &next) && next == NULL) {
		uint8_t value;
		int offset;
		enum implab_dst dst;

		implab_clock_zone(&offset, &dst);
		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len && value <= IMPLAB_DST_US) {
			implab_clock_set_zone(offset, (enum implab_dst)value);
		}
		return 0;
	}
	if (settings_name_steq(key, "ssid", &next) && next == NULL) {
		char value[IMPLAB_WIFI_SSID_MAX + 1] = {0};

		if (len > 0 && len < sizeof(value) && read(arg, value, len) == (ssize_t)len &&
		    strlen(value) == len) {
			strcpy(ssid, value);
		}
		return 0;
	}
	if (settings_name_steq(key, "wsec", &next) && next == NULL) {
		if (len != sizeof(wifi_security) || read(arg, &wifi_security, len) != (ssize_t)len) {
			wifi_security = 0;
		}
		return 0;
	}
	if (settings_name_steq(key, "psk", &next) && next == NULL) {
		char value[IMPLAB_WIFI_PASSWORD_MAX + 1] = {0};

		if (len < sizeof(value) && read(arg, value, len) == (ssize_t)len) {
			strcpy(psk, value);
		}
		memset(value, 0, sizeof(value));
		return 0;
	}
	if (settings_name_steq(key, "wifi", &next) && next == NULL) {
		uint8_t value;

		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len && value <= IMPLAB_WIFI_MODE_AP) {
			wifi_mode = value;
		} else {
			LOG_WRN("stored setting wifi not valid, ignored");
		}
		return 0;
	}
	if (settings_name_steq(key, "appsk", &next) && next == NULL) {
		char value[sizeof(ap_psk)] = {0};

		if (len < sizeof(value) && read(arg, value, len) == (ssize_t)len &&
		    implab_config_wifi_password_is_valid(value, false)) {
			strcpy(ap_psk, value);
		} else {
			LOG_WRN("stored own network password not valid, ignored");
		}
		memset(value, 0, sizeof(value));
		return 0;
	}
	if (settings_name_steq(key, "webpage", &next) && next == NULL) {
		uint8_t value;

		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len && value <= 1) {
			web = value != 0;
		} else {
			LOG_WRN("stored setting webpage not valid, ignored");
		}
		return 0;
	}
	/*
	 * A key no module of this firmware knows: of an add-on not in this build (e.g. the local page's key and
	 * certificate, "implab/web/..."), or of a newer firmware. Kept in flash as it is (the add-on finds it
	 * again) and passed over quietly: an error here only filled the log at every start.
	 */
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(implab, "implab", NULL, on_load, NULL, NULL);

int implab_config_init(void)
{
	int64_t start = k_uptime_get();
	int err = settings_subsys_init();

	format = 0;
	if (err == 0) {
		/*
		 * All the settings in one walk of ZMS (any load walks all the keys), then every module's commit: the
		 * security log ends its load there (lib/seclog). If Bluetooth ever keeps settings (CONFIG_BT_SETTINGS,
		 * e.g. bonded phones), this must come after bt_enable().
		 */
		err = settings_load();
	}
	if (err != 0) {
		LOG_ERR("settings not available (%d), defaults in use", err);
		return err;
	}
	saved_ok = true;
	if (format == 0) {
		/* A new device, or settings from before the version: they have this layout. */
		uint8_t value = IMPLAB_CONFIG_FORMAT;

		if (settings_save_one("implab/format", &value, sizeof(value)) == 0) {
			format = value;
		}
	} else if (format > IMPLAB_CONFIG_FORMAT) {
		LOG_WRN("settings from a newer firmware (format %u, this one %u)", format, IMPLAB_CONFIG_FORMAT);
		implab_event_code(IMPLAB_EVENT_SETTINGS_NEWER, IMPLAB_ERROR_SETTINGS_NEWER, "format=%u", format);
	}
	/* An older format would be brought to this one here (none yet: this is the first). */
	/* Never the network name or password in the log. */
	LOG_INF("settings loaded in %u ms: name \"%s\", Wi-Fi %s, network %s", (unsigned int)(k_uptime_get() - start),
		name,
		wifi_mode == IMPLAB_WIFI_MODE_OFF ? "off" : wifi_mode == IMPLAB_WIFI_MODE_CLIENT ? "client" : "own network",
		ssid[0] != '\0' ? "set" : "not set");
	return 0;
}

bool implab_config_format_newer(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool newer = format > IMPLAB_CONFIG_FORMAT;

	k_mutex_unlock(&lock);
	return newer;
}

/* Write one setting; the caller holds the lock and has already changed the RAM value. */
static int save(const char *key, const void *value, size_t len)
{
	char full[16] = "implab/";
	int err;

	strcat(full, key);
	implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=%s", key);
	if (!saved_ok) {
		return -ENODEV;
	}
	err = settings_save_one(full, value, len);
	if (err != 0) {
		LOG_ERR("setting %s not saved (%d)", key, err);
	}
	return err;
}

void implab_config_name(char *buf, size_t size)
{
	if (size == 0) {
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	strncpy(buf, name, size - 1);
	buf[size - 1] = '\0';
	k_mutex_unlock(&lock);
}

int implab_config_set_name(const char *new_name)
{
	int err = 0;

	if (!implab_node_name_is_valid(new_name)) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	if (strcmp(name, new_name) != 0) {
		strcpy(name, new_name);
		err = save("name", name, strlen(name));
	}
	k_mutex_unlock(&lock);
	return err;
}

bool implab_config_wifi(void)
{
	return implab_config_wifi_mode() != IMPLAB_WIFI_MODE_OFF;
}

enum implab_wifi_mode implab_config_wifi_mode(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	enum implab_wifi_mode mode = (enum implab_wifi_mode)wifi_mode;

	k_mutex_unlock(&lock);
	return mode;
}

int implab_config_set_wifi_mode(enum implab_wifi_mode mode)
{
	int err = 0;

	if ((unsigned int)mode > IMPLAB_WIFI_MODE_AP) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	if (wifi_mode != mode) {
		uint8_t value = (uint8_t)mode;

		wifi_mode = value;
		err = save("wifi", &value, sizeof(value));
	}
	k_mutex_unlock(&lock);
	return err;
}

void implab_config_device_name(char *buf, size_t size)
{
	uint8_t id[16];
	ssize_t n = hwinfo_get_device_id(id, sizeof(id));

	if (n >= 2) {
		snprintf(buf, size, "implab-%02x%02x", id[n - 2], id[n - 1]);
	} else {
		snprintf(buf, size, "implab");
	}
}

bool implab_config_ap_password(char *buf, size_t size)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool have = ap_psk[0] != '\0';

	snprintf(buf, size, "%s", ap_psk);
	k_mutex_unlock(&lock);
	return have;
}

int implab_config_set_ap_password(const char *password)
{
	int err = 0;

	if (!implab_config_wifi_password_is_valid(password, false)) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	strcpy(ap_psk, password);
	implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=ap_password");
	if (saved_ok) {
		err = settings_save_one("implab/appsk", ap_psk, strlen(ap_psk));
		if (err != 0) {
			LOG_ERR("own network password not saved (%d)", err);
		}
	} else {
		err = -ENODEV;
	}
	k_mutex_unlock(&lock);
	return err;
}

int implab_config_set_wifi(bool on)
{
	enum implab_wifi_mode mode = implab_config_wifi_mode();

	if (on && mode != IMPLAB_WIFI_MODE_OFF) {
		return 0; /* on already: client or own network */
	}
	return implab_config_set_wifi_mode(on ? IMPLAB_WIFI_MODE_CLIENT : IMPLAB_WIFI_MODE_OFF);
}

bool implab_config_web(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool on = web;

	k_mutex_unlock(&lock);
	return on;
}

int implab_config_set_web(bool on)
{
	int err = 0;

	k_mutex_lock(&lock, K_FOREVER);
	if (web != on) {
		uint8_t value = on ? 1 : 0;

		web = on;
		err = save("webpage", &value, sizeof(value));
	}
	k_mutex_unlock(&lock);
	return err;
}

bool implab_config_wifi_password_is_valid(const char *password, bool open)
{
	size_t len = 0;

	if (open) {
		return password == NULL || password[0] == '\0';
	}
	if (password == NULL) {
		return false;
	}
	for (; password[len] != '\0'; len++) {
		if (len == IMPLAB_WIFI_PASSWORD_MAX || password[len] < ' ' || password[len] > '~') {
			return false;
		}
	}
	return len >= IMPLAB_WIFI_PASSWORD_MIN;
}

int implab_config_set_wifi_network(const char *new_ssid, uint8_t security, const char *password)
{
	size_t len = new_ssid != NULL ? strnlen(new_ssid, IMPLAB_WIFI_SSID_MAX + 1) : 0;
	bool open = security == 0; /* WIFI_SECURITY_TYPE_NONE */
	int err = 0;

	if (len == 0 || len > IMPLAB_WIFI_SSID_MAX || !implab_config_wifi_password_is_valid(password, open)) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	strcpy(ssid, new_ssid);
	wifi_security = security;
	strcpy(psk, open ? "" : password);
	implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=wifi_network");
	if (saved_ok) {
		err = settings_save_one("implab/ssid", ssid, strlen(ssid));
		if (err == 0) {
			err = settings_save_one("implab/wsec", &wifi_security, sizeof(wifi_security));
		}
		if (err == 0) {
			err = settings_save_one("implab/psk", psk, strlen(psk));
		}
		if (err != 0) {
			LOG_ERR("Wi-Fi network not saved (%d)", err);
		}
	} else {
		err = -ENODEV;
	}
	k_mutex_unlock(&lock);
	return err;
}

int implab_config_forget_wifi_network(void)
{
	int err = 0;

	k_mutex_lock(&lock, K_FOREVER);
	if (ssid[0] == '\0') {
		k_mutex_unlock(&lock);
		return 0; /* none to forget */
	}
	memset(ssid, 0, sizeof(ssid));
	memset(psk, 0, sizeof(psk));
	wifi_security = 0;
	implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=wifi_network");
	if (saved_ok) {
		/* -ENOENT: not in flash (e.g. set before a failed save): nothing to delete. */
		static const char *const keys[] = {"implab/ssid", "implab/wsec", "implab/psk"};

		for (size_t i = 0; i < ARRAY_SIZE(keys); i++) {
			int e = settings_delete(keys[i]);

			if (e != 0 && e != -ENOENT && err == 0) {
				err = e;
			}
		}
		if (err != 0) {
			LOG_ERR("Wi-Fi network not removed from flash (%d)", err);
		}
	}
	k_mutex_unlock(&lock);
	return err;
}

bool implab_config_wifi_network(char *buf, size_t size, uint8_t *security)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool set = ssid[0] != '\0';

	if (size > 0) {
		strncpy(buf, ssid, size - 1);
		buf[size - 1] = '\0';
	}
	if (security != NULL) {
		*security = wifi_security;
	}
	k_mutex_unlock(&lock);
	return set;
}

void implab_config_wifi_password(char *buf, size_t size)
{
	if (size == 0) {
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	strncpy(buf, psk, size - 1);
	buf[size - 1] = '\0';
	k_mutex_unlock(&lock);
}

int implab_config_set_zone(int offset_min, enum implab_dst dst)
{
	int16_t off = (int16_t)offset_min;
	uint8_t rule = (uint8_t)dst;
	int old_offset;
	enum implab_dst old_dst;
	int err;

	implab_clock_zone(&old_offset, &old_dst);
	if (offset_min == old_offset && dst == old_dst) {
		return 0;
	}
	err = implab_clock_set_zone(offset_min, dst);
	if (err != 0) {
		return err;
	}
	k_mutex_lock(&lock, K_FOREVER);
	implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=time_zone");
	if (!saved_ok) {
		err = -ENODEV;
	} else {
		err = settings_save_one("implab/tzoff", &off, sizeof(off));
		if (err == 0) {
			err = settings_save_one("implab/tzdst", &rule, sizeof(rule));
		}
		if (err != 0) {
			LOG_ERR("time zone not saved (%d)", err);
		}
	}
	k_mutex_unlock(&lock);
	return err;
}
