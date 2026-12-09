/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The nexus's side of ImpTalk over BLE (see include/implab/nodes_ble.h).
 *
 * Bluetooth callbacks run in the Bluetooth threads with small stacks: they only copy what arrived.
 * Signatures, the key exchange and flash writes run in the thread "implab_nodes" below.
 *
 * Answers (include/implab/nodes.h): after each message of a node the node listens for a moment. The nexus answers
 * a new readings message with a command if one waits for the node, otherwise with an acknowledgement, in its own
 * extended advertising for CONFIG_IMPLAB_NODES_BLE_COMMAND_MS. The advertising holds one entry per node, so the
 * answers for several nodes are on the air at once. A node that got its acknowledgement stops repeating the
 * message; one it keeps repeating did not get it, and is answered again (at most IMPLAB_NODES_ACKS_MAX times).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <implab/clock.h>
#include <implab/events.h>
#include <implab/imptalk_ble.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>
#include <implab/value.h>
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
#include <implab/storage.h>
#endif

LOG_MODULE_REGISTER(implab_nodes_ble, LOG_LEVEL_INF);

#define STEP_TIMEOUT   K_SECONDS(5)
#define REQUEST_KEEP_S 10 /* a request not seen again for this long leaves the list */

struct adv_msg {
	bt_addr_le_t addr;
	int8_t rssi;
	uint8_t len;
	uint8_t data[IMPLAB_IMPTALK_READINGS_MAX];
};

K_MSGQ_DEFINE(adv_queue, sizeof(struct adv_msg), 8, 4);

struct request {
	struct implab_join_request pub;
	bt_addr_le_t addr;
	int64_t seen_ms;
};

static K_MUTEX_DEFINE(lock);
static struct request requests[IMPLAB_NODES_BLE_REQUESTS_MAX];
static size_t request_count;
static enum implab_join_state join_state = IMPLAB_JOIN_CLOSED;
static uint16_t joined_id;
static uint16_t join_error; /* include/implab/errors.h */
static int64_t window_end_ms;
static bool accept_pending;
static uint8_t accept_uuid[IMPLAB_IMPTALK_UUID_LEN];

static struct {
	uint16_t id;
	struct implab_node_last last;
	bool silent; /* the event node_silent was recorded */
	int32_t node_uptime; /* the node's own uptime in its last readings, -1 = none */
	bool asked;  /* pinged once after start to learn its interval */
} lasts[CONFIG_IMPLAB_NODES_MAX];

/* The nexus's advertising for its answers (acknowledgements and commands): a message per node, in one entry. */
static struct bt_le_ext_adv *cmd_adv;
static struct {
	uint16_t id;
	int64_t until_ms;
	uint8_t len;
	uint8_t msg[IMPLAB_IMPTALK_COMMAND_LEN];
} air[CONFIG_IMPLAB_NODES_MAX];
static uint8_t air_data[IMPLAB_IMPTALK_BLE_DATA_MAX];

/* The connection of a join and the results of its steps. */
static struct bt_conn *conn;
static K_SEM_DEFINE(step_sem, 0, 1);
static K_SEM_DEFINE(gone_sem, 0, 1);
static int step_err;
static uint16_t found_handle;
static uint8_t info[IMPLAB_IMPTALK_BLE_JOIN_INFO_MAX];
static size_t info_len;

/* ---- receiving advertisements (Bluetooth thread: copy only) ---- */

static bool find_msg(struct bt_data *d, void *user)
{
	struct adv_msg *m = user;
	const uint8_t *msg;
	size_t len, pos = 0;

	/* A node sends one message in its ImpTalk entry (include/implab/imptalk_ble.h). */
	if (d->type != BT_DATA_SVC_DATA128 || implab_imptalk_ble_next(d->data, d->data_len, &pos, &msg, &len) != 1) {
		return true;
	}
	if (len <= sizeof(m->data)) {
		memcpy(m->data, msg, len);
		m->len = (uint8_t)len;
	}
	return false;
}

static void on_scan(const struct bt_le_scan_recv_info *i, struct net_buf_simple *buf)
{
	struct adv_msg m = {.len = 0};

	bt_data_parse(buf, find_msg, &m);
	if (m.len > 0) {
		bt_addr_le_copy(&m.addr, i->addr);
		m.rssi = i->rssi;
		k_msgq_put(&adv_queue, &m, K_NO_WAIT); /* full: dropped, the node sends again */
	}
}

static struct bt_le_scan_cb scan_cb = {.recv = on_scan};

static int scan_start(void)
{
	/* Passive, 30 ms of every 60 ms (Wi-Fi gets the radio in between; node stage, step 1). */
	struct bt_le_scan_param param = {
		.type = BT_LE_SCAN_TYPE_PASSIVE,
		.options = BT_LE_SCAN_OPT_NONE,
		.interval = BT_GAP_SCAN_FAST_INTERVAL,
		.window = BT_GAP_SCAN_FAST_WINDOW,
	};
	int err = bt_le_scan_start(&param, NULL);

	return err == -EALREADY ? 0 : err;
}

