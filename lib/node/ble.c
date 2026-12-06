/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ImpTalk over BLE for a node (transport.h, include/implab/imptalk_ble.h):
 * - joining: connectable extended advertising with the join request; the nexus connects, reads JOIN_INFO
 *   and writes JOIN_SET, then disconnects;
 * - messages: non-connectable extended advertising, the current message repeated until the next one, or until
 *   the nexus acknowledged it;
 * - the receive window: a passive scan for the nexus's answer (a command or an acknowledgement) in its own
 *   advertising, which may hold answers for several nodes (one ImpTalk entry, a message each).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <implab/imptalk.h>
#include <implab/imptalk_ble.h>

#include "transport.h"

LOG_MODULE_DECLARE(implab_node, LOG_LEVEL_INF);

static const uint8_t *join_info;
static size_t join_info_len;
static uint8_t *join_set;
static K_SEM_DEFINE(joined_sem, 0, 1);
static K_SEM_DEFINE(disconnected_sem, 0, 1);
static struct bt_le_ext_adv *adv; /* of the messages, made at the first one */
static bool adv_started;

/* The ImpTalk entry (Service Data of the service UUID) with one message. */
static uint8_t adv_data[IMPLAB_IMPTALK_BLE_NODE_DATA_MAX];
static struct bt_data ad[] = {
	BT_DATA(BT_DATA_SVC_DATA128, adv_data, 0),
};

static int set_message(const uint8_t *msg, size_t len)
{
	size_t used = 0;
	int err = implab_imptalk_ble_add(adv_data, sizeof(adv_data), &used, msg, len);

	if (err != 0) {
		return -EMSGSIZE;
	}
	ad[0].data_len = (uint8_t)used;
	return 0;
}

/* JOIN_INFO: our public key, node_uuid and list of quantities (lib/node/node.c). */
static ssize_t read_join_info(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf, uint16_t len,
			      uint16_t offset)
{
	if (join_info == NULL) {
		return BT_GATT_ERR(BT_ATT_ERR_READ_NOT_PERMITTED); /* not joining now */
	}
	return bt_gatt_attr_read(conn, attr, buf, len, offset, join_info, join_info_len);
}

/*
 * JOIN_SET: the nexus's public key and our node_id. Only copied here (Bluetooth receive thread, small
 * stack); node.c works out the key and writes it to flash.
 */
static ssize_t write_join_set(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
			      uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);
	if (join_set == NULL || offset != 0 || len != IMPLAB_IMPTALK_BLE_JOIN_SET_LEN) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}
	memcpy(join_set, buf, len);
	k_sem_give(&joined_sem);
	return len;
}

BT_GATT_SERVICE_DEFINE(imptalk_svc, BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_128(IMPLAB_IMPTALK_BLE_SERVICE_VAL)),
		       BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(IMPLAB_IMPTALK_BLE_JOIN_INFO_VAL), BT_GATT_CHRC_READ,
					      BT_GATT_PERM_READ, read_join_info, NULL, NULL),
		       BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(IMPLAB_IMPTALK_BLE_JOIN_SET_VAL), BT_GATT_CHRC_WRITE,
					      BT_GATT_PERM_WRITE, NULL, write_join_set, NULL), );

static void on_disconnected(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(conn);
	LOG_INF("disconnected (0x%02x)", reason);
	k_sem_give(&disconnected_sem);
}

BT_CONN_CB_DEFINE(conn_cb) = {
	.disconnected = on_disconnected,
};

int node_transport_start(void)
{
	return bt_enable(NULL);
}

int node_transport_join(const uint8_t *request, size_t request_len, const uint8_t *info, size_t info_len,
			uint8_t *set, size_t set_len)
{
	/* Connectable, so the nexus can connect for the key exchange. */
	const struct bt_le_adv_param param = BT_LE_ADV_PARAM_INIT(BT_LE_ADV_OPT_EXT_ADV | BT_LE_ADV_OPT_CONN,
								 BT_GAP_ADV_FAST_INT_MIN_2, BT_GAP_ADV_FAST_INT_MAX_2, NULL);
	struct bt_le_ext_adv *join_adv;
	int err;

	if (info_len > IMPLAB_IMPTALK_BLE_JOIN_INFO_MAX || set_len != IMPLAB_IMPTALK_BLE_JOIN_SET_LEN) {
		return -EINVAL;
	}
	err = set_message(request, request_len);
	if (err == 0) {
		err = bt_le_ext_adv_create(&param, NULL, &join_adv);
	}
	if (err != 0) {
		LOG_ERR("join request not sent (%d)", err);
		return err;
	}
	join_info = info;
	join_info_len = info_len;
	join_set = set;
	k_sem_reset(&joined_sem);
	k_sem_reset(&disconnected_sem);
	err = bt_le_ext_adv_set_data(join_adv, ad, ARRAY_SIZE(ad), NULL, 0);
	if (err == 0) {
		err = bt_le_ext_adv_start(join_adv, BT_LE_EXT_ADV_START_DEFAULT);
	}
	if (err == 0) {
		k_sem_take(&joined_sem, K_FOREVER);
		/* The nexus disconnects after the key exchange. */
		k_sem_take(&disconnected_sem, K_SECONDS(10));
	} else {
		LOG_ERR("join request not sent (%d)", err);
	}
	bt_le_ext_adv_stop(join_adv);
	bt_le_ext_adv_delete(join_adv);
	join_info = NULL;
	join_set = NULL;
	return err;
}

