/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Wi-Fi connection (include/implab/wifi.h) with a fake driver (fake_wifi.c): off means no attempts and
 * no scans; scan results (strongest first, each name once, WPA3 only listed but not joinable here); wrong
 * password; connected with an address; a lost connection and the retry; no address; switching off; the
 * own network (access point with a random password, devices joining and leaving, a new password, back
 * to the client), the setup mode (the own network open, whatever the settings say, until it ends), and without
 * it (implab.lib.wifi.no_ap: the mode kept from another firmware means off).
 * No event contains a password or the network name.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/wifi.h>

#include "fake_wifi.h"

static enum implab_wifi_state state(void)
{
	struct implab_wifi_status st;

	implab_wifi_status(&st);
	return st.state;
}

static enum implab_wifi_problem problem(void)
{
	struct implab_wifi_status st;

	implab_wifi_status(&st);
	return st.problem;
}

/* The own network's password, once known: no event may contain it either. */
static char ap_password[IMPLAB_WIFI_PASSWORD_MAX + 1];

/* Take the waiting events (none may contain a password or the network name); count @p code. */
/* The code of the event whose detail was taken last. */
static uint16_t last_result;

static int events(enum implab_event_code code, char *detail, size_t size)
{
	struct implab_event_rec ev;
	int n = 0;

	while (implab_events_peek(&ev)) {
		zassert_is_null(strstr(ev.detail, "horse"), "password in an event: %s", ev.detail);
		zassert_true(ap_password[0] == '\0' || strstr(ev.detail, ap_password) == NULL,
			     "own network password in an event: %s", ev.detail);
		zassert_is_null(strstr(ev.detail, FAKE_SSID), "network name in an event: %s", ev.detail);
		if (ev.code == code) {
			n++;
			if (detail != NULL) {
				last_result = ev.result;
				strncpy(detail, ev.detail, size - 1);
				detail[size - 1] = '\0';
			}
		}
		implab_events_commit();
	}
	return n;
}

static void *setup(void)
{
	const struct flash_area *fa;

	zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &fa));
	zassert_ok(flash_area_erase(fa, 0, fa->fa_size));
	flash_area_close(fa);
	zassert_ok(implab_config_init());
	zassert_ok(implab_wifi_start());
	k_sleep(K_MSEC(100));
	return NULL;
}

ZTEST(implab_wifi, test_1_off_no_attempts_no_scans)
{
	zassert_equal(state(), IMPLAB_WIFI_OFF);
	zassert_equal(implab_wifi_scan(), -EPERM, "no scan while off");
	zassert_equal(fake_wifi_connects(), 0);
}

ZTEST(implab_wifi, test_2_on_without_network_and_scan)
{
	struct implab_wifi_network nets[IMPLAB_WIFI_SCAN_MAX];
	bool done;

	implab_config_set_wifi(true);
	implab_wifi_apply();
	k_sleep(K_MSEC(100));
	zassert_equal(state(), IMPLAB_WIFI_NO_NETWORK);

	zassert_ok(implab_wifi_scan());
	k_sleep(K_MSEC(300));
	size_t n = implab_wifi_scan_results(nets, ARRAY_SIZE(nets), &done);

	zassert_true(done);
	zassert_equal(n, 4, "Lab once, Home3, Cafe, Mixed; not the enterprise network nor the hidden one (%u)", n);
	zassert_str_equal(nets[0].ssid, "Lab");
	zassert_equal(nets[0].rssi, -50, "the stronger Lab");
	zassert_true(nets[0].joinable);
	zassert_str_equal(nets[2].ssid, "Cafe");
	zassert_equal(nets[2].security, 0, "open");
	zassert_true(nets[2].joinable);

	/* WPA3 only: listed, so the user sees it, but joinable only when the driver can (not in this build). */
	zassert_str_equal(nets[1].ssid, "Home3");
	zassert_equal(nets[1].joinable, IS_ENABLED(CONFIG_IMPLAB_WIFI_WPA3_ONLY));
	zassert_false(IS_ENABLED(CONFIG_IMPLAB_WIFI_WPA3_ONLY), "no WPA3 in the fake driver's build");
	/* Mixed WPA2/WPA3: joined as WPA2. */
	zassert_str_equal(nets[3].ssid, "Mixed");
	zassert_true(nets[3].joinable);

	/* A WPA3-only network kept by a firmware that could join it: a clear problem, no attempt at all. */
	int before = fake_wifi_connects();

	zassert_ok(implab_config_set_wifi_network("Home3", WIFI_SECURITY_TYPE_SAE, "long enough"));
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
	zassert_equal(state(), IMPLAB_WIFI_PROBLEM);
	zassert_equal(problem(), IMPLAB_WIFI_FAILED);
	zassert_equal(fake_wifi_connects(), before, "not tried");
}