/* ---- handling messages (thread) ---- */

static void log_values(const struct implab_node *node, const struct implab_node_last *last)
{
	char text[160];
	int n = snprintf(text, sizeof(text), "node %u (%s), RSSI %d:", node->id, node->name, last->rssi);

	for (uint8_t i = 0; i < last->readings.count && n > 0 && n < (int)sizeof(text); i++) {
		const struct implab_imptalk_value *v = &last->readings.values[i];
		const char *name = "?";
		uint8_t dec = 0;

		if (v->quantity == IMPLAB_IMPTALK_ERROR_QUANTITY) {
			n += snprintf(&text[n], sizeof(text) - n, " error " IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(v->value));
			continue;
		}

		for (uint8_t q = 0; q < node->count; q++) {
			if (node->quantities[q].sensor == v->sensor && node->quantities[q].quantity == v->quantity) {
				name = node->quantities[q].name;
				dec = node->quantities[q].decimals;
			}
		}
		char value[16];

		implab_value_format(v->value, dec, value, sizeof(value));
		n += snprintf(&text[n], sizeof(text) - n, " %s %s", name, value);
	}
	LOG_INF("%s", text);
}

/* The place for a node's latest data: its own, a free one or one of a forgotten node (lock held). */
static int last_slot(uint16_t id)
{
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		if (lasts[i].id == id) {
			return i;
		}
	}
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		struct implab_node other;

		if (lasts[i].id == 0 || implab_nodes_get(lasts[i].id, &other) != 0) {
			return i;
		}
	}
	return -1;
}

/* The node listens now: send the command that waits for it, if any (thread only). */
/* Whether an answer for @p id is on the air now. */
static bool on_air(uint16_t id, int64_t now)
{
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		if (air[i].id == id && air[i].until_ms > now) {
			return true;
		}
	}
	return false;
}

/*
 * Put the answer @p msg for @p id on the air (in place of an older one of it), with the others still on, all in
 * one ImpTalk entry. -ENOMEM: no room now (IMPLAB_IMPTALK_BLE_DATA_MAX); the node repeats its message.
 */
static int put_on_air(uint16_t id, const uint8_t *msg, size_t len)
{
	int64_t now = k_uptime_get();
	int slot = -1;
	size_t need = IMPLAB_IMPTALK_BLE_UUID_LEN + 1 + len;
	size_t used = 0;

	if (cmd_adv == NULL || len > IMPLAB_IMPTALK_COMMAND_LEN) {
		return -ENODEV;
	}
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX && slot < 0; i++) {
		slot = air[i].id == id ? i : slot;
	}
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX && slot < 0; i++) {
		slot = air[i].until_ms <= now ? i : slot; /* a free place: its answer is over */
	}
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		if (i != slot && air[i].until_ms > now) {
			need += 1 + air[i].len;
		}
	}
	if (slot < 0 || need > sizeof(air_data)) {
		return -ENOMEM;
	}
	memcpy(air[slot].msg, msg, len);
	air[slot].len = (uint8_t)len;
	air[slot].id = id;
	air[slot].until_ms = now + CONFIG_IMPLAB_NODES_BLE_COMMAND_MS;
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		if (air[i].until_ms > now) {
			(void)implab_imptalk_ble_add(air_data, sizeof(air_data), &used, air[i].msg, air[i].len);
		}
	}
	struct bt_data ad = BT_DATA(BT_DATA_SVC_DATA128, air_data, (uint8_t)used);

	bt_le_ext_adv_stop(cmd_adv);
	int err = bt_le_ext_adv_set_data(cmd_adv, &ad, 1, NULL, 0);

	if (err == 0) {
		err = bt_le_ext_adv_start(cmd_adv, BT_LE_EXT_ADV_START_PARAM(CONFIG_IMPLAB_NODES_BLE_COMMAND_MS / 10, 0));
	}
	return err;
}

/*
 * Answer a message @p counter of @p node (heard at @p rssi): a waiting command (it also acknowledges), or, when
 * @p ack, an acknowledgement. @p fresh: a new message; false: a repeat (answered again only when nothing of it is
 * on the air: the node did not hear the answer).
 */
static void answer(const struct implab_node *node, uint32_t counter, bool fresh, bool ack, int8_t rssi)
{
	struct implab_imptalk_command cmd;
	uint8_t msg[IMPLAB_IMPTALK_COMMAND_LEN];
	int len = -1;

	if (!fresh && on_air(node->id, k_uptime_get())) {
		return;
	}
	if (implab_nodes_command_next(node->id, &cmd) == 0) {
		len = implab_imptalk_command_encode(&cmd, node->key, msg, sizeof(msg));
		if (len > 0 && put_on_air(node->id, msg, len) == 0) {
			LOG_INF("node %u: %s sent (command %u)", node->id, implab_imptalk_command_name(cmd.code),
				cmd.counter);
			return;
		}
	} else if (ack && implab_nodes_ack(node->id, counter, fresh)) {
		struct implab_imptalk_ack a = {.node_id = node->id, .counter = counter, .rssi = rssi};

		len = implab_imptalk_ack_encode(&a, node->key, msg, sizeof(msg));
		if (len > 0 && put_on_air(node->id, msg, len) == 0) {
			return;
		}
	} else {
		return;
	}
	LOG_ERR("node %u: answer not sent (%d)", node->id, len);
}

