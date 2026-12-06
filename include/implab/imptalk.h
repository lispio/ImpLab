/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ImpTalk: messages between nodes and the nexus. The specification, with test vectors: doc/imptalk.en.md (what
 * follows is the same layout, kept here for the code; the specification decides).
 *
 * The format does not depend on the transport (BLE extended advertising now, LoRa later) and is small
 * enough for each: a readings message is at most 51 bytes (LoRa SF12/125 kHz carries 51). Little endian.
 *
 *   readings (node -> nexus), signed with the key agreed when the node joined:
 *     0  version (1)          1  type (1 = readings)     2  node_id (2)      4  counter (4)
 *     8  age_s (2): seconds since the measurement (the node has no clock; the nexus works out the time)
 *     10 count (1), then count x { sensor (1), quantity (1), value (4, scaled integer of lib/value) }
 *     .. tag (2), MAC (8): HMAC-SHA256 of everything before it, cut to 8 bytes
 *
 *   join request (node -> nexus, while the node has no key): version, type (2), node_uuid (16), length of the
 *     node type code (1), the code (1..IMPLAB_IMPTALK_NODE_TYPE_MAX, e.g. "IL-TH1"). Not signed (no key yet): the
 *     code is a label for the join list, the node_uuid shows which node it is.
 *
 *   command (nexus -> node, in the node's receive window after its message), signed with the same key:
 *     0  version   1  type (3)   2  node_id (2)   4  counter (4): the nexus's own counter for this node
 *     8  command (1, enum implab_imptalk_command_code)   9  argument (4, int32)   13 tag (2)   15 MAC (8)
 *     = 23 bytes
 *
 *   status (node -> nexus, the answer to every command, instead of the next readings):
 *     0  version   1  type (4)   2  node_id (2)   4  counter (4): the node's counter, as in readings
 *     8  counter of the command answered (4)   12 result (2: 0 = done, else an error code, errors.h)
 *     14 firmware version (4: major, minor, patch, tweak)   18 uptime_s (4)   22 interval_s (2)
 *     24 power (1, enum implab_imptalk_power)   25 battery_mv (2, 0 = none)
 *     27 RSSI of the command as the node heard it (1, int8 dBm)   28 current error (2)   30 tag (2)   32 MAC (8)
 *     = 40 bytes
 *
 *   acknowledgement (nexus -> node, in the node's receive window after its message), signed with the same key:
 *     0  version   1  type (6)   2  node_id (2)   4  counter of the message acknowledged (4)
 *     8  RSSI of that message as the nexus heard it (1, int8 dBm)   9  tag (2)   11 MAC (8)   = 19 bytes
 *     It needs no counter of its own: it is valid only for the node's current message, whose counter never comes
 *     again, so a recorded acknowledgement fits no later message (and the node writes nothing to flash for it).
 *     A command in the window also acknowledges the message. Several acknowledgements (for several nodes) and a
 *     command may share one transmission of the nexus (the transport decides, e.g. BLE: one entry each).
 *
 *   events (node -> nexus, from the node's queue before the next readings, a critical one at once), signed and
 *   acknowledged:
 *     0  version   1  type (5)   2  node_id (2)   4  counter (4)   8  age_s (2): seconds since the oldest entry
 *     10 priority (1, enum implab_imptalk_priority)   11 count (1, 1..IMPLAB_IMPTALK_MAX_EVENTS)
 *     12 count x { code (2, a result code of errors.h), flags (1, IMPLAB_IMPTALK_EVENT_ENDED), argument (4, int32,
 *        meaning by the code) }   then tag (2), MAC (8): at most 50 bytes. All entries of one message have its
 *     priority. A state with a beginning and an end (e.g. too hot) has the same code twice, the end with the flag.
 *
 *   node information (node -> nexus, after joining and at every start, before the readings), signed with the same
 *   key and acknowledged, in parts (one message each, at most IMPLAB_IMPTALK_INFO_PARTS_MAX):
 *     0  version   1  type (7)   2  node_id (2)   4  counter (4)   8  part (1, from 0)   9  parts (1)
 *     10 data (1..IMPLAB_IMPTALK_INFO_PART_DATA)   then tag (2), MAC (8): at most 51 bytes
 *     The data of all parts in order is one list of fields: key (1), length (1), value. Unknown keys are skipped,
 *     so fields can be added without another layout. Keys (enum implab_imptalk_info_key): firmware version (4),
 *     node type code (text), board (text), link (text, e.g. "BLE"), power (1, enum implab_imptalk_power, and
 *     battery_mv 2), readings interval (2, seconds), description (text), build (text, e.g. the git identifier
 *     "0123456789ab-dirty"). Texts: letters, digits, space and _ . - / + ( ) %.
 *
 *   join information (node -> nexus while joining, read by the nexus; no message of its own on the air):
 *     0  version (1)   1  number of message types the node sends (1, 1..IMPLAB_IMPTALK_JOIN_TYPES_MAX)
 *     2  the types (1 each)   then public key (32), node_uuid (16), list of quantities (text, up to
 *     IMPLAB_IMPTALK_LIST_MAX). The nexus accepts from the node only the types it named here.
 *
 * The tag (2 bytes before the MAC) tells whose a message is: the first bytes of an HMAC of "implab imptalk
 * tag" with the pair's key, so every node and nexus pair has its own. It is public and no protection: the
 * MAC is. A message with another tag (a node of another nexus nearby with the same node_id) is passed over
 * quietly (-EXDEV); one with our tag and a wrong MAC is changed or forged (-EBADMSG). The join request has
 * no tag (no key yet).
 *
 * The type is signed with the rest, so a message cannot be passed off as one of another type. The node
 * takes a command only with a higher counter than the last one it took (kept in flash); the same counter
 * again (its answer was lost) gets the same answer without doing the command twice.
 *
 * An error of a sensor is one more entry in the readings: quantity IMPLAB_IMPTALK_ERROR_QUANTITY (255) of
 * that sensor with the error code as value (include/implab/errors.h), in every message while the error
 * lasts; no such entry = no error. So the error is signed like the readings and needs no other message.
 *
 * The counter grows with every message and is kept by the node across restarts; the nexus accepts a
 * message only with a higher counter than the last one (no replay of recorded messages). Sensor and
 * quantity numbers refer to the node's list of sensors, sent once when it joins.
 *
 * Key: each side makes an X25519 key pair for the join, they exchange the public keys, and
 * implab_imptalk_derive_key() gives both the same 32-byte key (HKDF-SHA256 over the shared secret, salt
 * node_uuid, info "implab imptalk v1" + both public keys). The private keys are not kept.
 */

#ifndef IMPLAB_IMPTALK_H_
#define IMPLAB_IMPTALK_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/errors.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMPLAB_IMPTALK_VERSION    1
#define IMPLAB_IMPTALK_MAX_VALUES 5
#define IMPLAB_IMPTALK_MAC_LEN    8
#define IMPLAB_IMPTALK_TAG_LEN    2
#define IMPLAB_IMPTALK_KEY_LEN    32
#define IMPLAB_IMPTALK_UUID_LEN   16
#define IMPLAB_IMPTALK_PUBKEY_LEN 32
/** Most message types a node can name when joining, and the longest list of quantities. */
#define IMPLAB_IMPTALK_JOIN_TYPES_MAX 8
#define IMPLAB_IMPTALK_LIST_MAX       160

/** Longest readings message (with IMPLAB_IMPTALK_MAX_VALUES values). */
#define IMPLAB_IMPTALK_READINGS_MAX (11 + IMPLAB_IMPTALK_MAX_VALUES * 6 + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN)
/** Longest node type code (doc/devices.en.md, "Node types and their names"). */
#define IMPLAB_IMPTALK_NODE_TYPE_MAX 16
/** Longest join request (with the longest node type code). */
#define IMPLAB_IMPTALK_JOIN_LEN (3 + IMPLAB_IMPTALK_UUID_LEN + IMPLAB_IMPTALK_NODE_TYPE_MAX)
/** Length of a command and of a status message. */
#define IMPLAB_IMPTALK_COMMAND_LEN 23
#define IMPLAB_IMPTALK_STATUS_LEN  40
/** Most entries in one events message. */
#define IMPLAB_IMPTALK_MAX_EVENTS 4
/** Flag of an event entry: the state it names has ended (the same code as its beginning). */
#define IMPLAB_IMPTALK_EVENT_ENDED 0x01

/** Length of an acknowledgement. */
#define IMPLAB_IMPTALK_ACK_LEN 19
/** Node information: data per part, most parts, longest list of fields, longest texts. */
#define IMPLAB_IMPTALK_INFO_PART_DATA   31
#define IMPLAB_IMPTALK_INFO_PARTS_MAX   6
#define IMPLAB_IMPTALK_INFO_MAX         (IMPLAB_IMPTALK_INFO_PART_DATA * IMPLAB_IMPTALK_INFO_PARTS_MAX)
#define IMPLAB_IMPTALK_BOARD_MAX        24
#define IMPLAB_IMPTALK_LINK_MAX         8
#define IMPLAB_IMPTALK_DESCRIPTION_MAX  64
#define IMPLAB_IMPTALK_BUILD_MAX        40
/** Longest join information. */
#define IMPLAB_IMPTALK_JOIN_INFO_MAX                                                                               \
	(2 + IMPLAB_IMPTALK_JOIN_TYPES_MAX + IMPLAB_IMPTALK_PUBKEY_LEN + IMPLAB_IMPTALK_UUID_LEN + IMPLAB_IMPTALK_LIST_MAX)

enum implab_imptalk_type {
	IMPLAB_IMPTALK_READINGS = 1,
	IMPLAB_IMPTALK_JOIN_REQUEST = 2,
	IMPLAB_IMPTALK_COMMAND = 3,
	IMPLAB_IMPTALK_STATUS = 4,
	IMPLAB_IMPTALK_EVENTS = 5,
	IMPLAB_IMPTALK_ACK = 6,
	IMPLAB_IMPTALK_NODE_INFO = 7,
};

/** Priority of an events message: the node sends the higher ones first. */
enum implab_imptalk_priority {
	IMPLAB_IMPTALK_PRIORITY_NORMAL = 0,
	IMPLAB_IMPTALK_PRIORITY_HIGH = 1,
	IMPLAB_IMPTALK_PRIORITY_CRITICAL = 2,
};

/** Fields of the node information (keys of its list). */
enum implab_imptalk_info_key {
	IMPLAB_IMPTALK_INFO_FIRMWARE = 1,
	IMPLAB_IMPTALK_INFO_TYPE = 2,
	IMPLAB_IMPTALK_INFO_BOARD = 3,
	IMPLAB_IMPTALK_INFO_LINK = 4,
	IMPLAB_IMPTALK_INFO_POWER = 5,
	IMPLAB_IMPTALK_INFO_INTERVAL = 6,
	IMPLAB_IMPTALK_INFO_DESCRIPTION = 7,
	IMPLAB_IMPTALK_INFO_BUILD = 8,
};

/** Commands to a node (doc/devices.en.md, "Commands to a node"). */
enum implab_imptalk_command_code {
	IMPLAB_IMPTALK_CMD_PING = 1,         /**< answer with the status */
	IMPLAB_IMPTALK_CMD_SET_INTERVAL = 2, /**< argument: seconds between readings messages */
	IMPLAB_IMPTALK_CMD_FORGET = 3,       /**< answer, clear the key and ask to join again */
};

/** Name of a command in events and on the screen ("ping"), "?" for an unknown one. */
static inline const char *implab_imptalk_command_name(uint8_t code)
{
	switch (code) {
	case IMPLAB_IMPTALK_CMD_PING:
		return "ping";
	case IMPLAB_IMPTALK_CMD_SET_INTERVAL:
		return "set_interval";
	case IMPLAB_IMPTALK_CMD_FORGET:
		return "forget";
	default:
		return "?";
	}
}

enum implab_imptalk_power {
	IMPLAB_IMPTALK_POWER_MAINS = 0,
	IMPLAB_IMPTALK_POWER_BATTERY = 1,
};

struct implab_imptalk_command {
	uint16_t node_id;
	uint32_t counter;
	uint8_t code; /**< enum implab_imptalk_command_code */
	int32_t arg;
};

struct implab_imptalk_status {
	uint16_t node_id;
	uint32_t counter;     /**< the node's counter, as in readings */
	uint32_t cmd_counter; /**< the command answered */
	uint16_t result;      /**< 0 = done, else an error code (include/implab/errors.h; E3401, E3402, E2201) */
	uint8_t firmware[4];  /**< major, minor, patch, tweak */
	uint32_t uptime_s;
	uint16_t interval_s;
	uint8_t power;        /**< enum implab_imptalk_power */
	uint16_t battery_mv;  /**< 0 = no battery measurement */
	int8_t rssi;          /**< of the command, as the node heard it */
	uint16_t error;       /**< current sensor error (include/implab/errors.h), 0 = none */
};

struct implab_imptalk_ack {
	uint16_t node_id;
	uint32_t counter; /**< of the message acknowledged */
	int8_t rssi;      /**< of that message, as the nexus heard it */
};

struct implab_imptalk_event {
	uint16_t code;  /**< include/implab/errors.h (also a node type's own codes) */
	uint8_t flags;  /**< IMPLAB_IMPTALK_EVENT_ENDED */
	int32_t arg;    /**< meaning by the code */
};

struct implab_imptalk_events {
	uint16_t node_id;
	uint32_t counter;
	uint16_t age_s;   /**< seconds since the oldest entry happened */
	uint8_t priority; /**< enum implab_imptalk_priority */
	uint8_t count;
	struct implab_imptalk_event events[IMPLAB_IMPTALK_MAX_EVENTS];
};

/** What a node tells about itself (the node information). */
struct implab_imptalk_node_info {
	uint8_t firmware[4]; /**< major, minor, patch, tweak */
	char type[IMPLAB_IMPTALK_NODE_TYPE_MAX + 1];
	char board[IMPLAB_IMPTALK_BOARD_MAX + 1];
	char link[IMPLAB_IMPTALK_LINK_MAX + 1];
	uint8_t power;       /**< enum implab_imptalk_power */
	uint16_t battery_mv; /**< at the start, 0 = none */
	uint16_t interval_s; /**< seconds between readings messages */
	char description[IMPLAB_IMPTALK_DESCRIPTION_MAX + 1]; /**< "" = none */
	char build[IMPLAB_IMPTALK_BUILD_MAX + 1];             /**< e.g. the git identifier, "" = none */
};

/** One part of the node information. */
struct implab_imptalk_info_part {
	uint16_t node_id;
	uint32_t counter;
	uint8_t part;  /**< from 0 */
	uint8_t parts; /**< 1..IMPLAB_IMPTALK_INFO_PARTS_MAX */
	uint8_t len;   /**< of data, 1..IMPLAB_IMPTALK_INFO_PART_DATA */
	uint8_t data[IMPLAB_IMPTALK_INFO_PART_DATA];
};

struct implab_imptalk_join_info {
	uint8_t version;
	uint8_t type_count;
	uint8_t types[IMPLAB_IMPTALK_JOIN_TYPES_MAX]; /**< enum implab_imptalk_type the node sends */
	uint8_t public_key[IMPLAB_IMPTALK_PUBKEY_LEN];
	uint8_t node_uuid[IMPLAB_IMPTALK_UUID_LEN];
	const char *list; /**< the list of quantities (not NUL-terminated): in the buffer read, on decoding */
	size_t list_len;
};

/** Quantity number of an error entry in a readings message (see above). */
#define IMPLAB_IMPTALK_ERROR_QUANTITY 255


struct implab_imptalk_value {
	uint8_t sensor;   /**< index in the node's list of sensors */
	uint8_t quantity; /**< index of the quantity of that sensor */
	int32_t value;    /**< scaled integer; the decimals come with the node's list of sensors */
};

struct implab_imptalk_readings {
	uint16_t node_id;
	uint32_t counter;
	uint16_t age_s;
	uint8_t count;
	struct implab_imptalk_value values[IMPLAB_IMPTALK_MAX_VALUES];
};

/** @return the type of a message (enum implab_imptalk_type), or -EINVAL if it is not an ImpTalk message. */
int implab_imptalk_type(const uint8_t *msg, size_t len);

/**
 * node_id of a readings, command or status message, read before it is checked (to find the key).
 * @return 0 or -EINVAL.
 */
int implab_imptalk_node_id(const uint8_t *msg, size_t len, uint16_t *node_id);

/** Write and sign a readings message. @return its length, -EINVAL (count), -ENOSPC or -EIO (crypto). */
int implab_imptalk_readings_encode(const struct implab_imptalk_readings *r, const uint8_t *key, uint8_t *buf,
				    size_t size);

/** The tag of the pair with @p key (see above) into @p tag (IMPLAB_IMPTALK_TAG_LEN bytes). @return 0 or -EIO. */
int implab_imptalk_tag(const uint8_t *key, uint8_t *tag);

/**
 * Check and read a readings message.
 * @return 0, -EINVAL (not a readings message, wrong length or count), -EXDEV (another pair's tag: not ours),
 *         -EBADMSG (our tag, a wrong signature: changed, damaged or forged), -EIO (crypto).
 */
int implab_imptalk_readings_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				    struct implab_imptalk_readings *r);

/** Write and sign a command. @return its length (IMPLAB_IMPTALK_COMMAND_LEN), -ENOSPC or -EIO. */
int implab_imptalk_command_encode(const struct implab_imptalk_command *c, const uint8_t *key, uint8_t *buf,
				   size_t size);

/** Check and read a command. @return 0, -EINVAL (not a command), -EXDEV (not ours), -EBADMSG (signature), -EIO. */
int implab_imptalk_command_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				   struct implab_imptalk_command *c);

/** Write and sign a status message. @return its length (IMPLAB_IMPTALK_STATUS_LEN), -ENOSPC or -EIO. */
int implab_imptalk_status_encode(const struct implab_imptalk_status *s, const uint8_t *key, uint8_t *buf,
				  size_t size);

/** Check and read a status message. @return 0, -EINVAL (not a status), -EXDEV (not ours), -EBADMSG, -EIO. */
int implab_imptalk_status_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				  struct implab_imptalk_status *s);

