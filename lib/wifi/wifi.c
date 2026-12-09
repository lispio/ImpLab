/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Wi-Fi connection (see include/implab/wifi.h). Requests run on the system work queue; results arrive as
 * network management events (Wi-Fi connect/disconnect/scan, IPv4 address).
 *
 * DHCP is run by the Wi-Fi driver (CONFIG_WIFI_STA_AUTO_DHCPV4): after joining the network it gets an
 * address and only then reports the connection, so the address is already there when the "connected"
 * event arrives (first board test: waiting for an address event after it never ended).
 *
 * SNTP (CONFIG_IMPLAB_WIFI_SNTP): the clock is set from a time server after connecting and then every few
 * hours. The request waits for the network (up to seconds), so it runs on its own work queue, not on the
 * system one that other modules share.
 *
 * Own network (CONFIG_IMPLAB_WIFI_AP): the same interface turned into an access point (no station at the
 * same time), with a fixed address and Zephyr's DHCP server. Leaving it: DHCP server, address and access
 * point off, then the station connects as usual (the driver sets the station mode again).
 *
 * Setup mode (implab_wifi_setup(), lib/setup): the own network without a password, whatever the settings say;
 * the settings are only applied again when it ends. Changes saved meanwhile keep the open network up.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
/* After net_if.h: the DHCP headers use struct net_if without including it. */
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/dhcpv4_server.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/sntp.h>
#include <zephyr/net/wifi_mgmt.h>

#include <implab/clock.h>

#if defined(CONFIG_IMPLAB_WIFI_AP)
#include <psa/crypto.h>
#endif

#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/wifi.h>

LOG_MODULE_REGISTER(implab_wifi, LOG_LEVEL_INF);

#define FIRST_RETRY_S 15
/*
 * Not connected this long after a request: a problem. Joined but no address from DHCP (the driver keeps
 * trying), or not joined at all (retried).
 */
#define CONNECT_WAIT_S 45

#define WIFI_EVENTS                                                                                      \
	(NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT | NET_EVENT_WIFI_SCAN_RESULT |  \
	 NET_EVENT_WIFI_SCAN_DONE | NET_EVENT_WIFI_AP_STA_CONNECTED | NET_EVENT_WIFI_AP_STA_DISCONNECTED)

/* Own network: the nexus's address (IMPLAB_WIFI_AP_ADDRESS) in 192.168.4.0/24, and the first address given. */
#define AP_NETMASK   "255.255.255.0"
#define AP_DHCP_BASE "192.168.4.10"

static struct net_if *iface;
static struct net_mgmt_event_callback wifi_cb;
static struct net_mgmt_event_callback ipv4_cb;
static struct k_work apply_work;
static struct k_work_delayable retry_work;
static struct k_work_delayable wait_work;
static K_MUTEX_DEFINE(lock);

static struct implab_wifi_status status;
static bool requested;         /* a connection was requested and not ended since */
static bool leaving;           /* a disconnect we asked for: not a lost connection */
static atomic_t setup_on;      /* the setup mode: the own network open, whatever the settings say */
static uint32_t retry_s = FIRST_RETRY_S;
static enum implab_wifi_problem reported; /* last problem in the events, so retries do not repeat it */

#if defined(CONFIG_IMPLAB_WIFI_SNTP)
#define SNTP_TIMEOUT_MS   5000
/* After a failure: again after 30 s, then twice as long each time, up to 5 min. The first request right
 * after connecting may fail (board test: DNS gave no answer in time, a moment later it did). */
#define SNTP_FIRST_RETRY_S 30
#define SNTP_MAX_RETRY_S   300
static uint32_t sntp_retry_s = SNTP_FIRST_RETRY_S;
static struct k_work_delayable sntp_work;
#endif

/* All the Wi-Fi work (connecting, the own network with its DHCP server, retries, SNTP) runs here, not in the
 * system work queue: starting the own network needs more stack than that queue has (step W3c). */
K_THREAD_STACK_DEFINE(net_stack, CONFIG_IMPLAB_WIFI_THREAD_STACK);
static struct k_work_q net_queue;

static struct implab_wifi_network found[IMPLAB_WIFI_SCAN_MAX];
static size_t found_count;
static bool scan_done = true;