/* The node's own uptime in its readings (quantity "uptime"), or -1. */
static int32_t node_uptime_of(const struct implab_node *node, const struct implab_imptalk_readings *r)
{
	for (uint8_t q = 0; q < node->count; q++) {
		if (strcmp(node->quantities[q].name, "uptime") != 0) {
			continue;
		}
		for (uint8_t i = 0; i < r->count; i++) {
			if (r->values[i].sensor == node->quantities[q].sensor &&
			    r->values[i].quantity == node->quantities[q].quantity) {
				return r->values[i].value;
			}
		}
	}
	return -1;
}

/*
 * Whether a note about @p id of @p kind (0 another tag, 1 another format, 2 a type it did not name when joining)
 * is logged for the first time.
 */
static bool first_note(uint16_t id, int kind)
{
	static uint16_t logged[3][CONFIG_IMPLAB_NODES_MAX];
	bool first = true;
	size_t free = CONFIG_IMPLAB_NODES_MAX;

	k_mutex_lock(&lock, K_FOREVER);
	for (size_t i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		first = first && logged[kind][i] != id;
		free = logged[kind][i] == 0 && free == CONFIG_IMPLAB_NODES_MAX ? i : free;
	}
	if (first && free < CONFIG_IMPLAB_NODES_MAX) {
		logged[kind][free] = id;
	}
	k_mutex_unlock(&lock);
	return first;
}

/*
 * A decoded message of @p type from @p id (@p err of the decoding, @p counter when it decoded): 0 taken, -EALREADY
 * the last one again (the node repeats it until the next, or until it got the acknowledgement: may need another
 * answer), another negative value not taken, and then reported when it is suspicious. Another pair's tag (a node
 * of another nexus nearby) is normal and passed over quietly.
 */
static int take(uint16_t id, int type, int err, uint32_t counter)
{
	if (err == -EBADMSG) {
		implab_nodes_refused(id, IMPLAB_ERROR_NODE_BAD_SIGNATURE, k_uptime_get());
		return -EBADMSG;
	}
	/* Once per node since the start each: what is passed over quietly, so the log still shows why. */
	if (err == -EXDEV) {
		if (first_note(id, 0)) {
			LOG_INF("node %u: messages with another pair's tag (another nexus's node), passed over", id);
		}
		return -EXDEV;
	}
	if (err != 0) {
		if (first_note(id, 1)) {
			LOG_WRN("node %u: messages of another format (older or newer firmware on the node?), passed over", id);
		}
		return -EINVAL;
	}
	/* Signed, so it is our node's: it named this type when joining, or it joined before that list (join again). */
	if (!implab_nodes_sends(id, (uint8_t)type)) {
		if (first_note(id, 2)) {
			LOG_WRN("node %u: message type %d it did not name when joining, passed over (join the node again)", id,
				type);
		}
		return -EPERM;
	}
	err = implab_nodes_accept(id, counter);
	if (err == -ESTALE) {
		implab_nodes_refused(id, IMPLAB_ERROR_NODE_REPLAYED, k_uptime_get());
	}
	return err;
}