/** Write and sign an events message. @return its length, -EINVAL (count, priority), -ENOSPC or -EIO. */
int implab_imptalk_events_encode(const struct implab_imptalk_events *e, const uint8_t *key, uint8_t *buf, size_t size);

/** Check and read an events message. @return 0, -EINVAL (not one), -EXDEV (not ours), -EBADMSG (signature), -EIO. */
int implab_imptalk_events_decode(const uint8_t *msg, size_t len, const uint8_t *key, struct implab_imptalk_events *e);

/** Write and sign an acknowledgement. @return its length (IMPLAB_IMPTALK_ACK_LEN), -EINVAL, -ENOSPC or -EIO. */
int implab_imptalk_ack_encode(const struct implab_imptalk_ack *a, const uint8_t *key, uint8_t *buf, size_t size);

/** Check and read an acknowledgement. @return 0, -EINVAL (not one), -EXDEV (not ours), -EBADMSG (signature), -EIO. */
int implab_imptalk_ack_decode(const uint8_t *msg, size_t len, const uint8_t *key, struct implab_imptalk_ack *a);

/**
 * The list of fields of @p info into @p stream (every field; the description and the build only when given).
 * @return its length, -EINVAL (a text that is not allowed, a type code that is not valid) or -ENOSPC.
 */