int node_transport_send(const uint8_t *msg, size_t len)
{
	const struct bt_le_adv_param param = BT_LE_ADV_PARAM_INIT(BT_LE_ADV_OPT_EXT_ADV, BT_GAP_ADV_FAST_INT_MIN_2,
								 BT_GAP_ADV_FAST_INT_MAX_2, NULL);
	int err;

	if (adv == NULL) {
		err = bt_le_ext_adv_create(&param, NULL, &adv);
		if (err != 0) {
			adv = NULL;
			LOG_ERR("cannot send messages (%d)", err);
			return err;
		}
	}
	err = set_message(msg, len);
	if (err == 0) {
		err = bt_le_ext_adv_set_data(adv, ad, ARRAY_SIZE(ad), NULL, 0);
	}
	if (err == 0 && !adv_started) {
		err = bt_le_ext_adv_start(adv, BT_LE_EXT_ADV_START_DEFAULT);
		adv_started = err == 0;
	}
	return err;
}

void node_transport_stop(void)
{
	if (adv != NULL && adv_started) {
		bt_le_ext_adv_stop(adv);
		adv_started = false;
	}
}

/* ---- the receive window ---- */

/* An answer heard (copied in the Bluetooth thread, handled by node.c). */
struct heard {
	int8_t rssi;
	uint8_t len;
	uint8_t msg[IMPLAB_IMPTALK_COMMAND_LEN];
};
K_MSGQ_DEFINE(command_queue, sizeof(struct heard), 1, 4);
static uint16_t listening_for;

static bool find_command(struct bt_data *d, void *user)
{
	struct heard *h = user;
	const uint8_t *msg;
	size_t len, pos = 0;
	uint16_t id;

	if (d->type != BT_DATA_SVC_DATA128) {
		return true;
	}
	/* Only answers for this node (the others are other nodes'); their signature is checked by node.c. */
	while (implab_imptalk_ble_next(d->data, d->data_len, &pos, &msg, &len) == 1) {
		int type = implab_imptalk_type(msg, len);

		if ((type == IMPLAB_IMPTALK_COMMAND || type == IMPLAB_IMPTALK_ACK) && len <= sizeof(h->msg) &&
		    implab_imptalk_node_id(msg, len, &id) == 0 && id == listening_for) {
			memcpy(h->msg, msg, len);
			h->len = (uint8_t)len;
			k_msgq_put(&command_queue, h, K_NO_WAIT);
			return false;
		}
	}
	return true;
}

static void on_scan(const struct bt_le_scan_recv_info *info, struct net_buf_simple *buf)
{
	struct heard h = {.rssi = info->rssi};

	bt_data_parse(buf, find_command, &h);
}

static struct bt_le_scan_cb scan_cb = {.recv = on_scan};

bool node_transport_listen(uint16_t node_id, k_timeout_t window, uint8_t *msg, size_t size, size_t *len,
			   int8_t *rssi)
{
	/* Continuous (window = interval), passive. */
	struct bt_le_scan_param param = {
		.type = BT_LE_SCAN_TYPE_PASSIVE,
		.options = BT_LE_SCAN_OPT_NONE,
		.interval = BT_GAP_SCAN_FAST_WINDOW,
		.window = BT_GAP_SCAN_FAST_WINDOW,
	};
	static bool registered;
	struct heard h;

	if (size < sizeof(h.msg)) {
		return false;
	}
	if (!registered) {
		bt_le_scan_cb_register(&scan_cb);
		registered = true;
	}
	listening_for = node_id;
	k_msgq_purge(&command_queue);
	if (bt_le_scan_start(&param, NULL) != 0) {
		return false;
	}
	bool got = k_msgq_get(&command_queue, &h, window) == 0;

	bt_le_scan_stop();
	if (got) {
		memcpy(msg, h.msg, h.len);
		*len = h.len;
		*rssi = h.rssi;
	}
	return got;
}