static void handle_readings(const struct adv_msg *m)
{
	struct implab_node node;
	struct implab_node_last last = {.rssi = m->rssi};
	uint16_t id;

	if (implab_imptalk_node_id(m->data, m->len, &id) != 0 || implab_nodes_get(id, &node) != 0) {
		return; /* not one of our nodes */
	}
	int err = implab_imptalk_readings_decode(m->data, m->len, node.key, &last.readings);

	err = take(id, IMPLAB_IMPTALK_READINGS, err, last.readings.counter);
	if (err == -EALREADY) {
		/* Still repeated: the node did not hear the answer (or no answer is due, nothing happens). */
		answer(&node, last.readings.counter, false, true, m->rssi);
	}
	if (err != 0) {
		memset(node.key, 0, sizeof(node.key));
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	int slot = last_slot(id);
	bool ask = false;

	if (slot >= 0) {
		if (lasts[slot].id != id) {
			lasts[slot].silent = false;
			lasts[slot].asked = false;
			lasts[slot].node_uptime = -1;
		}
		/* The interval is not known yet: ask the node once (its answer tells it). */
		ask = !lasts[slot].asked && implab_nodes_interval(id) == 0;
		lasts[slot].asked = true;
	}
	k_mutex_unlock(&lock);
	if (ask && !implab_nodes_command_waiting(id, NULL)) {
		implab_nodes_command(id, IMPLAB_IMPTALK_CMD_PING, 0);
	}
	answer(&node, last.readings.counter, true, true, m->rssi); /* first: the node listens only for a moment */
	memset(node.key, 0, sizeof(node.key));
	last.uptime_ms = k_uptime_get();
	implab_nodes_error_update(id, &last.readings, last.uptime_ms);
	implab_nodes_warnings_readings(id, &last.readings, last.uptime_ms);
	k_mutex_lock(&lock, K_FOREVER);
	if (slot >= 0) {
		bool same = lasts[slot].id == id;
		int32_t up = node_uptime_of(&node, &last.readings);

		last.received = (same ? lasts[slot].last.received : 0) + 1;
		/* The contact goes on, unless it is new, the node was silent or restarted (its uptime fell). */
		last.contact_since_ms = same && !lasts[slot].silent && !(up >= 0 && up < lasts[slot].node_uptime)
						? lasts[slot].last.contact_since_ms
						: last.uptime_ms;
		if (up >= 0) {
			lasts[slot].node_uptime = up;
		}
		lasts[slot].id = id;
		lasts[slot].last = last;
		if (lasts[slot].silent) {
			lasts[slot].silent = false;
			implab_event(IMPLAB_EVENT_NODE_BACK, "node=%u", id);
		}
	}
	k_mutex_unlock(&lock);
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
	/* To the card: the time of the measurement is its arrival minus its age. */
	struct implab_record records[IMPLAB_IMPTALK_MAX_VALUES];
	struct implab_datetime when;
	bool uncertain;

	if (implab_clock_time_at(last.uptime_ms - (int64_t)last.readings.age_s * 1000, &when, &uncertain) == 0) {
		size_t n = implab_nodes_records(&node, &last.readings, &when, uncertain, records, ARRAY_SIZE(records));

		if (n > 0 && implab_storage_submit(records, n) != 0) {
			LOG_ERR("node %u: readings not stored", id);
		}
	}
#endif
	if (last.readings.counter % 30 == 1) {
		log_values(&node, &last);
	}
}

/* Events of a node (signed, acknowledged): each one an event of the nexus (lib/nodes). */
static void handle_events(const struct adv_msg *m)
{
	struct implab_node node;
	struct implab_imptalk_events e = {0};
	uint16_t id;

	if (implab_imptalk_node_id(m->data, m->len, &id) != 0 || implab_nodes_get(id, &node) != 0) {
		return;
	}
	int err = implab_imptalk_events_decode(m->data, m->len, node.key, &e);

	err = take(id, IMPLAB_IMPTALK_EVENTS, err, e.counter);
	if (err == 0 || err == -EALREADY) {
		answer(&node, e.counter, err == 0, true, m->rssi);
	}
	memset(node.key, 0, sizeof(node.key));
	if (err != 0) {
		return;
	}
	int64_t now = k_uptime_get();

	for (uint8_t i = 0; i < e.count; i++) {
		implab_nodes_node_event(id, &e.events[i], e.age_s, now);
	}
}

/* A part of the node information (after joining and at every start): put together, then kept; acknowledged. */
static void handle_node_info(const struct adv_msg *m)
{
	struct implab_node node;
	struct implab_imptalk_info_part part = {0};
	uint16_t id;

	if (implab_imptalk_node_id(m->data, m->len, &id) != 0 || implab_nodes_get(id, &node) != 0) {
		return;
	}
	int err = implab_imptalk_info_part_decode(m->data, m->len, node.key, &part);

	err = take(id, IMPLAB_IMPTALK_NODE_INFO, err, part.counter);
	if (err == 0 || err == -EALREADY) {
		answer(&node, part.counter, err == 0, true, m->rssi);
	}
	memset(node.key, 0, sizeof(node.key));
	if (err != 0) {
		return;
	}
	if (implab_nodes_info_part(id, &part) == 1) {
		struct implab_imptalk_node_info info;

		if (implab_nodes_info_get(id, &info) == 0) {
			LOG_INF("node %u: %s, firmware %u.%u.%u (build %s), %s, %s, interval %u s", id, info.type,
				info.firmware[0], info.firmware[1], info.firmware[2], info.build[0] != '\0' ? info.build : "?",
				info.board, info.link, info.interval_s);
		}
	}
}

/* The node's answer to a command. */
static void handle_status(const struct adv_msg *m)
{
	struct implab_node node;
	struct implab_imptalk_status st;
	uint16_t id;

	if (implab_imptalk_node_id(m->data, m->len, &id) != 0 || implab_nodes_get(id, &node) != 0) {
		return;
	}
	int err = implab_imptalk_status_decode(m->data, m->len, node.key, &st);

	if (take(id, IMPLAB_IMPTALK_STATUS, err, st.counter) != 0) {
		memset(node.key, 0, sizeof(node.key));
		return;
	}
	int64_t now = k_uptime_get();

	k_mutex_lock(&lock, K_FOREVER);
	/* A sign of life like readings: the node is not silent (its last readings stay). */
	int slot = last_slot(id);

	if (slot >= 0 && lasts[slot].id == id) {
		lasts[slot].last.uptime_ms = now;
		lasts[slot].last.rssi = m->rssi;
		lasts[slot].last.received++;
		if (lasts[slot].silent) {
			lasts[slot].silent = false;
			lasts[slot].last.contact_since_ms = now; /* a new contact after the silence */
			implab_event(IMPLAB_EVENT_NODE_BACK, "node=%u", id);
		}
	}
	k_mutex_unlock(&lock);
	/* The result is also in the event node_cmd_result (lib/nodes). */
	LOG_INF("node %u: answer to command %u: " IMPLAB_CODE_FMT ", firmware %u.%u.%u, interval %u s, RSSI %d at the node",
		id, st.cmd_counter, IMPLAB_CODE_ARG(st.result), st.firmware[0], st.firmware[1], st.firmware[2],
		st.interval_s, st.rssi);
	implab_nodes_status(id, &st, now);
	if (implab_nodes_get(id, &node) == 0) {
		answer(&node, st.counter, true, false, m->rssi); /* another command may wait; a status is not acknowledged */
	}
	memset(node.key, 0, sizeof(node.key));
}

static void handle_join_request(const struct adv_msg *m)
{
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];
	char type[IMPLAB_IMPTALK_NODE_TYPE_MAX + 1];
	uint16_t id;

	/* A request without a valid node type code (other firmware on the node) is not listed. */
	if (implab_imptalk_join_decode(m->data, m->len, uuid, type) != 0) {
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	if (join_state != IMPLAB_JOIN_OPEN) {
		k_mutex_unlock(&lock);
		return;
	}
	struct request *r = NULL;

	for (size_t i = 0; i < request_count && r == NULL; i++) {
		if (memcmp(requests[i].pub.uuid, uuid, sizeof(uuid)) == 0) {
			r = &requests[i];
		}
	}
	if (r == NULL && request_count < ARRAY_SIZE(requests)) {
		r = &requests[request_count++];
		memcpy(r->pub.uuid, uuid, sizeof(uuid));
		strcpy(r->pub.type, type);
		r->pub.known = implab_nodes_find(uuid, &id) == 0;
		LOG_INF("join request from %s %02x%02x%02x%02x-... (RSSI %d)", type, uuid[0], uuid[1], uuid[2], uuid[3],
			m->rssi);
	}
	if (r != NULL) {
		bt_addr_le_copy(&r->addr, &m->addr);
		r->pub.rssi = m->rssi;
		r->seen_ms = k_uptime_get();
	}
	k_mutex_unlock(&lock);
}

/* ---- joining: connect, read JOIN_INFO, exchange keys, write JOIN_SET ---- */

static void on_connected(struct bt_conn *c, uint8_t err)
{
	if (c != conn) {
		return;
	}
	step_err = err;
	k_sem_give(&step_sem);
}

static void on_disconnected(struct bt_conn *c, uint8_t reason)
{
	ARG_UNUSED(reason);
	if (c == conn) {
		k_sem_give(&gone_sem);
	}
}

BT_CONN_CB_DEFINE(nodes_conn_cb) = {
	.connected = on_connected,
	.disconnected = on_disconnected,
};

static void on_mtu(struct bt_conn *c, uint8_t err, struct bt_gatt_exchange_params *p)
{
	ARG_UNUSED(c);
	ARG_UNUSED(p);
	step_err = err;
	k_sem_give(&step_sem);
}

static uint8_t on_discover(struct bt_conn *c, const struct bt_gatt_attr *attr, struct bt_gatt_discover_params *p)
{
	ARG_UNUSED(c);
	ARG_UNUSED(p);
	if (attr != NULL) {
		found_handle = ((const struct bt_gatt_chrc *)attr->user_data)->value_handle;
	}
	k_sem_give(&step_sem);
	return BT_GATT_ITER_STOP;
}

static uint8_t on_read(struct bt_conn *c, uint8_t err, struct bt_gatt_read_params *p, const void *data, uint16_t len)
{
	ARG_UNUSED(c);
	ARG_UNUSED(p);
	if (err != 0 || data == NULL) {
		step_err = err;
		k_sem_give(&step_sem);
		return BT_GATT_ITER_STOP;
	}
	if (info_len + len <= sizeof(info)) {
		memcpy(&info[info_len], data, len);
		info_len += len;
	}
	return BT_GATT_ITER_CONTINUE;
}

static void on_write(struct bt_conn *c, uint8_t err, struct bt_gatt_write_params *p)
{
	ARG_UNUSED(c);
	ARG_UNUSED(p);
	step_err = err;
	k_sem_give(&step_sem);
}

/* Wait for the callback of a started step. */
static int wait_step(int started)
{
	if (started != 0) {
		return started;
	}
	if (k_sem_take(&step_sem, STEP_TIMEOUT) != 0) {
		return -ETIMEDOUT;
	}
	return step_err != 0 ? -EIO : 0;
}

static int discover(const struct bt_uuid *uuid, uint16_t *handle)
{
	struct bt_gatt_discover_params p = {
		.uuid = uuid,
		.func = on_discover,
		.start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE,
		.end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE,
		.type = BT_GATT_DISCOVER_CHARACTERISTIC,
	};

	found_handle = 0;
	step_err = 0;
	int err = wait_step(bt_gatt_discover(conn, &p));

	*handle = found_handle;
	return err != 0 ? err : (found_handle != 0 ? 0 : -ENOENT);
}

/* A lost or missing connection (E3101), else @p other. */
static uint16_t link_or(int err, uint16_t other)
{
	return err == -ETIMEDOUT || err == -ENOTCONN ? IMPLAB_ERROR_NODE_NOT_REACHED : other;
}

static int exchange_keys(const struct request *r, uint16_t *node_id, uint16_t *why)
{
	static const struct bt_uuid_128 info_uuid = BT_UUID_INIT_128(IMPLAB_IMPTALK_BLE_JOIN_INFO_VAL);
	static const struct bt_uuid_128 set_uuid = BT_UUID_INIT_128(IMPLAB_IMPTALK_BLE_JOIN_SET_VAL);
	static struct bt_gatt_exchange_params mtu = {.func = on_mtu};
	struct implab_node_quantity list[IMPLAB_IMPTALK_MAX_VALUES];
	uint8_t priv[IMPLAB_IMPTALK_KEY_LEN], pub[IMPLAB_IMPTALK_PUBKEY_LEN], key[IMPLAB_IMPTALK_KEY_LEN];
	uint8_t set[IMPLAB_IMPTALK_BLE_JOIN_SET_LEN];
	uint16_t info_handle, set_handle;
	int err;

	err = wait_step(bt_gatt_exchange_mtu(conn, &mtu));
	if (err != 0 && err != -EIO) { /* a refused exchange still leaves the default MTU */
		*why = link_or(err, IMPLAB_ERROR_NEXUS);
		return err;
	}
	err = discover(&info_uuid.uuid, &info_handle);
	if (err == 0) {
		err = discover(&set_uuid.uuid, &set_handle);
	}
	if (err != 0) {
		/* Connected, but no ImpTalk service: another device, or a node with other (older) firmware. */
		*why = err == -ENOENT ? IMPLAB_ERROR_NODE_UNSUPPORTED : link_or(err, IMPLAB_ERROR_NEXUS);
		LOG_ERR("node service not found (%d)", err);
		return err;
	}
	struct bt_gatt_read_params rp = {.func = on_read, .handle_count = 1, .single = {.handle = info_handle}};

	struct implab_imptalk_join_info ji;

	info_len = 0;
	err = wait_step(bt_gatt_read(conn, &rp));
	if (err != 0) {
		LOG_ERR("join information not read (%d)", err);
		*why = link_or(err, IMPLAB_ERROR_JOIN_INVALID);
		return err;
	}
	/* Another layout or version (other firmware on the node), no types, no list: not valid. */
	if (implab_imptalk_join_info_decode(info, info_len, &ji) != 0) {
		LOG_ERR("join information not valid (%u B)", info_len);
		*why = IMPLAB_ERROR_JOIN_INVALID;
		return -EINVAL;
	}
	const uint8_t *node_pub = ji.public_key;
	const uint8_t *uuid = ji.node_uuid;
	const char *text = ji.list;
	size_t text_len = ji.list_len;

	if (memcmp(uuid, r->pub.uuid, IMPLAB_IMPTALK_UUID_LEN) != 0) {
		LOG_ERR("the node's node_uuid differs from its request");
		*why = IMPLAB_ERROR_JOIN_INVALID;
		return -EINVAL;
	}
	struct implab_node_models models;
	int count = implab_nodes_parse_list_models(text, text_len, list, ARRAY_SIZE(list), &models);

	if (count <= 0) {
		LOG_ERR("the node's list of quantities is not valid");
		*why = IMPLAB_ERROR_JOIN_INVALID;
		return -EINVAL;
	}
	err = implab_imptalk_keypair(priv, pub);
	if (err == 0) {
		err = implab_imptalk_derive_key(priv, node_pub, uuid, pub, node_pub, key);
	}
	memset(priv, 0, sizeof(priv));
	if (err != 0) {
		*why = IMPLAB_ERROR_NEXUS; /* making the keys */
	} else {
		err = implab_nodes_add_models(uuid, key, list, (uint8_t)count, &models, ji.types, ji.type_count,
					      r->pub.type, node_id);
		*why = err == -ENOMEM ? IMPLAB_ERROR_NODES_FULL
		       : err == -EINVAL ? IMPLAB_ERROR_JOIN_INVALID
					: IMPLAB_ERROR_NEXUS_SAVE;
	}
	memset(key, 0, sizeof(key));
	if (err != 0) {
		LOG_ERR("node not added (%d)", err);
		return err;
	}
	memcpy(set, pub, sizeof(pub));
	sys_put_le16(*node_id, &set[IMPLAB_IMPTALK_PUBKEY_LEN]);
	struct bt_gatt_write_params wp = {.func = on_write, .handle = set_handle, .data = set, .length = sizeof(set)};

	err = wait_step(bt_gatt_write(conn, &wp));
	if (err != 0) {
		*why = link_or(err, IMPLAB_ERROR_JOIN_NOT_TAKEN);
	}
	return err;
}

static void join(const struct request *r)
{
	uint16_t node_id = 0;
	uint16_t why = IMPLAB_ERROR_NEXUS;
	int err;

	bt_le_scan_stop();
	k_sem_reset(&step_sem);
	k_sem_reset(&gone_sem);
	err = bt_conn_le_create(&r->addr, BT_CONN_LE_CREATE_CONN, BT_LE_CONN_PARAM_DEFAULT, &conn);
	if (err == 0) {
		err = wait_step(0);
	}
	if (err != 0) {
		why = IMPLAB_ERROR_NODE_NOT_REACHED;
	} else {
		err = exchange_keys(r, &node_id, &why);
	}
	if (conn != NULL) {
		bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
		k_sem_take(&gone_sem, STEP_TIMEOUT);
		bt_conn_unref(conn);
		conn = NULL;
	}
	scan_start();
	k_mutex_lock(&lock, K_FOREVER);
	join_state = err == 0 ? IMPLAB_JOIN_DONE : IMPLAB_JOIN_FAILED;
	join_error = err == 0 ? IMPLAB_ERROR_NONE : why;
	joined_id = node_id;
	k_mutex_unlock(&lock);
	if (err == 0) {
		LOG_INF("node %u joined (%s)", node_id, r->pub.type);
	} else {
		LOG_ERR("joining failed: " IMPLAB_CODE_FMT " %s (%d)", IMPLAB_CODE_ARG(why), implab_error_text(why), err);
	}
}

/* A node quiet for longer than its silent time: one event node_silent, until it sends again (node_back). */
static void check_silence(int64_t now)
{
	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		struct implab_node n;

		struct implab_node_warnings w;

		if (lasts[i].id == 0 || lasts[i].silent || implab_nodes_get(lasts[i].id, &n) != 0 ||
		    (implab_nodes_warnings_get(lasts[i].id, &w) == 0 && w.offline)) {
			continue; /* offline: switched off on purpose, no warning */
		}
		int64_t quiet = now - lasts[i].last.uptime_ms;

		if (quiet > implab_nodes_silent_ms(lasts[i].id)) {
			lasts[i].silent = true;
			implab_event_code(IMPLAB_EVENT_NODE_SILENT, IMPLAB_ERROR_NODE_SILENT, "node=%u quiet_s=%u", lasts[i].id,
					  (unsigned int)(quiet / 1000));
		}
	}
	k_mutex_unlock(&lock);
}