static void set_state(enum implab_wifi_state state, enum implab_wifi_problem problem)
{
	k_mutex_lock(&lock, K_FOREVER);
	status.state = state;
	status.problem = problem;
	if (state != IMPLAB_WIFI_CONNECTED) {
		status.address[0] = '\0';
	}
	k_mutex_unlock(&lock);
}

static void problem(enum implab_wifi_problem p)
{
	static const uint16_t codes[] = {
		[IMPLAB_WIFI_WRONG_PASSWORD] = IMPLAB_ERROR_WIFI_PASSWORD,
		[IMPLAB_WIFI_NOT_FOUND] = IMPLAB_ERROR_WIFI_NOT_FOUND,
		[IMPLAB_WIFI_NO_ADDRESS] = IMPLAB_ERROR_WIFI_NO_ADDRESS,
		[IMPLAB_WIFI_LOST] = IMPLAB_ERROR_WIFI_LOST,
		[IMPLAB_WIFI_FAILED] = IMPLAB_ERROR_WIFI_FAILED,
	};

	set_state(IMPLAB_WIFI_PROBLEM, p);
	if (p == IMPLAB_WIFI_LOST) {
		implab_event_code(IMPLAB_EVENT_WIFI_LOST, IMPLAB_ERROR_WIFI_LOST, NULL);
	} else if (p != reported) {
		implab_event_code(IMPLAB_EVENT_WIFI_FAILED, codes[p], NULL); /* the reason is the code */
	}
	reported = p;
	/* Retries only as a client: the own network fails only when something is wrong in the firmware. */
	if (p != IMPLAB_WIFI_NO_ADDRESS && implab_config_wifi_mode() == IMPLAB_WIFI_MODE_CLIENT) {
		LOG_INF("next attempt in %u s", retry_s);
		k_work_reschedule_for_queue(&net_queue, &retry_work, K_SECONDS(retry_s));
		retry_s = MIN(retry_s * 2, CONFIG_IMPLAB_WIFI_RETRY_MAX_S);
	}
}

static void disconnect(void)
{
	k_work_cancel_delayable(&wait_work);
	if (requested) {
		requested = false;
		leaving = true;
		net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0);
	}
}

/* WPA3-Personal without WPA2 (mixed networks are WIFI_SECURITY_TYPE_WPA_AUTO_PERSONAL, joined as WPA2). */
static bool wpa3_only(uint8_t security)
{
	return security == WIFI_SECURITY_TYPE_SAE || security == WIFI_SECURITY_TYPE_SAE_H2E ||
	       security == WIFI_SECURITY_TYPE_SAE_AUTO;
}

static void connect(void)
{
	char ssid[IMPLAB_WIFI_SSID_MAX + 1];
	char psk[IMPLAB_WIFI_PASSWORD_MAX + 1];
	uint8_t security;
	struct wifi_connect_req_params params = {0};

	if (!implab_config_wifi_network(ssid, sizeof(ssid), &security)) {
		set_state(IMPLAB_WIFI_NO_NETWORK, IMPLAB_WIFI_OK);
		return;
	}
	if (wpa3_only(security) && !IS_ENABLED(CONFIG_IMPLAB_WIFI_WPA3_ONLY)) {
		/* Kept by a firmware that could join it (the scan does not offer it here): a clear reason in the log. */
		LOG_WRN("WPA3 only network: not supported by this firmware");
		problem(IMPLAB_WIFI_FAILED);
		return;
	}
	implab_config_wifi_password(psk, sizeof(psk));
	params.ssid = (const uint8_t *)ssid;
	params.ssid_length = strlen(ssid);
	params.security = security;
	if (security != WIFI_SECURITY_TYPE_NONE) {
		params.psk = (const uint8_t *)psk;
		params.psk_length = strlen(psk);
	}
	params.channel = WIFI_CHANNEL_ANY;
	params.band = WIFI_FREQ_BAND_UNKNOWN;
	params.mfp = WIFI_MFP_OPTIONAL;
	params.timeout = SYS_FOREVER_MS;

	set_state(IMPLAB_WIFI_CONNECTING, IMPLAB_WIFI_OK);
	int err = net_mgmt(NET_REQUEST_WIFI_CONNECT, iface, &params, sizeof(params));

	memset(psk, 0, sizeof(psk));
	if (err != 0) {
		LOG_ERR("connect request failed (%d)", err);
		problem(IMPLAB_WIFI_FAILED);
		return;
	}
	requested = true;
	k_work_reschedule_for_queue(&net_queue, &wait_work, K_SECONDS(CONNECT_WAIT_S));
}

