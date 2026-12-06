/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ImpTalk over BLE (include/implab/imptalk.h, doc/imptalk.en.md, "Links"): what the node and the nexus share.
 *
 * Messages travel in extended advertisements, in one Service Data entry (AD type 0x21, 128-bit UUID) of the
 * ImpTalk service UUID, then the messages, each after one byte of its length:
 *
 *   UUID (16, little endian as on the air) | len (1) | message | len (1) | message ...
 *
 * A node sends one message at a time; the nexus's acknowledgements and commands for several nodes go in its
 * own advertising in one such entry, and a node takes the messages with its node_id. A length of 0 or one past
 * the end makes the rest of the entry damaged (the messages before it are still read: each is signed). A node
 * without a key advertises a join request and is connectable; joined nodes send signed messages, not connectable.
 * The UUID was drawn at random once (UUID version 4, doc/devices.md, "BLE w skrócie") and is fixed: the second
 * group tells the service (0000) and its characteristics apart.
 *
 * Joining (a short connection, the nexus is the central):
 *   1. the nexus reads JOIN_INFO: the join information of include/implab/imptalk.h (version, the message
 *      types the node sends, node public key, node_uuid, list of quantities),
 *   2. the nexus writes JOIN_SET: nexus public key (32) | node_id (2, little endian),
 *   3. both work out the key (implab_imptalk_derive_key()), the nexus disconnects.
 *
 * List of quantities: entries "sensor[:type]/quantity/decimals" separated by ";", e.g.
 * "i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0". The type of
 * a sensor (optional, letters, digits, - and _) is given at its first entry. In readings the sensor number
 * is the place of the sensor name among the distinct names (0, 1, ...) and the quantity number its place
 * among that sensor's entries.
 */

#ifndef IMPLAB_IMPTALK_BLE_H_
#define IMPLAB_IMPTALK_BLE_H_

#include <zephyr/bluetooth/uuid.h>

#include <implab/imptalk.h>

/** Service (also of the Service Data) and characteristics: 9d2c641c-000N-447b-a1c1-5e9bc690641c. */
#define IMPLAB_IMPTALK_BLE_SERVICE_VAL   BT_UUID_128_ENCODE(0x9d2c641c, 0x0000, 0x447b, 0xa1c1, 0x5e9bc690641cULL)
#define IMPLAB_IMPTALK_BLE_JOIN_INFO_VAL BT_UUID_128_ENCODE(0x9d2c641c, 0x0001, 0x447b, 0xa1c1, 0x5e9bc690641cULL)
#define IMPLAB_IMPTALK_BLE_JOIN_SET_VAL  BT_UUID_128_ENCODE(0x9d2c641c, 0x0002, 0x447b, 0xa1c1, 0x5e9bc690641cULL)
#define IMPLAB_IMPTALK_BLE_UUID_LEN      16

/*
 * The most bytes of the entry's data (UUID and messages), so the whole advertisement (with the entry's 2 bytes of
 * length and type) fits 229 B, what a node's scan keeps by default (CONFIG_BT_EXT_SCAN_BUF_SIZE). With the UUID:
 * 8 commands or 10 acknowledgements at once; answers that do not fit wait (the node repeats its message).
 */
#define IMPLAB_IMPTALK_BLE_DATA_MAX 227
/** The entry of a node: the UUID and its one message. */
#define IMPLAB_IMPTALK_BLE_NODE_DATA_MAX (IMPLAB_IMPTALK_BLE_UUID_LEN + 1 + IMPLAB_IMPTALK_READINGS_MAX)

/**
 * Add @p msg to the entry @p data (@p size bytes, @p used of them taken; 0: a new entry, the UUID is put first).
 * @return 0, -EINVAL (no message, or longer than 255 B) or -ENOSPC (no room: @p data is not changed).
 */
int implab_imptalk_ble_add(uint8_t *data, size_t size, size_t *used, const uint8_t *msg, size_t len);

/**
 * The next message of the entry @p data (@p size bytes) from @p pos (0 at first: the UUID is checked).
 * @return 1 with @p msg and @p len set, 0 at the end, -ENOENT (not an ImpTalk entry) or -EINVAL (damaged here).
 */
int implab_imptalk_ble_next(const uint8_t *data, size_t size, size_t *pos, const uint8_t **msg, size_t *len);

/** JOIN_INFO holds the join information of include/implab/imptalk.h. */
#define IMPLAB_IMPTALK_BLE_JOIN_INFO_MAX IMPLAB_IMPTALK_JOIN_INFO_MAX
#define IMPLAB_IMPTALK_BLE_JOIN_SET_LEN (IMPLAB_IMPTALK_PUBKEY_LEN + 2)

#endif /* IMPLAB_IMPTALK_BLE_H_ */
