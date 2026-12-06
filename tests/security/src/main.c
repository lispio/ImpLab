/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Security: no secret in the logs, the events, EVENTS.CSV, the log for the card or the security log in flash
 * (doc/security.md, "Logs and events"). Each test goes through what handles a secret (the PIN, the Wi-Fi and own network passwords,
 * the network name, the local page's session, the node keys), with made-up secrets, and the detector
 * (src/detector.c) looks for them in everything written. What may be logged: that something happened ("wrong
 * PIN"), never the data itself.
 *
 * The PINs here have 7-8 digits, so a number that happens to be in the log (a counter) is no false alarm.
 * Log messages at debug level are not built in (the modules log from info), so they are not checked here.
 */

#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include <implab/config.h>
#include <implab/events.h>
#include <implab/imptalk.h>
#include <implab/node_state.h>
#include <implab/nodes.h>
#include <implab/pin.h>
#include <implab/websession.h>

#include "detector.h"

LOG_MODULE_REGISTER(test_security, LOG_LEVEL_INF);

#define PIN       "4821937"
#define PIN_WRONG "5917364"
#define PIN_NEW   "73190284"
#define IP        "192.168.0.23"

/* No secret found, and no log line lost (the detector would not have seen it). */
static void assert_clean(void)
{
	int hits = detector_run();

	zassert_equal(detector_dropped(), 0, "log lines lost: the detector did not see everything");
	zassert_equal(hits, 0, "a secret was written: %s", detector_first_hit());
}

static void *setup(void)
{
	const struct flash_area *fa;

	zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &fa));
	zassert_ok(flash_area_erase(fa, 0, fa->fa_size));
	flash_area_close(fa);
	zassert_ok(implab_config_init());
	return NULL;
}

static void before(void *f)
{
	ARG_UNUSED(f);
	detector_reset();
}

/* The detector itself: a secret written on purpose must be found, else every other test would pass blindly. */
ZTEST(implab_security, test_0_detector_finds_a_secret)
{
	static const uint8_t key[8] = {0xa0, 0x1b, 0xc2, 0x3d, 0xe4, 0x5f, 0x06, 0x97};

	detector_secret("canary", "canary-7f3e9");
	LOG_INF("on purpose: canary-7f3e9");
	zassert_true(detector_run() >= 1, "the detector misses a text in the log");

	detector_reset();
	detector_secret_bytes("canary key", key, sizeof(key));
	LOG_HEXDUMP_INF(key, sizeof(key), "on purpose:");
	zassert_true(detector_run() >= 1, "the detector misses a key in a hex dump");

	detector_reset();
	detector_secret_bytes("canary key", key, sizeof(key));
	LOG_INF("on purpose: %02x%02x%02x%02x%02x%02x%02x%02x", key[0], key[1], key[2], key[3], key[4], key[5],
		key[6], key[7]);
	zassert_true(detector_run() >= 1, "the detector misses a key as hex");

	detector_reset();
	detector_secret("canary", "canary-7f3e9");
	implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=canary-7f3e9");
	zassert_true(detector_run() >= 1, "the detector misses a text in an event");
	detector_reset();
}

/* The PIN: set, wrong until locked, right, changed, removed. Never its digits, right or wrong. */
ZTEST(implab_security, test_1_pin)
{
	detector_secret("the PIN", PIN);
	detector_secret("a wrong PIN", PIN_WRONG);
	detector_secret("the new PIN", PIN_NEW);

	zassert_ok(implab_pin_set(PIN));
	for (int i = 0; i < 3; i++) {
		zassert_equal(implab_pin_check_by(PIN_WRONG, "by=web ip=" IP), -EACCES);
	}
	zassert_equal(implab_pin_check(PIN_WRONG), -EBUSY, "locked after 3 wrong PINs");
	k_sleep(K_SECONDS(implab_pin_wait_s() + 1));
	zassert_ok(implab_pin_check(PIN));
	zassert_ok(implab_pin_set(PIN_NEW));
	zassert_ok(implab_pin_check(PIN_NEW));
	zassert_ok(implab_pin_remove());
	assert_clean();
}