#if defined(CONFIG_IMPLAB_WIFI_AP)
static bool ap_on;   /* the own network is up */
static bool ap_open; /* ... without a password (the setup mode) */

/* Letters and digits without the ones easy to confuse (0 O o, 1 l I): 56 characters. */
static const char ap_alphabet[] = "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";

/* A random password for the own network into @p pw (IMPLAB_WIFI_AP_PASSWORD_LEN characters and the end). */
static int new_ap_password(char pw[IMPLAB_WIFI_AP_PASSWORD_LEN + 1])
{
	const size_t n = sizeof(ap_alphabet) - 1;
	size_t len = 0;

	if (psa_crypto_init() != PSA_SUCCESS) {
		return -EIO;
	}
	while (len < IMPLAB_WIFI_AP_PASSWORD_LEN) {
		uint8_t b[16];

		if (psa_generate_random(b, sizeof(b)) != PSA_SUCCESS) {
			return -EIO;
		}
		/* Only bytes below a multiple of n, so every character is as likely. */
		for (size_t i = 0; i < sizeof(b) && len < IMPLAB_WIFI_AP_PASSWORD_LEN; i++) {
			if (b[i] < 256 - 256 % n) {
				pw[len++] = ap_alphabet[b[i] % n];
			}
		}
		memset(b, 0, sizeof(b));
	}
	pw[len] = '\0';
	return 0;
}

/* @return false: the address could not be added (no room: the interface has one IPv4 address in the builds). */
static bool ap_address(bool add)
{
	struct net_in_addr addr;
	struct net_in_addr mask;

	net_addr_pton(NET_AF_INET, IMPLAB_WIFI_AP_ADDRESS, &addr);
	net_addr_pton(NET_AF_INET, AP_NETMASK, &mask);
	if (add) {
		if (net_if_ipv4_addr_add(iface, &addr, NET_ADDR_MANUAL, 0) == NULL) {
			return false;
		}
		net_if_ipv4_set_netmask_by_addr(iface, &addr, &mask);
	} else {
		net_if_ipv4_addr_rm(iface, &addr);
	}
	return true;
}

/* As many as the ESP32 driver lets join (.max_connection in drivers/wifi/esp32, doc/devices.en.md). */
#define AP_STA_MAX 5
/* Devices remembered: those in the network and those seen lately (a device back within the hour is known). */
#define AP_SEEN_MAX 8
/* wifi_ap_joined (an audit event) at most once an hour per device, as node_refused per node. */
#define AP_JOINED_EVERY_MS IMPLAB_EVENT_REPEAT_EVERY_MS

/*
 * The devices of the own network by MAC: the count is right (the ESP32 driver reports a device leaving twice,
 * 2026-12-02 board test), and a device joining again and again (one without an address retried every 48 s in that
 * test) writes wifi_ap_joined once an hour, not 75 times, so it cannot push the other entries out of the security
 * log. The MACs stay here in RAM only, never in the log or the events (doc/security.en.md), and are forgotten when
 * the network stops. Only the net_queue thread uses this.
 */
static struct ap_device {
	uint8_t mac[WIFI_MAC_ADDR_LEN];
	bool known;       /* the slot is used */
	bool in;          /* in the network now */
	bool written;     /* this visit's "joined" was written, so its "left" is too */
	uint16_t repeats; /* joins not written since the last written one */
	int64_t next_ms;  /* the next "joined" of this device is written from then on */
	int64_t seen_ms;  /* last joined or left: the oldest absent one makes room */
} ap_devices[AP_SEEN_MAX];

/*
 * The driver's events come in the thread net_mgmt (a small stack): there they only go into this queue, and the
 * count and the events are made in net_queue. wifi_ap_joined is an audit event, written to the flash at once
 * (lib/seclog): done in net_mgmt it filled that thread's whole stack (2026-12-02 board test, 1280 of 1280 B).
 */
struct ap_change {
	bool joined;
	uint8_t mac[WIFI_MAC_ADDR_LEN];
};
K_MSGQ_DEFINE(ap_changes, sizeof(struct ap_change), 8, 1);
static struct k_work ap_work;

