/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Memory budget probe (stage 2, Wi-Fi dry run). Build only — see CONFIG_IMPLAB_BUDGET_PROBE.
 *
 * References the Wi-Fi, DNS, SNTP, TLS and BLE APIs so that the linker keeps them and the build
 * report shows a realistic budget. budget_probe() returns immediately: the code below never runs.
 */

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/sntp.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>
#include <zephyr/net/wifi_mgmt.h>

#include "budget_probe.h"

#define PROBE_SEC_TAG 1

static const unsigned char probe_ca[] = "not a certificate";

static void probe_wifi(void)
{
	struct wifi_connect_req_params params = {
		.ssid = (const uint8_t *)"probe",
		.ssid_length = 5,
		.security = WIFI_SECURITY_TYPE_PSK,
	};

	net_mgmt(NET_REQUEST_WIFI_CONNECT, net_if_get_default(), &params, sizeof(params));
}

static void probe_sntp_and_tls(void)
{
	struct sntp_time time;
	struct zsock_addrinfo *res;
	sec_tag_t tags[] = {PROBE_SEC_TAG};

	sntp_simple("pool.ntp.org", 1000, &time);

	if (zsock_getaddrinfo("example.com", "443", NULL, &res) != 0) {
		return;
	}
	tls_credential_add(PROBE_SEC_TAG, TLS_CREDENTIAL_CA_CERTIFICATE, probe_ca, sizeof(probe_ca));

	int sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TLS_1_2);

	zsock_setsockopt(sock, ZSOCK_SOL_TLS, ZSOCK_TLS_SEC_TAG_LIST, tags, sizeof(tags));
	zsock_setsockopt(sock, ZSOCK_SOL_TLS, ZSOCK_TLS_HOSTNAME, "example.com", sizeof("example.com"));
	zsock_connect(sock, res->ai_addr, res->ai_addrlen);
	zsock_send(sock, "GET / HTTP/1.1\r\n\r\n", 18, 0);
	zsock_close(sock);
	zsock_freeaddrinfo(res);
}

static void probe_ble(void)
{
	const struct bt_data ad[] = {
		BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	};

	bt_enable(NULL);
	bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), NULL, 0);
	bt_le_scan_start(BT_LE_SCAN_PASSIVE, NULL);
}

void budget_probe(void)
{
	/* Always true at run time; the compiler cannot prove it, so the code below stays linked. */
	if (k_uptime_get() >= 0) {
		return;
	}
	probe_wifi();
	probe_sntp_and_tls();
	probe_ble();
}