int implab_imptalk_node_info_write(const struct implab_imptalk_node_info *info, uint8_t *stream, size_t size);

/**
 * Read a list of fields into @p info (fields missing stay 0 or ""; unknown keys are skipped).
 * @return 0, or -EINVAL (a field cut short, a value of the wrong size, a text or type code not allowed, no type).
 */
int implab_imptalk_node_info_read(const uint8_t *stream, size_t len, struct implab_imptalk_node_info *info);

/** Write and sign one part. @return its length, -EINVAL (part, parts, len) or -ENOSPC or -EIO. */
int implab_imptalk_info_part_encode(const struct implab_imptalk_info_part *p, const uint8_t *key, uint8_t *buf,
				     size_t size);

/** Check and read one part. @return 0, -EINVAL (not one), -EXDEV (not ours), -EBADMSG (signature), -EIO. */
int implab_imptalk_info_part_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				     struct implab_imptalk_info_part *p);

/** Write the join information (version set here). @return its length, -EINVAL (types, list) or -ENOSPC. */
int implab_imptalk_join_info_encode(const struct implab_imptalk_join_info *info, uint8_t *buf, size_t size);

/**
 * Read join information; @p info->list points into @p data.
 * @return 0, -EINVAL (too short, other version, no or too many types, no list or too long a list).
 */