static void ap_forget_all(void)
{
	k_msgq_purge(&ap_changes);
	memset(ap_devices, 0, sizeof(ap_devices));
	k_mutex_lock(&lock, K_FOREVER);
	status.clients = 0;
	k_mutex_unlock(&lock);
}

/* The slot of @p mac; for a new device a free one, or the one absent the longest. NULL: all are in the network. */
static struct ap_device *ap_device(const uint8_t *mac, bool add)
{
	struct ap_device *room = NULL;

	for (int i = 0; i < AP_SEEN_MAX; i++) {
		struct ap_device *d = &ap_devices[i];

		if (d->known && memcmp(d->mac, mac, WIFI_MAC_ADDR_LEN) == 0) {
			return d;
		}
		if (!d->known) {
			room = room == NULL || room->known ? d : room;
		} else if (!d->in && (room == NULL || (room->known && d->seen_ms < room->seen_ms))) {
			room = d;
		}
	}
	if (!add || room == NULL) {
		return NULL;
	}
	*room = (struct ap_device){.known = true};
	memcpy(room->mac, mac, WIFI_MAC_ADDR_LEN);
	return room;
}

/*
 * A device joined or left the own network: the count, and as events only the count, never its MAC. A repeat
 * changes nothing; a device back within the hour is counted but not written (its next "joined" has repeats=K).
 */
static void ap_client(const struct ap_change *c)
{
	struct ap_device *d = ap_device(c->mac, c->joined);
	int64_t now = k_uptime_get();
	unsigned int in = 0;

	if (d == NULL || c->joined == d->in) {
		return; /* already in, already gone (the second "left"), or more than the driver allows */
	}
	for (int i = 0; i < AP_SEEN_MAX; i++) {
		in += ap_devices[i].in;
	}
	if (c->joined && in >= AP_STA_MAX) {
		return;
	}
	d->in = c->joined;
	d->seen_ms = now;
	unsigned int n = c->joined ? in + 1 : in - 1;

	k_mutex_lock(&lock, K_FOREVER);
	status.clients = (uint8_t)n;
	k_mutex_unlock(&lock);
	if (!c->joined) {
		if (d->written) {
			implab_event(IMPLAB_EVENT_WIFI_AP_LEFT, "devices=%u", n);
		}
		return;
	}
	d->written = now >= d->next_ms;
	if (!d->written) {
		d->repeats = d->repeats < UINT16_MAX ? d->repeats + 1 : UINT16_MAX;
		return;
	}
	if (d->repeats > 0) {
		implab_event(IMPLAB_EVENT_WIFI_AP_JOINED, "devices=%u repeats=%u", n, d->repeats);
	} else {
		implab_event(IMPLAB_EVENT_WIFI_AP_JOINED, "devices=%u", n);
	}
	d->repeats = 0;
	d->next_ms = now + AP_JOINED_EVERY_MS;
}

static void ap_changes_run(struct k_work *w)
{
	struct ap_change c;

	ARG_UNUSED(w);
	while (k_msgq_get(&ap_changes, &c, K_NO_WAIT) == 0) {
		ap_client(&c);
	}
	memset(&c, 0, sizeof(c));
}

/* In net_mgmt: only queued (see above). */
static void ap_station_event(bool joined, const struct wifi_ap_sta_info *sta)
{
	struct ap_change c = {.joined = joined};

	memcpy(c.mac, sta->mac, WIFI_MAC_ADDR_LEN);
	if (k_msgq_put(&ap_changes, &c, K_NO_WAIT) != 0) {
		LOG_WRN("own network: a device change not counted (queue full)");
	}
	memset(&c, 0, sizeof(c));
	k_work_submit_to_queue(&net_queue, &ap_work);
}