ZTEST(implab_wifi, test_3_wrong_password)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	events(IMPLAB_EVENT_COUNT, NULL, 0);
	zassert_ok(implab_config_set_wifi_network(FAKE_SSID, 1, "wrong horse"));
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
	zassert_equal(state(), IMPLAB_WIFI_PROBLEM);
	zassert_equal(problem(), IMPLAB_WIFI_WRONG_PASSWORD);
	zassert_equal(events(IMPLAB_EVENT_WIFI_FAILED, detail, sizeof(detail)), 1);
	zassert_equal(last_result, IMPLAB_ERROR_WIFI_PASSWORD, "the reason is the code");
	zassert_str_equal(detail, "", "nothing else in the detail");

	/* Retried later, without repeating the same event. */
	int before = fake_wifi_connects();

	k_sleep(K_SECONDS(16));
	zassert_equal(fake_wifi_connects(), before + 1, "retry after 15 s");
	zassert_equal(events(IMPLAB_EVENT_WIFI_FAILED, NULL, 0), 0, "same problem, no new event");
}

ZTEST(implab_wifi, test_4_connected)
{
	struct implab_wifi_status st;
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	zassert_ok(implab_config_set_wifi_network(FAKE_SSID, 1, FAKE_PASSWORD));
	implab_wifi_apply();
	k_sleep(K_MSEC(120));
	zassert_equal(state(), IMPLAB_WIFI_CONNECTING, "joined, waiting for the address");
	k_sleep(K_MSEC(300));
	implab_wifi_status(&st);
	zassert_equal(st.state, IMPLAB_WIFI_CONNECTED);
	zassert_str_equal(st.address, FAKE_ADDRESS);
	zassert_equal(events(IMPLAB_EVENT_WIFI_CONNECTED, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "ip=" FAKE_ADDRESS);
}

ZTEST(implab_wifi, test_5_lost_and_back)
{
	zassert_equal(state(), IMPLAB_WIFI_CONNECTED);
	fake_wifi_drop();
	k_sleep(K_MSEC(100));
	zassert_equal(problem(), IMPLAB_WIFI_LOST);
	zassert_equal(events(IMPLAB_EVENT_WIFI_LOST, NULL, 0), 1);
	k_sleep(K_SECONDS(16));
	zassert_equal(state(), IMPLAB_WIFI_CONNECTED, "connected again after the retry");
}

ZTEST(implab_wifi, test_6_no_address)
{
	fake_wifi_give_address(false);
	implab_wifi_apply();
	k_sleep(K_SECONDS(46));
	zassert_equal(problem(), IMPLAB_WIFI_NO_ADDRESS, "joined, but no address");
	fake_wifi_give_address(true);
	implab_wifi_apply();
	k_sleep(K_MSEC(400));
	zassert_equal(state(), IMPLAB_WIFI_CONNECTED);
}

ZTEST(implab_wifi, test_7_switch_off)
{
	events(IMPLAB_EVENT_COUNT, NULL, 0);
	implab_config_set_wifi(false);
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
	zassert_equal(state(), IMPLAB_WIFI_OFF);
	zassert_equal(events(IMPLAB_EVENT_WIFI_LOST, NULL, 0), 0, "switching off is not a lost connection");

	int before = fake_wifi_connects();

	k_sleep(K_SECONDS(400));
	zassert_equal(fake_wifi_connects(), before, "no attempts while off");
}

/* Is @p text (an IPv4 address) one of the interface's? */
static bool has_address(const char *text)
{
	struct net_in_addr addr;
	struct net_if *iface = NULL;

	net_addr_pton(NET_AF_INET, text, &addr);
	return net_if_ipv4_addr_lookup(&addr, &iface) != NULL;
}

ZTEST(implab_wifi, test_8_own_network)
{
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	char first[IMPLAB_WIFI_PASSWORD_MAX + 1];
	struct implab_wifi_status st;

	if (!IS_ENABLED(CONFIG_IMPLAB_WIFI_AP)) {
		ztest_test_skip(); /* without the add-on: test_9 */
	}
	const struct fake_wifi_ap *ap = fake_wifi_ap();

	events(IMPLAB_EVENT_COUNT, NULL, 0);
	zassert_false(implab_config_ap_password(first, sizeof(first)), "no password before the first start");
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_AP));
	implab_wifi_apply();
	k_sleep(K_MSEC(300));

	/* Up: named like the nexus, WPA2, the channel of the settings, the fixed address. */
	implab_wifi_status(&st);
	zassert_equal(st.state, IMPLAB_WIFI_AP);
	zassert_str_equal(st.address, IMPLAB_WIFI_AP_ADDRESS);
	zassert_equal(st.clients, 0);
	zassert_true(ap->on);
	implab_config_device_name(name, sizeof(name));
	zassert_str_equal(ap->ssid, name);
	zassert_not_null(strstr(name, "implab"), "%s", name);
	zassert_equal(ap->security, WIFI_SECURITY_TYPE_PSK);