int implab_imptalk_join_info_decode(const uint8_t *data, size_t len, struct implab_imptalk_join_info *info);

/** @return true if @p info names @p type among the types the node sends. */
bool implab_imptalk_join_info_sends(const struct implab_imptalk_join_info *info, uint8_t type);

/**
 * @return true if @p code is a node type code: the author (2-6 capital letters), -, then capital letters, digits,
 *         - or _, at most IMPLAB_IMPTALK_NODE_TYPE_MAX characters in all (doc/devices.en.md, "Node types").
 */
bool implab_imptalk_node_type_valid(const char *code);

/** Write a join request with @p node_type (a valid code). @return its length, -EINVAL or -ENOSPC. */
int implab_imptalk_join_encode(const uint8_t *node_uuid, const char *node_type, uint8_t *buf, size_t size);

/**
 * Read a join request; @p node_type (IMPLAB_IMPTALK_NODE_TYPE_MAX + 1 bytes) gets the code, NUL-terminated.
 * @return 0, or -EINVAL (not a join request, or the code is not valid).
 */
int implab_imptalk_join_decode(const uint8_t *msg, size_t len, uint8_t *node_uuid, char *node_type);

/** New X25519 key pair for a join (32-byte private and public key). @return 0 or -EIO. */
int implab_imptalk_keypair(uint8_t *private_key, uint8_t *public_key);

/**
 * The key both sides agree on: from the own private key and the other side's public key; @p nexus_pub
 * and @p node_pub are the two public keys in this order on both sides.
 * @return 0 or -EIO (e.g. an invalid public key).
 */
int implab_imptalk_derive_key(const uint8_t *private_key, const uint8_t *peer_pub, const uint8_t *node_uuid,
			       const uint8_t *nexus_pub, const uint8_t *node_pub, uint8_t *key);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_IMPTALK_H_ */
