/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef FAKE_WIFI_H_
#define FAKE_WIFI_H_

#include <stdbool.h>

/* The one network the fake access point offers and its password. */
#define FAKE_SSID     "Lab"
#define FAKE_PASSWORD "correct horse"
#define FAKE_ADDRESS  "192.0.2.10"

/* The access point goes away (the nexus is disconnected). */
void fake_wifi_drop(void);

/* Number of connect requests so far. */
int fake_wifi_connects(void);

/* While false, a joined nexus gets no address (no DHCP answer). */
void fake_wifi_give_address(bool give);

/* The access point (own network): what the nexus asked for last. */
struct fake_wifi_ap {
	bool on;
	int enables; /* number of AP enable requests so far */
	char ssid[33];
	char psk[65];
	int security; /* enum wifi_security_type */
	int channel;
};

const struct fake_wifi_ap *fake_wifi_ap(void);

/* The device number @p device (the last byte of its MAC) joins (true) or leaves (false) the own network. */
void fake_wifi_ap_station(uint8_t device, bool join);

#endif
