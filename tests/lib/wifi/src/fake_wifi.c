/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A fake Wi-Fi interface for the lib/wifi test: scanning finds a few networks, connecting succeeds only
 * for FAKE_SSID with FAKE_PASSWORD. Like the ESP32 driver (CONFIG_WIFI_STA_AUTO_DHCPV4): after joining,
 * the link comes up, the address is added as if from DHCP, and only then the connection is reported; no
 * DHCP answer means no report at all. Results come later from a work item, as from a real driver.
 * As an access point (own network) it keeps what it was asked for and lets a test join and leave it.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/ethernet.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/wifi_mgmt.h>

#include "fake_wifi.h"

struct fake {
	uint8_t mac[6];
};

static struct fake fake_data = {.mac = {0x00, 0x00, 0x5e, 0x00, 0x53, 0x01}};
static struct net_if *fake_iface;
static scan_result_cb_t scan_cb;
static int connect_status;
static int connects;
static bool give_address = true;
static struct fake_wifi_ap ap;
static struct k_work_delayable scan_work;
static struct k_work_delayable connect_work;
static struct k_work_delayable disconnect_work;
static struct k_work_delayable address_work;

static void address(bool add)
{
	struct net_in_addr addr;

	net_addr_pton(NET_AF_INET, FAKE_ADDRESS, &addr);
	if (add) {
		net_if_ipv4_addr_add(fake_iface, &addr, NET_ADDR_MANUAL, 0);
	} else {
		net_if_ipv4_addr_rm(fake_iface, &addr);
	}
}

static void scan_done(struct k_work *w)
{
	static const struct {
		const char *ssid;
		enum wifi_security_type security;
		int8_t rssi;
	} aps[] = {
		{"Lab", WIFI_SECURITY_TYPE_PSK, -70},  {"Lab", WIFI_SECURITY_TYPE_PSK, -50},
		{"Cafe", WIFI_SECURITY_TYPE_NONE, -60}, {"Corp", WIFI_SECURITY_TYPE_EAP, -40},
		{"", WIFI_SECURITY_TYPE_PSK, -45},
		/* WPA3 only (listed, joinable only with CONFIG_IMPLAB_WIFI_WPA3_ONLY) and mixed WPA2/WPA3 (joined as WPA2). */
		{"Home3", WIFI_SECURITY_TYPE_SAE, -55}, {"Mixed", WIFI_SECURITY_TYPE_WPA_AUTO_PERSONAL, -65},
	};

	ARG_UNUSED(w);
	for (size_t i = 0; i < ARRAY_SIZE(aps); i++) {
		struct wifi_scan_result r = {.security = aps[i].security, .rssi = aps[i].rssi};

		r.ssid_length = strlen(aps[i].ssid);
		memcpy(r.ssid, aps[i].ssid, r.ssid_length);
		scan_cb(fake_iface, 0, &r);
	}
	scan_cb(fake_iface, 0, NULL);
}

static void connect_done(struct k_work *w)
{
	ARG_UNUSED(w);
	if (connect_status != WIFI_STATUS_CONN_SUCCESS) {
		wifi_mgmt_raise_connect_result_event(fake_iface, connect_status);
		return;
	}
	net_if_dormant_off(fake_iface); /* joined */
	if (give_address) {
		k_work_reschedule(&address_work, K_MSEC(100));
	}
}

static void disconnect_done(struct k_work *w)
{
	ARG_UNUSED(w);
	k_work_cancel_delayable(&address_work);
	net_if_dormant_on(fake_iface);
	address(false);
	wifi_mgmt_raise_disconnect_result_event(fake_iface, 0);
}

/* DHCP bound: the address first, then the connection is reported (as the ESP32 driver does). */
static void address_done(struct k_work *w)
{
	ARG_UNUSED(w);
	address(true);
	wifi_mgmt_raise_connect_result_event(fake_iface, WIFI_STATUS_CONN_SUCCESS);
}

static int fake_scan(const struct device *dev, struct net_if *iface, struct wifi_scan_params *params,
		     scan_result_cb_t cb)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(iface);
	ARG_UNUSED(params);
	scan_cb = cb;
	k_work_reschedule(&scan_work, K_MSEC(100));
	return 0;
}