static void nodes_thread(void *a, void *b, void *c)
{
	struct adv_msg m;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		if (k_msgq_get(&adv_queue, &m, K_MSEC(500)) == 0) {
			int type = implab_imptalk_type(m.data, m.len);

			if (type == IMPLAB_IMPTALK_READINGS) {
				handle_readings(&m);
			} else if (type == IMPLAB_IMPTALK_STATUS) {
				handle_status(&m);
			} else if (type == IMPLAB_IMPTALK_NODE_INFO) {
				handle_node_info(&m);
			} else if (type == IMPLAB_IMPTALK_EVENTS) {
				handle_events(&m);
			} else if (type == IMPLAB_IMPTALK_JOIN_REQUEST) {
				handle_join_request(&m);
			}
		}
		struct request chosen;
		bool go = false;
		int64_t now = k_uptime_get();

		check_silence(now);

		k_mutex_lock(&lock, K_FOREVER);
		if (join_state == IMPLAB_JOIN_OPEN && now > window_end_ms) {
			join_state = IMPLAB_JOIN_CLOSED;
		}
		/* Requests not seen for a while leave the list. */
		for (size_t i = 0; i < request_count;) {
			if (now - requests[i].seen_ms > REQUEST_KEEP_S * 1000) {
				requests[i] = requests[--request_count];
			} else {
				i++;
			}
		}
		if (accept_pending) {
			accept_pending = false;
			for (size_t i = 0; i < request_count && !go; i++) {
				if (memcmp(requests[i].pub.uuid, accept_uuid, sizeof(accept_uuid)) == 0) {
					chosen = requests[i];
					go = true;
					join_state = IMPLAB_JOIN_JOINING;
				}
			}
		}
		k_mutex_unlock(&lock);
		if (go) {
			join(&chosen);
		}
	}
}