/* The own network; @p open: without a password, for the setup mode. */
static void ap_start(bool open)
{
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX + sizeof(IMPLAB_WIFI_SETUP_SUFFIX) - 1];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1] = "";
	struct net_in_addr base;
	int err;

	if (!open && !implab_config_ap_password(pw, sizeof(pw))) {
		/* The first time: a new password, kept in the settings (never logged). */
		err = new_ap_password(pw);
		if (err == 0) {
			err = implab_config_set_ap_password(pw);
		}
		if (err != 0 && err != -ENODEV) {
			LOG_ERR("no password for the own network (%d)", err);
			memset(pw, 0, sizeof(pw));
			problem(IMPLAB_WIFI_FAILED);
			return;
		}
	}
	implab_config_device_name(name, IMPLAB_CONFIG_DEVICE_NAME_MAX);
	if (open) {
		strcat(name, IMPLAB_WIFI_SETUP_SUFFIX); /* fits: the buffer has room for it */
	}

	struct wifi_connect_req_params params = {
		.ssid = (const uint8_t *)name,
		.ssid_length = strlen(name),
		.psk = open ? NULL : (const uint8_t *)pw,
		.psk_length = open ? 0 : strlen(pw),
		/* WPA2: WPA3 in the ESP32 driver needs its mbedTLS crypto, too much RAM for now. */
		.security = open ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK,
		.band = WIFI_FREQ_BAND_2_4_GHZ,
		.channel = CONFIG_IMPLAB_WIFI_AP_CHANNEL,
		.mfp = WIFI_MFP_OPTIONAL,
	};

#if defined(CONFIG_NET_DHCPV4)
	net_dhcpv4_stop(iface); /* no client: the nexus gives the addresses now */
#endif
	if (!ap_address(true)) {
		LOG_ERR("own network: its address not added");
		memset(pw, 0, sizeof(pw));
		problem(IMPLAB_WIFI_FAILED);
		return;
	}
	ap_forget_all(); /* before the network is up: a device may join at once */
	err = net_mgmt(NET_REQUEST_WIFI_AP_ENABLE, iface, &params, sizeof(params));
	memset(pw, 0, sizeof(pw));
	if (err != 0) {
		LOG_ERR("own network not started (%d)", err);
		ap_address(false);
		problem(IMPLAB_WIFI_FAILED);
		return;
	}
	net_addr_pton(NET_AF_INET, AP_DHCP_BASE, &base);
	err = net_dhcpv4_server_start(iface, &base);
	if (err != 0) {
		/* Without it the devices that join get no address: the network is of no use. */
		LOG_ERR("DHCP server not started (%d)", err);
		net_mgmt(NET_REQUEST_WIFI_AP_DISABLE, iface, NULL, 0);
		ap_address(false);
		problem(IMPLAB_WIFI_FAILED);
		return;
	}
	ap_on = true;
	ap_open = open;
	k_mutex_lock(&lock, K_FOREVER);
	status.state = IMPLAB_WIFI_AP;
	status.problem = IMPLAB_WIFI_OK;
	strcpy(status.address, IMPLAB_WIFI_AP_ADDRESS);
	k_mutex_unlock(&lock);
	LOG_INF("own network %s%s on channel %d, address %s", name, open ? " open (setup mode)" : "",
		CONFIG_IMPLAB_WIFI_AP_CHANNEL, IMPLAB_WIFI_AP_ADDRESS);
	implab_event(IMPLAB_EVENT_WIFI_AP_STARTED, NULL);
}

static void ap_stop(void)
{
	if (!ap_on) {
		return;
	}
	net_dhcpv4_server_stop(iface);
	ap_address(false);
	net_mgmt(NET_REQUEST_WIFI_AP_DISABLE, iface, NULL, 0);
	ap_on = false;
	ap_open = false;
	ap_forget_all();
	LOG_INF("own network off");
}
#else
/* The mode kept in the settings by a firmware with the own network (an add-on): off in this one. */
static void ap_start(bool open)
{
	ARG_UNUSED(open);
	LOG_WRN("own network not in this firmware: Wi-Fi off");
	set_state(IMPLAB_WIFI_OFF, IMPLAB_WIFI_OK);
}

static void ap_stop(void)
{
}
#endif

static void apply(struct k_work *w)
{
	ARG_UNUSED(w);
#if defined(CONFIG_IMPLAB_WIFI_AP)
	if (atomic_get(&setup_on) && ap_on && ap_open) {
		return; /* a setting saved in the setup mode: the open network stays, the devices keep the page */
	}
#endif
	k_work_cancel_delayable(&retry_work);
	disconnect();
	ap_stop();
	retry_s = FIRST_RETRY_S;
	reported = IMPLAB_WIFI_OK;
	if (atomic_get(&setup_on)) {
		ap_start(true);
		return;
	}
	switch (implab_config_wifi_mode()) {
	case IMPLAB_WIFI_MODE_CLIENT:
		connect();
		break;
	case IMPLAB_WIFI_MODE_AP:
		ap_start(false);
		break;
	default:
		set_state(IMPLAB_WIFI_OFF, IMPLAB_WIFI_OK);
		break;
	}
}