/* Wi-Fi: the network name and its password, the own network's password. Never in the logs or events. */
ZTEST(implab_security, test_2_wifi)
{
	static const char ssid[] = "CellarNet-7Q";
	static const char password[] = "Pa55-w0rd-xK9";
	static const char ap_password[] = "Qz7Kp2Lm9Wx4";
	char got[IMPLAB_WIFI_PASSWORD_MAX + 1];
	char name[IMPLAB_WIFI_SSID_MAX + 1];
	uint8_t security;

	detector_secret("the network name", ssid);
	detector_secret("the Wi-Fi password", password);
	detector_secret("the own network's password", ap_password);

	zassert_true(implab_config_wifi_password_is_valid(password, false));
	zassert_ok(implab_config_set_wifi_network(ssid, 1 /* WIFI_SECURITY_TYPE_PSK */, password));
	zassert_true(implab_config_wifi_network(name, sizeof(name), &security));
	zassert_str_equal(name, ssid);
	implab_config_wifi_password(got, sizeof(got));
	zassert_str_equal(got, password);
	zassert_ok(implab_config_set_wifi(true));
	zassert_ok(implab_config_forget_wifi_network());
	zassert_false(implab_config_wifi_network(name, sizeof(name), &security), "forgotten");

	zassert_ok(implab_config_set_ap_password(ap_password));
	zassert_true(implab_config_ap_password(got, sizeof(got)));
	zassert_str_equal(got, ap_password);
	assert_clean();
}

/* The local page: a wrong and the right PIN as the login, the session's token, logout. */
ZTEST(implab_security, test_3_web_session)
{
	char token[IMPLAB_WEB_TOKEN_TEXT];

	detector_secret("the PIN", PIN);
	detector_secret("a wrong PIN", PIN_WRONG);

	zassert_ok(implab_pin_set(PIN));
	zassert_equal(implab_web_login(PIN_WRONG, IP, token), -EACCES);
	zassert_ok(implab_web_login(PIN, IP, token));
	detector_secret("the session token", token);
	zassert_equal(implab_web_access(token, IP), IMPLAB_WEB_ALLOWED);
	zassert_not_equal(implab_web_access("0000", IP), IMPLAB_WEB_ALLOWED, "a wrong token");
	implab_web_logout(token);
	zassert_ok(implab_pin_remove());
	assert_clean();
}

/* Node keys: the private keys of a join, the key both sides agree on, kept by the nexus and the node. */
ZTEST(implab_security, test_4_node_keys)
{
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 1, .sensor_name = "sys", .name = "mcu_temperature"},
	};
	static const char text[] = "sys/mcu_temperature/1";
	uint8_t nexus_priv[IMPLAB_IMPTALK_KEY_LEN], nexus_pub[IMPLAB_IMPTALK_PUBKEY_LEN];
	uint8_t node_priv[IMPLAB_IMPTALK_KEY_LEN], node_pub[IMPLAB_IMPTALK_PUBKEY_LEN];
	uint8_t nexus_key[IMPLAB_IMPTALK_KEY_LEN], node_key[IMPLAB_IMPTALK_KEY_LEN];
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];
	uint16_t id;

	zassert_ok(implab_node_state_init());
	implab_node_state_uuid(uuid);
	zassert_ok(implab_imptalk_keypair(nexus_priv, nexus_pub));
	zassert_ok(implab_imptalk_keypair(node_priv, node_pub));
	detector_secret_bytes("the nexus's private key", nexus_priv, sizeof(nexus_priv));
	detector_secret_bytes("the node's private key", node_priv, sizeof(node_priv));

	zassert_ok(implab_imptalk_derive_key(nexus_priv, node_pub, uuid, nexus_pub, node_pub, nexus_key));
	zassert_ok(implab_imptalk_derive_key(node_priv, nexus_pub, uuid, nexus_pub, node_pub, node_key));
	zassert_mem_equal(nexus_key, node_key, sizeof(node_key), "both sides agree");
	detector_secret_bytes("the node key", node_key, sizeof(node_key));

	/* The nexus keeps the node with its key, the node keeps its node_id and the key. */
	zassert_ok(implab_nodes_add(uuid, nexus_key, list, ARRAY_SIZE(list), &id));
	zassert_ok(implab_node_state_join(id, node_key, text, strlen(text)));
	zassert_true(implab_node_state_joined(&id, node_key));
	zassert_ok(implab_nodes_remove(id));
	assert_clean();
}

ZTEST_SUITE(implab_security, NULL, setup, before, NULL, NULL);
