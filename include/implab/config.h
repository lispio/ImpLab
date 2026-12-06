/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Device settings kept in flash (Zephyr settings subsystem, ZMS in the partition "storage").
 *
 *   name   nexus name, written as node_name of the nexus's readings (rules: implab_node_name_is_valid,
 *          include/implab/record.h); default "Imp Nexus"
 *   wifi   Wi-Fi mode: off (no Wi-Fi connection and no attempts: no server, no SNTP, no local page over
 *          Wi-Fi; BLE is not affected), client (joins the network below) or own network (the nexus is
 *          an access point for the local page); default off. Stored as 0, 1, 2 (before: 0/1 = off/client).
 *   appsk  the password of the nexus's own network (made by lib/wifi), kept as the Wi-Fi password
 *   time zone: offset from UTC and daylight saving rule (lib/clock); default from Kconfig
 *          (CONFIG_IMPLAB_CLOCK_UTC_OFFSET, CONFIG_IMPLAB_CLOCK_DST); applied to the clock at load
 *   Wi-Fi network: name (SSID), security type and password of the one network the nexus connects to.
 *          The password is kept in flash as it is (it is needed to connect; the flash is not encrypted,
 *          doc/security.en.md) and is never shown, logged or put into events.
 *
 *   format the version of this layout (IMPLAB_CONFIG_FORMAT), written at the first start. It changes only
 *          when an older firmware would read the settings wrong; adding a setting it skips does not.
 *
 * A setting is written to flash only when its value changes. Every change is recorded as the event
 * setting_changed with the name of the setting only, never its value (doc/security.en.md). Settings
 * that are missing or damaged in flash take their default.
 *
 * All functions are thread-safe; implab_config_init() is called once at start, before the others.
 */

#ifndef IMPLAB_CONFIG_H_
#define IMPLAB_CONFIG_H_

#include <stdbool.h>
#include <stddef.h>

#include <implab/clock.h>
#include <implab/record.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Default nexus name. */
#define IMPLAB_CONFIG_DEFAULT_NAME "Imp Nexus"

/**
 * Load the settings from flash. Without usable flash the defaults are used and changes are kept in RAM
 * only until the next start.
 * @return 0, or a negative error code from the settings subsystem (the defaults are in use).
 */
int implab_config_init(void);

/** Version of the settings layout of this firmware (see "format" above). */
#define IMPLAB_CONFIG_FORMAT 1

/**
 * @return true if the settings were written by a firmware with a newer layout (after going back to an
 * older firmware). The nexus keeps working: unknown settings are skipped, the known ones are used.
 */
bool implab_config_format_newer(void);

/** Copy the nexus name into @p buf (NUL-terminated, cut to @p size - 1). */
void implab_config_name(char *buf, size_t size);

/**
 * Set the nexus name.
 * @return 0 (also when unchanged), -EINVAL for an invalid name, or a negative error code if it could not
 *         be written to flash (the new name is in use until the next start).
 */
int implab_config_set_name(const char *name);

/** @return true if Wi-Fi is switched on. */
bool implab_config_wifi(void);

/** Switch Wi-Fi on or off. @return as implab_config_set_name(). */
int implab_config_set_wifi(bool on);

enum implab_wifi_mode {
	IMPLAB_WIFI_MODE_OFF,    /**< no Wi-Fi */
	IMPLAB_WIFI_MODE_CLIENT, /**< joins the network of the settings */
	IMPLAB_WIFI_MODE_AP,     /**< own network: the nexus is an access point */
};

/** @return the Wi-Fi mode. implab_config_wifi() is true in every mode but off. */
enum implab_wifi_mode implab_config_wifi_mode(void);

/**
 * Set the Wi-Fi mode (implab_config_set_wifi(true) = client, but keeps the own network if it is on).
 * @return as implab_config_set_name(), -EINVAL for an unknown mode.
 */
int implab_config_set_wifi_mode(enum implab_wifi_mode mode);

/** The nexus's name for the network and the local page, "implab-" + 4 hex digits, and the end. */
#define IMPLAB_CONFIG_DEVICE_NAME_MAX 12

/**
 * The nexus's name for its own network, the local page's certificate and mDNS: "implab-" and the end of
 * the board id, e.g. "implab-1a2b" ("implab" without a board id). @p size: at least
 * IMPLAB_CONFIG_DEVICE_NAME_MAX.
 */
void implab_config_device_name(char *buf, size_t size);

/** Password length of the nexus's own network (letters and digits, made by lib/wifi). */
#define IMPLAB_WIFI_AP_PASSWORD_LEN 12

/** The password of the nexus's own network into @p buf (at least 64 bytes). @return false if none yet. */
bool implab_config_ap_password(char *buf, size_t size);

/**
 * Keep a new password for the nexus's own network (8 to 63 printable ASCII characters), never logged.
 * @return 0, -EINVAL, or a flash error code.
 */
int implab_config_set_ap_password(const char *password);

/** @return true if the local page (lib/web) is switched on; off by default. */
bool implab_config_web(void);

/** Switch the local page on or off. @return as implab_config_set_name(). */
int implab_config_set_web(bool on);

/** Set the time zone (and use it for the clock). @return 0, -EINVAL, or a flash error code. */
int implab_config_set_zone(int offset_min, enum implab_dst dst);

/** Longest network name (SSID) and password. */
#define IMPLAB_WIFI_SSID_MAX     32
#define IMPLAB_WIFI_PASSWORD_MIN 8
#define IMPLAB_WIFI_PASSWORD_MAX 63

/**
 * @return true if @p password fits the network: none for an open network (@p open), otherwise 8 to 63
 *         printable ASCII characters (WPA2/WPA3-Personal).
 */
bool implab_config_wifi_password_is_valid(const char *password, bool open);

/**
 * Set the Wi-Fi network. @p security is a Zephyr enum wifi_security_type (from a scan); @p password is
 * NULL or "" for an open network.
 * @return 0, -EINVAL (empty or too long name, password not valid), or a flash error code.
 */
int implab_config_set_wifi_network(const char *ssid, uint8_t security, const char *password);

/**
 * Forget the Wi-Fi network: its name, security and password are removed from RAM and flash (event
 * setting_changed setting=wifi_network, without the name). Call implab_wifi_apply() then to disconnect.
 * @return 0 (also when none was set), or a flash error code.
 */
int implab_config_forget_wifi_network(void);

/**
 * The Wi-Fi network. @p ssid gets the name (NUL-terminated, at least IMPLAB_WIFI_SSID_MAX + 1 bytes).
 * @return false if no network is set.
 */
bool implab_config_wifi_network(char *ssid, size_t size, uint8_t *security);

/** The Wi-Fi password, for lib/wifi only (at least IMPLAB_WIFI_PASSWORD_MAX + 1 bytes). */
void implab_config_wifi_password(char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_CONFIG_H_ */