static void retry(struct k_work *w)
{
	ARG_UNUSED(w);
	if (implab_config_wifi_mode() == IMPLAB_WIFI_MODE_CLIENT) {
		disconnect();
		connect();
	}
}

/* Still not connected: joined without an address (the link is up), or not joined at all. */
static void wait_timeout(struct k_work *w)
{
	ARG_UNUSED(w);
	if (!net_if_is_dormant(iface)) {
		problem(IMPLAB_WIFI_NO_ADDRESS);
	} else {
		disconnect();
		problem(IMPLAB_WIFI_FAILED);
	}
}

#if defined(CONFIG_IMPLAB_WIFI_SNTP)
static void sntp_sync(struct k_work *w)
{
	struct sntp_time ts;
	struct implab_wifi_status st;

	ARG_UNUSED(w);
	implab_wifi_status(&st);
	if (st.state != IMPLAB_WIFI_CONNECTED) {
		return; /* the next connection starts it again */
	}
	int err = sntp_simple(CONFIG_IMPLAB_WIFI_SNTP_SERVER, SNTP_TIMEOUT_MS, &ts);

	if (err != 0) {
		LOG_WRN("no time from the time server (%d), again in %u s", err, sntp_retry_s);
		k_work_reschedule_for_queue(&net_queue, &sntp_work, K_SECONDS(sntp_retry_s));
		sntp_retry_s = MIN(sntp_retry_s * 2, SNTP_MAX_RETRY_S);
		return;
	}
	sntp_retry_s = SNTP_FIRST_RETRY_S;
	bool was_set = implab_clock_is_set();
	int64_t before = implab_clock_utc();
	/* Rounded to the nearest second (fraction: 1/2^32 s). */
	int64_t now = (int64_t)ts.seconds + (ts.fraction >= 0x80000000U ? 1 : 0);
	int64_t diff = now - before;

	if (implab_clock_set_utc(now, IMPLAB_CLOCK_SNTP) != 0) {
		LOG_ERR("time from the time server not valid");
	} else if (!was_set) {
		/* With the uptime, readings stored with flag U (time uncertain) can be placed later. */
		implab_event(IMPLAB_EVENT_TIME_SET, "by=sntp uptime=%u", (unsigned int)(k_uptime_get() / 1000));
	} else if (diff <= -2 || diff >= 2) {
		implab_event(IMPLAB_EVENT_TIME_SET, "by=sntp diff_s=%d", (int)CLAMP(diff, INT32_MIN, INT32_MAX));
	} else {
		LOG_INF("time from the time server, %+d s", (int)diff);
	}
	k_work_reschedule_for_queue(&net_queue, &sntp_work, K_HOURS(CONFIG_IMPLAB_WIFI_SNTP_INTERVAL_H));
}
#endif

/* Connected once there is an address. */
static void check_address(void)
{
	struct net_in_addr *addr = net_if_ipv4_get_global_addr(iface, NET_ADDR_ANY_STATE);
	char text[sizeof(status.address)];

	if (addr == NULL || !requested) {
		return;
	}
	net_addr_ntop(NET_AF_INET, addr, text, sizeof(text));
	k_work_cancel_delayable(&wait_work);
	k_mutex_lock(&lock, K_FOREVER);
	bool was = status.state == IMPLAB_WIFI_CONNECTED;

	status.state = IMPLAB_WIFI_CONNECTED;
	status.problem = IMPLAB_WIFI_OK;
	strcpy(status.address, text);
	k_mutex_unlock(&lock);
	if (!was) {
		retry_s = FIRST_RETRY_S;
		reported = IMPLAB_WIFI_OK;
		LOG_INF("connected, address %s", text);
		implab_event(IMPLAB_EVENT_WIFI_CONNECTED, "ip=%s", text);
#if defined(CONFIG_IMPLAB_WIFI_SNTP)
		/* A moment later: DNS servers from DHCP may still be on their way. */
		k_work_reschedule_for_queue(&net_queue, &sntp_work, K_SECONDS(2));
#endif
	}
}