K_THREAD_STACK_DEFINE(nodes_stack, CONFIG_IMPLAB_NODES_BLE_THREAD_STACK);
static struct k_thread nodes_thread_data;

int implab_nodes_ble_start(void)
{
	int err = bt_enable(NULL);

	if (err != 0) {
		LOG_ERR("Bluetooth not started (%d)", err);
		return err;
	}
	bt_le_scan_cb_register(&scan_cb);
	/* Commands: not connectable, every 20-30 ms while one is on the air. */
	err = bt_le_ext_adv_create(BT_LE_ADV_PARAM(BT_LE_ADV_OPT_EXT_ADV, BT_GAP_MS_TO_ADV_INTERVAL(20),
						   BT_GAP_MS_TO_ADV_INTERVAL(30), NULL),
				   NULL, &cmd_adv);
	if (err != 0) {
		LOG_ERR("no advertising for commands (%d)", err);
		cmd_adv = NULL;
	}
	k_thread_create(&nodes_thread_data, nodes_stack, K_THREAD_STACK_SIZEOF(nodes_stack), nodes_thread, NULL,
			NULL, NULL, K_PRIO_PREEMPT(8), 0, K_NO_WAIT);
	k_thread_name_set(&nodes_thread_data, "implab_nodes");
	err = scan_start();
	if (err != 0) {
		LOG_ERR("listening for nodes failed (%d)", err);
	}
	return err;
}