static int fake_connect(const struct device *dev, struct net_if *iface,
			struct wifi_connect_req_params *params)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(iface);
	connects++;
	if (params->ssid_length != strlen(FAKE_SSID) || memcmp(params->ssid, FAKE_SSID, params->ssid_length)) {
		connect_status = WIFI_STATUS_CONN_AP_NOT_FOUND;
	} else if (params->psk_length != strlen(FAKE_PASSWORD) ||
		   memcmp(params->psk, FAKE_PASSWORD, params->psk_length) != 0) {
		connect_status = WIFI_STATUS_CONN_WRONG_PASSWORD;
	} else {
		connect_status = WIFI_STATUS_CONN_SUCCESS;
	}
	k_work_reschedule(&connect_work, K_MSEC(100));
	return 0;
}

static int fake_disconnect(const struct device *dev, struct net_if *iface)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(iface);
	/*
	 * The address goes at once: on the board it belongs to the DHCP client, and net_dhcpv4_stop() (lib/wifi,
	 * before the own network's address) removes it at once. The interface has room for one IPv4 address only.
	 */
	k_work_cancel_delayable(&address_work);
	address(false);
	k_work_reschedule(&disconnect_work, K_MSEC(50));
	return 0;
}

static int fake_ap_enable(const struct device *dev, struct net_if *iface, struct wifi_connect_req_params *params)
{
	ARG_UNUSED(dev);
	ap.on = true;
	ap.enables++;
	memset(ap.ssid, 0, sizeof(ap.ssid));
	memcpy(ap.ssid, params->ssid, MIN(params->ssid_length, sizeof(ap.ssid) - 1));
	memset(ap.psk, 0, sizeof(ap.psk));
	if (params->psk != NULL) { /* none for an open network */
		memcpy(ap.psk, params->psk, MIN(params->psk_length, sizeof(ap.psk) - 1));
	}
	ap.security = params->security;
	ap.channel = params->channel;
	net_if_dormant_off(iface); /* up as an access point */
	wifi_mgmt_raise_ap_enable_result_event(iface, WIFI_STATUS_AP_SUCCESS);
	return 0;
}

static int fake_ap_disable(const struct device *dev, struct net_if *iface)
{
	ARG_UNUSED(dev);
	ap.on = false;
	net_if_dormant_on(iface);
	wifi_mgmt_raise_ap_disable_result_event(iface, WIFI_STATUS_AP_SUCCESS);
	return 0;
}

const struct fake_wifi_ap *fake_wifi_ap(void)
{
	return &ap;
}

void fake_wifi_ap_station(uint8_t device, bool join)
{
	struct wifi_ap_sta_info sta = {.mac = {0x02, 0, 0, 0, 0, device}, .mac_length = 6};

	if (join) {
		wifi_mgmt_raise_ap_sta_connected_event(fake_iface, &sta);
	} else {
		wifi_mgmt_raise_ap_sta_disconnected_event(fake_iface, &sta);
	}
}

static int fake_send(const struct device *dev, struct net_pkt *pkt)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(pkt);
	return 0; /* DHCP and other traffic goes nowhere */
}

static void fake_iface_init(struct net_if *iface)
{
	fake_iface = iface;
	net_if_set_link_addr(iface, fake_data.mac, sizeof(fake_data.mac), NET_LINK_ETHERNET);
	net_eth_set_if_type_wifi(iface);
	ethernet_init(iface);
	net_if_dormant_on(iface); /* not joined */
	k_work_init_delayable(&scan_work, scan_done);
	k_work_init_delayable(&connect_work, connect_done);
	k_work_init_delayable(&disconnect_work, disconnect_done);
	k_work_init_delayable(&address_work, address_done);
}

void fake_wifi_drop(void)
{
	k_work_reschedule(&disconnect_work, K_NO_WAIT);
}

int fake_wifi_connects(void)
{
	return connects;
}

void fake_wifi_give_address(bool give)
{
	give_address = give;
}

static const struct wifi_mgmt_ops fake_mgmt = {
	.scan = fake_scan,
	.connect = fake_connect,
	.disconnect = fake_disconnect,
	.ap_enable = fake_ap_enable,
	.ap_disable = fake_ap_disable,
};

static const struct net_wifi_mgmt_offload fake_api = {
	.wifi_iface.iface_api.init = fake_iface_init,
	.wifi_iface.send = fake_send,
	.wifi_mgmt_api = &fake_mgmt,
};

static int fake_init(const struct device *dev)
{
	ARG_UNUSED(dev);
	return 0;
}

ETH_NET_DEVICE_INIT(fake_wifi, "fake_wifi", fake_init, NULL, &fake_data, NULL, CONFIG_ETH_INIT_PRIORITY,
		    &fake_api, NET_ETH_MTU);