#if defined(CONFIG_IMPLAB_WIFI_AP) /* the channel option only exists with the own network */
	zassert_equal(ap->channel, CONFIG_IMPLAB_WIFI_AP_CHANNEL);
#endif
	zassert_true(has_address(IMPLAB_WIFI_AP_ADDRESS));
	zassert_equal(implab_wifi_scan(), -EPERM, "no scan while the radio is the access point");

	/* The password: made now, kept, 12 letters and digits without those easy to confuse. */
	zassert_true(implab_config_ap_password(ap_password, sizeof(ap_password)));
	zassert_str_equal(ap->psk, ap_password);
	zassert_equal(strlen(ap_password), IMPLAB_WIFI_AP_PASSWORD_LEN);
	zassert_equal(strcspn(ap_password, "0Oo1lI"), IMPLAB_WIFI_AP_PASSWORD_LEN, "%s", ap_password);
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_STARTED, NULL, 0), 1);

	/* Devices join and leave: the count, never their MAC. */
	fake_wifi_ap_station(1, true);
	k_sleep(K_MSEC(100));
	implab_wifi_status(&st);
	zassert_equal(st.clients, 1);
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_JOINED, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "devices=1");

	/*
	 * Two devices; the driver reports a device leaving twice (board test): the second "left" changes nothing,
	 * the other device is still counted. A repeated "joined" neither.
	 */
	fake_wifi_ap_station(2, true);
	fake_wifi_ap_station(2, true);
	k_sleep(K_MSEC(100));
	implab_wifi_status(&st);
	zassert_equal(st.clients, 2);
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_JOINED, detail, sizeof(detail)), 1, "one event per device");
	zassert_str_equal(detail, "devices=2");
	fake_wifi_ap_station(1, false);
	fake_wifi_ap_station(1, false);
	k_sleep(K_MSEC(100));
	implab_wifi_status(&st);
	zassert_equal(st.clients, 1, "the other device is still there");
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_LEFT, detail, sizeof(detail)), 1, "the second left ignored");
	zassert_str_equal(detail, "devices=1");
	fake_wifi_ap_station(2, false);
	k_sleep(K_MSEC(100));
	implab_wifi_status(&st);
	zassert_equal(st.clients, 0);
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_LEFT, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "devices=0");

	/*
	 * A device back within the hour (one retrying every 48 s in the board test): counted, but not written, so it
	 * cannot push the other entries out of the security log; a new device meanwhile is written at once. After the
	 * hour it is written again, with the joins skipped.
	 */
	fake_wifi_ap_station(1, true);
	fake_wifi_ap_station(3, true);
	k_sleep(K_MSEC(100));
	implab_wifi_status(&st);
	zassert_equal(st.clients, 2, "both counted");
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_JOINED, detail, sizeof(detail)), 1, "only the new device written");
	zassert_str_equal(detail, "devices=2");
	fake_wifi_ap_station(1, false);
	k_sleep(K_MSEC(100));
	implab_wifi_status(&st);
	zassert_equal(st.clients, 1);
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_LEFT, NULL, 0), 0, "a visit not written leaves no entry");
	k_sleep(K_HOURS(1));
	fake_wifi_ap_station(1, true);
	k_sleep(K_MSEC(100));
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_JOINED, detail, sizeof(detail)), 1, "written again after the hour");
	zassert_str_equal(detail, "devices=2 repeats=1");
	fake_wifi_ap_station(1, false);
	fake_wifi_ap_station(3, false);
	k_sleep(K_MSEC(100));
	implab_wifi_status(&st);
	zassert_equal(st.clients, 0);
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_LEFT, detail, sizeof(detail)), 2);
	zassert_str_equal(detail, "devices=0");

	/* A new password: the network starts again with it. */
	int enables = ap->enables;

	strcpy(first, ap_password);
	zassert_ok(implab_wifi_ap_new_password());
	k_sleep(K_MSEC(300));
	zassert_true(implab_config_ap_password(ap_password, sizeof(ap_password)));
	zassert_false(strcmp(first, ap_password) == 0, "a new password");
	zassert_str_equal(ap->psk, ap_password);
	zassert_equal(ap->enables, enables + 1);
	events(IMPLAB_EVENT_COUNT, NULL, 0);

	/* Back to the client: the access point, its address and DHCP server go, the network is joined again. */
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_CLIENT));
	implab_wifi_apply();
	k_sleep(K_SECONDS(2));
	zassert_false(ap->on);
	zassert_false(has_address(IMPLAB_WIFI_AP_ADDRESS));
	implab_wifi_status(&st);
	zassert_equal(st.state, IMPLAB_WIFI_CONNECTED, "state %d", st.state);
	zassert_str_equal(st.address, FAKE_ADDRESS);

	implab_config_set_wifi(false);
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
}