static enum implab_wifi_problem from_status(int st)
{
	switch (st) {
	case WIFI_STATUS_CONN_WRONG_PASSWORD:
		return IMPLAB_WIFI_WRONG_PASSWORD;
	case WIFI_STATUS_CONN_AP_NOT_FOUND:
		return IMPLAB_WIFI_NOT_FOUND;
	default:
		return IMPLAB_WIFI_FAILED;
	}
}

/*
 * Keep the strongest entry of each personal network. WPA3 only is listed also when this firmware cannot join it
 * (joinable false): the user sees why it cannot be chosen, instead of a network missing from the list.
 */
static void add_found(const struct wifi_scan_result *r)
{
	if (r->ssid_length == 0 || r->ssid_length > IMPLAB_WIFI_SSID_MAX ||
	    !(r->security == WIFI_SECURITY_TYPE_NONE || r->security == WIFI_SECURITY_TYPE_PSK ||
	      r->security == WIFI_SECURITY_TYPE_PSK_SHA256 || r->security == WIFI_SECURITY_TYPE_WPA_AUTO_PERSONAL ||
	      wpa3_only(r->security))) {
		return;
	}
	char name[IMPLAB_WIFI_SSID_MAX + 1];

	memcpy(name, r->ssid, r->ssid_length);
	name[r->ssid_length] = '\0';
	if (strlen(name) != r->ssid_length) {
		return; /* a NUL inside the name */
	}

	k_mutex_lock(&lock, K_FOREVER);
	size_t i;

	for (i = 0; i < found_count && strcmp(found[i].ssid, name) != 0; i++) {
	}
	if (i < found_count) {
		if (r->rssi <= found[i].rssi) {
			k_mutex_unlock(&lock);
			return;
		}
		/* Stronger: take it out and insert again below. */
		memmove(&found[i], &found[i + 1], (found_count - i - 1) * sizeof(found[0]));
		found_count--;
	}
	for (i = 0; i < found_count && found[i].rssi >= r->rssi; i++) {
	}
	if (i < IMPLAB_WIFI_SCAN_MAX) {
		size_t move = MIN(found_count, IMPLAB_WIFI_SCAN_MAX - 1) - i;

		memmove(&found[i + 1], &found[i], move * sizeof(found[0]));
		strcpy(found[i].ssid, name);
		found[i].security = r->security;
		found[i].rssi = r->rssi;
		found[i].joinable = !wpa3_only(r->security) || IS_ENABLED(CONFIG_IMPLAB_WIFI_WPA3_ONLY);
		found_count = MIN(found_count + 1, IMPLAB_WIFI_SCAN_MAX);
	}
	k_mutex_unlock(&lock);
}

/*
 * Runs in Zephyr's thread net_mgmt, with a small stack (CONFIG_NET_MGMT_EVENT_STACK_SIZE): nothing heavy here,
 * no flash writes and no audit events (they go to the flash at once); such work goes to net_queue.
 */
static void on_wifi_event(struct net_mgmt_event_callback *cb, uint64_t event, struct net_if *ifc)
{
	ARG_UNUSED(ifc);
	const struct wifi_status *st = cb->info;

	switch (event) {
	case NET_EVENT_WIFI_CONNECT_RESULT:
		/* A disconnect we asked for before this request has passed (or never came). */
		leaving = false;
		if (st->status == 0) {
			check_address();
		} else {
			LOG_WRN("connection failed (%d)", st->status);
			requested = false;
			k_work_cancel_delayable(&wait_work);
			problem(from_status(st->status));
		}
		break;
	case NET_EVENT_WIFI_DISCONNECT_RESULT:
		if (leaving) {
			leaving = false;
		} else if (requested && implab_config_wifi_mode() == IMPLAB_WIFI_MODE_CLIENT) {
			bool was_connected = status.state == IMPLAB_WIFI_CONNECTED;

			requested = false;
			k_work_cancel_delayable(&wait_work);
			LOG_WRN("disconnected");
			problem(was_connected ? IMPLAB_WIFI_LOST : IMPLAB_WIFI_FAILED);
		}
		break;
	case NET_EVENT_WIFI_SCAN_RESULT:
		add_found(cb->info);
		break;
	case NET_EVENT_WIFI_SCAN_DONE:
		scan_done = true;
		break;
#if defined(CONFIG_IMPLAB_WIFI_AP)
	case NET_EVENT_WIFI_AP_STA_CONNECTED:
		ap_station_event(true, cb->info);
		break;
	case NET_EVENT_WIFI_AP_STA_DISCONNECTED:
		ap_station_event(false, cb->info);
		break;
#endif
	default:
		break;
	}
}