void implab_nodes_ble_join_open(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	request_count = 0;
	join_state = IMPLAB_JOIN_OPEN;
	join_error = IMPLAB_ERROR_NONE;
	window_end_ms = k_uptime_get() + IMPLAB_NODES_BLE_JOIN_WINDOW_S * 1000;
	k_mutex_unlock(&lock);
}

void implab_nodes_ble_join_close(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	if (join_state != IMPLAB_JOIN_JOINING) {
		join_state = IMPLAB_JOIN_CLOSED;
	}
	request_count = 0;
	k_mutex_unlock(&lock);
}

uint32_t implab_nodes_ble_join_left_s(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	int64_t left_ms = join_state == IMPLAB_JOIN_OPEN ? window_end_ms - k_uptime_get() : 0;

	k_mutex_unlock(&lock);
	return left_ms > 0 ? (uint32_t)((left_ms + 999) / 1000) : 0;
}

size_t implab_nodes_ble_join_requests(struct implab_join_request *out, size_t max)
{
	k_mutex_lock(&lock, K_FOREVER);
	size_t n = MIN(max, request_count);

	for (size_t i = 0; i < n; i++) {
		out[i] = requests[i].pub;
	}
	k_mutex_unlock(&lock);
	return n;
}

int implab_nodes_ble_join_accept(const uint8_t *uuid)
{
	int ret = -ENOENT;

	k_mutex_lock(&lock, K_FOREVER);
	if (join_state != IMPLAB_JOIN_OPEN) {
		ret = -EBUSY;
	} else {
		for (size_t i = 0; i < request_count; i++) {
			if (memcmp(requests[i].pub.uuid, uuid, IMPLAB_IMPTALK_UUID_LEN) == 0) {
				memcpy(accept_uuid, uuid, sizeof(accept_uuid));
				accept_pending = true;
				ret = 0;
			}
		}
	}
	k_mutex_unlock(&lock);
	return ret;
}

