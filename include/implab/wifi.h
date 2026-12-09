/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Wi-Fi connection of the nexus (doc/devices.en.md): one network from the settings (lib/config), IPv4
 * address from DHCP, retries after a failure or a lost connection.
 *
 * Own network (mode IMPLAB_WIFI_MODE_AP, CONFIG_IMPLAB_WIFI_AP): the nexus is a WPA2 access point named
 * like the nexus (implab-1a2b, implab_config_device_name()), with a random password (made the first time,
 * kept in the settings), at IMPLAB_WIFI_AP_ADDRESS with a DHCP server. No time server then. Events
 * wifi_ap_started, wifi_ap_joined / wifi_ap_left with the number of devices (never their MAC).
 *
 * Wi-Fi off (setting "wifi"): no connection, no attempts and no scans, so nothing is sent over Wi-Fi.
 * The Wi-Fi driver itself stays initialised (the ESP32 driver starts it at boot for Wi-Fi/BLE
 * coexistence); a build without Wi-Fi is CONFIG_WIFI=n.
 *
 * Events: wifi_connected, wifi_lost, wifi_failed (reason); never the password, nor the network name.
 * With CONFIG_IMPLAB_WIFI_SNTP the clock is set from a time server (event time_set by=sntp).
 * Without CONFIG_IMPLAB_WIFI (boards or builds without Wi-Fi) the functions below report "off" or
 * "connecting" from the settings, so the screens work the same.
 */

#ifndef IMPLAB_WIFI_H_
#define IMPLAB_WIFI_H_

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/config.h>

#ifdef __cplusplus
extern "C" {
#endif

enum implab_wifi_state {
	IMPLAB_WIFI_OFF,        /**< switched off */
	IMPLAB_WIFI_NO_NETWORK, /**< on, no network chosen yet */
	IMPLAB_WIFI_CONNECTING, /**< joining the network or waiting for an address */
	IMPLAB_WIFI_CONNECTED,  /**< with an IPv4 address */
	IMPLAB_WIFI_PROBLEM,    /**< see enum implab_wifi_problem; retried later */
	IMPLAB_WIFI_AP,         /**< the own network is up (address IMPLAB_WIFI_AP_ADDRESS) */
};

/** The nexus's address in its own network (a /24 network). */
#define IMPLAB_WIFI_AP_ADDRESS "192.168.4.1"

/**
 * The end of the open network's name in the setup mode (implab-1a2b-setup): another network than the own one with
 * its password, so the devices do not mix the two up and that network goes at the end of the setup mode.
 */
#define IMPLAB_WIFI_SETUP_SUFFIX "-setup"

enum implab_wifi_problem {
	IMPLAB_WIFI_OK,
	IMPLAB_WIFI_WRONG_PASSWORD,
	IMPLAB_WIFI_NOT_FOUND,  /**< network not in range */
	IMPLAB_WIFI_NO_ADDRESS, /**< joined, but no address from DHCP */
	IMPLAB_WIFI_LOST,       /**< the connection was lost */
	IMPLAB_WIFI_FAILED,     /**< any other failure */
};

struct implab_wifi_status {
	enum implab_wifi_state state;
	enum implab_wifi_problem problem;
	char address[16]; /**< e.g. "192.168.1.23" while connected, IMPLAB_WIFI_AP_ADDRESS with the own network */
	uint8_t clients;  /**< devices joined to the own network */
};

/** A network found by a scan. */
struct implab_wifi_network {
	char ssid[IMPLAB_WIFI_SSID_MAX + 1];
	uint8_t security; /**< Zephyr enum wifi_security_type */
	int8_t rssi;      /**< dBm */
	bool joinable;    /**< false: listed, but this firmware cannot join it (WPA3 only, CONFIG_IMPLAB_WIFI_WPA3_ONLY) */
};

#define IMPLAB_WIFI_SCAN_MAX 8

/** Short text for the screen, e.g. "Wrong password". */
static inline const char *implab_wifi_problem_text(enum implab_wifi_problem problem)
{
	switch (problem) {
	case IMPLAB_WIFI_WRONG_PASSWORD:
		return "Wrong password";
	case IMPLAB_WIFI_NOT_FOUND:
		return "Network not found";
	case IMPLAB_WIFI_NO_ADDRESS:
		return "No IP address";
	case IMPLAB_WIFI_LOST:
		return "Connection lost";
	case IMPLAB_WIFI_FAILED:
		return "Cannot connect";
	default:
		return "";
	}
}

#if defined(CONFIG_IMPLAB_WIFI)

/** Start: apply the settings (after implab_config_init()). @return 0 or -ENODEV without Wi-Fi. */
int implab_wifi_start(void);

/** The Wi-Fi settings changed (on/off, network): connect, reconnect or disconnect accordingly. */
void implab_wifi_apply(void);

/**
 * The setup mode (lib/setup) on or off. On: the own network without a password and with its own name (the nexus's
 * name and IMPLAB_WIFI_SETUP_SUFFIX), whatever the settings say; settings saved meanwhile keep it up. Off: the
 * settings apply again.
 */
void implab_wifi_setup(bool on);

void implab_wifi_status(struct implab_wifi_status *st);

/** Start a scan (only while Wi-Fi is on). @return 0, -EPERM while off, or an error from the driver. */
int implab_wifi_scan(void);

/**
 * Networks found by the last scan, strongest first, each name once: open, WPA2-Personal, WPA2/WPA3 (mixed mode,
 * joined as WPA2) and WPA3 only (joinable only with CONFIG_IMPLAB_WIFI_WPA3_ONLY, else listed so the user sees why it
 * cannot be chosen). Other kinds (enterprise, hidden names) are left out. @p done is set when the scan has finished.
 * @return number of networks.
 */
size_t implab_wifi_scan_results(struct implab_wifi_network *out, size_t max, bool *done);

/**
 * A new random password for the own network (the devices joined are disconnected, the network starts again
 * if it is on). Never logged. @return 0 or a negative error.
 */
int implab_wifi_ap_new_password(void);

#else

static inline int implab_wifi_start(void)
{
	return -ENODEV;
}

static inline void implab_wifi_apply(void)
{
}

static inline void implab_wifi_setup(bool on)
{
	(void)on;
}

static inline void implab_wifi_status(struct implab_wifi_status *st)
{
	char ssid[IMPLAB_WIFI_SSID_MAX + 1];

	enum implab_wifi_mode mode = implab_config_wifi_mode();

	*st = (struct implab_wifi_status){
		.state = mode == IMPLAB_WIFI_MODE_OFF                         ? IMPLAB_WIFI_OFF
			 : mode == IMPLAB_WIFI_MODE_AP                        ? IMPLAB_WIFI_AP
			 : !implab_config_wifi_network(ssid, sizeof(ssid), NULL) ? IMPLAB_WIFI_NO_NETWORK
									    : IMPLAB_WIFI_CONNECTING,
	};
}

static inline int implab_wifi_scan(void)
{
	return -ENOTSUP;
}

static inline size_t implab_wifi_scan_results(struct implab_wifi_network *out, size_t max, bool *done)
{
	(void)out;
	(void)max;
	*done = true;
	return 0;
}

static inline int implab_wifi_ap_new_password(void)
{
	return -ENOTSUP;
}

#endif

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_WIFI_H_ */