/* The setup mode (lib/setup): the own network without a password; saved settings wait until it ends. */
ZTEST(implab_wifi, test_8b_setup_mode)
{
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];
	struct implab_wifi_status st;

	if (!IS_ENABLED(CONFIG_IMPLAB_WIFI_AP)) {
		ztest_test_skip();
	}
	const struct fake_wifi_ap *ap = fake_wifi_ap();

	events(IMPLAB_EVENT_COUNT, NULL, 0);
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
	zassert_false(ap->on);

	/* On: open, with its own name (not the own network's), also with Wi-Fi off in the settings. */
	implab_config_device_name(name, sizeof(name));
	implab_wifi_setup(true);
	k_sleep(K_MSEC(300));
	implab_wifi_status(&st);
	zassert_equal(st.state, IMPLAB_WIFI_AP);
	zassert_true(ap->on);
	zassert_true(strncmp(ap->ssid, name, strlen(name)) == 0, "%s", ap->ssid);
	zassert_str_equal(ap->ssid + strlen(name), IMPLAB_WIFI_SETUP_SUFFIX);
	zassert_equal(ap->security, WIFI_SECURITY_TYPE_NONE);
	zassert_str_equal(ap->psk, "", "no password");
	zassert_true(has_address(IMPLAB_WIFI_AP_ADDRESS));
	zassert_equal(events(IMPLAB_EVENT_WIFI_AP_STARTED, NULL, 0), 1);

	/* A setting saved meanwhile: the open network stays, the devices keep the page. */
	int enables = ap->enables;

	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_CLIENT));
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
	zassert_true(ap->on);
	zassert_equal(ap->enables, enables, "not started again");
	zassert_equal(ap->security, WIFI_SECURITY_TYPE_NONE);

	/* Off: the saved settings apply, the client joins the network. */
	implab_wifi_setup(false);
	k_sleep(K_SECONDS(2));
	zassert_false(ap->on);
	zassert_false(has_address(IMPLAB_WIFI_AP_ADDRESS));
	implab_wifi_status(&st);
	zassert_equal(st.state, IMPLAB_WIFI_CONNECTED, "state %d", st.state);

	/* The own network saved: at the end the open network goes, the own one comes, with its name and password. */
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_AP));
	implab_wifi_setup(true);
	k_sleep(K_MSEC(300));
	zassert_true(ap->on);
	zassert_equal(ap->security, WIFI_SECURITY_TYPE_NONE);
	zassert_str_equal(ap->ssid + strlen(name), IMPLAB_WIFI_SETUP_SUFFIX);
	implab_wifi_setup(false);
	k_sleep(K_MSEC(300));
	zassert_true(ap->on);
	zassert_str_equal(ap->ssid, name);
	zassert_equal(ap->security, WIFI_SECURITY_TYPE_PSK);
	zassert_true(strlen(ap->psk) > 0, "with its password");

	implab_config_set_wifi(false);
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
	events(IMPLAB_EVENT_COUNT, NULL, 0);
}

/* Without the own network (an add-on): its mode, kept in the settings by another firmware, means off. */
ZTEST(implab_wifi, test_9_own_network_not_in_firmware)
{
	struct implab_wifi_status st;
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];

	if (IS_ENABLED(CONFIG_IMPLAB_WIFI_AP)) {
		ztest_test_skip(); /* with it: test_8 */
	}
	events(IMPLAB_EVENT_COUNT, NULL, 0);
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_AP));
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
	implab_wifi_status(&st);
	zassert_equal(st.state, IMPLAB_WIFI_OFF, "state %d", st.state);
	zassert_equal(st.problem, IMPLAB_WIFI_OK);
	zassert_false(fake_wifi_ap()->on, "no access point");
	zassert_false(implab_config_ap_password(pw, sizeof(pw)), "no password made");
	zassert_equal(events(IMPLAB_EVENT_WIFI_FAILED, NULL, 0), 0, "not a failure");
	zassert_equal(implab_wifi_ap_new_password(), -ENOTSUP);

	implab_config_set_wifi(false);
	implab_wifi_apply();
	k_sleep(K_MSEC(300));
}

ZTEST_SUITE(implab_wifi, NULL, setup, NULL, NULL, NULL);