enum implab_join_state implab_nodes_ble_join_state(uint16_t *node_id)
{
	k_mutex_lock(&lock, K_FOREVER);
	enum implab_join_state s = join_state;

	if (node_id != NULL) {
		*node_id = joined_id;
	}
	k_mutex_unlock(&lock);
	return s;
}

uint16_t implab_nodes_ble_join_error(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	uint16_t e = join_state == IMPLAB_JOIN_FAILED ? join_error : IMPLAB_ERROR_NONE;

	k_mutex_unlock(&lock);
	return e;
}

int implab_nodes_ble_last(uint16_t node_id, struct implab_node_last *last)
{
	int ret = -ENOENT;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < CONFIG_IMPLAB_NODES_MAX; i++) {
		if (lasts[i].id == node_id && node_id != 0) {
			*last = lasts[i].last;
			ret = 0;
		}
	}
	k_mutex_unlock(&lock);
	return ret;
}

bool implab_nodes_ble_is_active(uint16_t node_id)
{
	struct implab_node_last last;

	return implab_nodes_ble_last(node_id, &last) == 0 &&
	       k_uptime_get() - last.uptime_ms <= (int64_t)implab_nodes_silent_ms(node_id);
}

size_t implab_nodes_ble_active(void)
{
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t active = 0;

	for (size_t k = 0; k < known; k++) {
		active += implab_nodes_ble_is_active(ids[k]) ? 1 : 0;
	}
	return active;
}