static void on_ipv4_event(struct net_mgmt_event_callback *cb, uint64_t event, struct net_if *ifc)
{
	ARG_UNUSED(cb);
	ARG_UNUSED(event);
	if (ifc == iface) {
		check_address();
	}
}

int implab_wifi_start(void)
{
	iface = net_if_get_first_wifi();
	if (iface == NULL) {
		LOG_ERR("no Wi-Fi interface");
		return -ENODEV;
	}
	k_work_init(&apply_work, apply);
	k_work_init_delayable(&retry_work, retry);
	k_work_init_delayable(&wait_work, wait_timeout);
#if defined(CONFIG_IMPLAB_WIFI_AP)
	k_work_init(&ap_work, ap_changes_run);
#endif
	k_work_queue_start(&net_queue, net_stack, K_THREAD_STACK_SIZEOF(net_stack), K_LOWEST_APPLICATION_THREAD_PRIO,
			   &(struct k_work_queue_config){.name = "implab_net"});
#if defined(CONFIG_IMPLAB_WIFI_SNTP)
	k_work_init_delayable(&sntp_work, sntp_sync);
#endif
	net_mgmt_init_event_callback(&wifi_cb, on_wifi_event, WIFI_EVENTS);
	net_mgmt_add_event_callback(&wifi_cb);
	net_mgmt_init_event_callback(&ipv4_cb, on_ipv4_event, NET_EVENT_IPV4_ADDR_ADD);
	net_mgmt_add_event_callback(&ipv4_cb);
	implab_wifi_apply();
	return 0;
}

void implab_wifi_apply(void)
{
	if (iface != NULL) {
		k_work_submit_to_queue(&net_queue, &apply_work);
	}
}

void implab_wifi_setup(bool on)
{
	if (atomic_set(&setup_on, on ? 1 : 0) != (on ? 1 : 0)) {
		implab_wifi_apply();
	}
}

void implab_wifi_status(struct implab_wifi_status *st)
{
	k_mutex_lock(&lock, K_FOREVER);
	*st = status;
	k_mutex_unlock(&lock);
}

int implab_wifi_scan(void)
{
	if (iface == NULL) {
		return -ENODEV;
	}
	if (implab_config_wifi_mode() != IMPLAB_WIFI_MODE_CLIENT) {
		return -EPERM; /* off, or the own network (the radio is the access point then) */
	}
	k_mutex_lock(&lock, K_FOREVER);
	found_count = 0;
	scan_done = false;
	k_mutex_unlock(&lock);

	int err = net_mgmt(NET_REQUEST_WIFI_SCAN, iface, NULL, 0);

	if (err != 0) {
		LOG_ERR("scan request failed (%d)", err);
		scan_done = true;
	}
	return err;
}

size_t implab_wifi_scan_results(struct implab_wifi_network *out, size_t max, bool *done)
{
	k_mutex_lock(&lock, K_FOREVER);
	size_t n = MIN(max, found_count);

	memcpy(out, found, n * sizeof(found[0]));
	*done = scan_done;
	k_mutex_unlock(&lock);
	return n;
}

int implab_wifi_ap_new_password(void)
{
#if defined(CONFIG_IMPLAB_WIFI_AP)
	char pw[IMPLAB_WIFI_AP_PASSWORD_LEN + 1];
	int err = new_ap_password(pw);

	if (err == 0) {
		err = implab_config_set_ap_password(pw);
	}
	memset(pw, 0, sizeof(pw));
	if (err == 0 && implab_config_wifi_mode() == IMPLAB_WIFI_MODE_AP) {
		implab_wifi_apply(); /* the network starts again with it: the devices joined have to join again */
	}
	return err;
#else
	return -ENOTSUP;
#endif
}
