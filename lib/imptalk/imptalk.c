/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ImpTalk messages and keys (see include/implab/imptalk.h), with PSA Crypto (mbedTLS).
 */

#include <errno.h>
#include <string.h>

#include <psa/crypto.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/toolchain.h>

#include <implab/imptalk.h>

#define HEADER_LEN 11 /* version, type, node_id, counter, age_s, count */
#define INFO       "implab imptalk v1"
#define TAG_INFO   "implab imptalk tag"
/* Fields of a command and of a status, before their tag and MAC. */
#define COMMAND_BODY (IMPLAB_IMPTALK_COMMAND_LEN - IMPLAB_IMPTALK_TAG_LEN - IMPLAB_IMPTALK_MAC_LEN)
#define STATUS_BODY  (IMPLAB_IMPTALK_STATUS_LEN - IMPLAB_IMPTALK_TAG_LEN - IMPLAB_IMPTALK_MAC_LEN)
#define ACK_BODY     (IMPLAB_IMPTALK_ACK_LEN - IMPLAB_IMPTALK_TAG_LEN - IMPLAB_IMPTALK_MAC_LEN)
/* Events: version, type, node_id, counter, age_s, priority, count, then the entries of code, flags, argument. */
#define EVENTS_HEADER 12
#define EVENT_LEN     7
/* A part of the node information: version, type, node_id, counter, part, parts, then the data. */
#define INFO_HEADER 10
/* Join information: version and number of types, then the types, the public key and node_uuid, then the list. */
#define JOIN_INFO_FIXED (2 + IMPLAB_IMPTALK_PUBKEY_LEN + IMPLAB_IMPTALK_UUID_LEN)

int implab_imptalk_type(const uint8_t *msg, size_t len)
{
	if (msg == NULL || len < 2 || msg[0] != IMPLAB_IMPTALK_VERSION) {
		return -EINVAL;
	}
	if ((msg[1] == IMPLAB_IMPTALK_READINGS && len >= HEADER_LEN + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN) ||
	    (msg[1] == IMPLAB_IMPTALK_JOIN_REQUEST && len >= 3 + IMPLAB_IMPTALK_UUID_LEN + 1 &&
	     len <= IMPLAB_IMPTALK_JOIN_LEN) ||
	    (msg[1] == IMPLAB_IMPTALK_COMMAND && len == IMPLAB_IMPTALK_COMMAND_LEN) ||
	    (msg[1] == IMPLAB_IMPTALK_STATUS && len == IMPLAB_IMPTALK_STATUS_LEN) ||
	    (msg[1] == IMPLAB_IMPTALK_ACK && len == IMPLAB_IMPTALK_ACK_LEN) ||
	    (msg[1] == IMPLAB_IMPTALK_EVENTS && len >= EVENTS_HEADER + EVENT_LEN + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN &&
	     len <= EVENTS_HEADER + IMPLAB_IMPTALK_MAX_EVENTS * EVENT_LEN + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN) ||
	    (msg[1] == IMPLAB_IMPTALK_NODE_INFO && len > INFO_HEADER + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN &&
	     len <= INFO_HEADER + IMPLAB_IMPTALK_INFO_PART_DATA + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN)) {
		return msg[1];
	}
	return -EINVAL;
}

int implab_imptalk_node_id(const uint8_t *msg, size_t len, uint16_t *node_id)
{
	int type = implab_imptalk_type(msg, len);

	if (type != IMPLAB_IMPTALK_READINGS && type != IMPLAB_IMPTALK_COMMAND && type != IMPLAB_IMPTALK_STATUS &&
	    type != IMPLAB_IMPTALK_ACK && type != IMPLAB_IMPTALK_NODE_INFO && type != IMPLAB_IMPTALK_EVENTS) {
		return -EINVAL;
	}
	*node_id = sys_get_le16(&msg[2]);
	return 0;
}

/* HMAC-SHA256 of @p data with @p key, the first IMPLAB_IMPTALK_MAC_LEN bytes into @p mac. */
static int mac_of(const uint8_t *key, const uint8_t *data, size_t len, uint8_t *mac)
{
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t id;
	uint8_t full[PSA_HASH_LENGTH(PSA_ALG_SHA_256)];
	size_t out;
	psa_status_t st = psa_crypto_init();

	if (st != PSA_SUCCESS) {
		return -EIO;
	}
	psa_set_key_type(&attr, PSA_KEY_TYPE_HMAC);
	psa_set_key_bits(&attr, IMPLAB_IMPTALK_KEY_LEN * 8);
	psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_MESSAGE);
	psa_set_key_algorithm(&attr, PSA_ALG_HMAC(PSA_ALG_SHA_256));
	if (psa_import_key(&attr, key, IMPLAB_IMPTALK_KEY_LEN, &id) != PSA_SUCCESS) {
		return -EIO;
	}
	st = psa_mac_compute(id, PSA_ALG_HMAC(PSA_ALG_SHA_256), data, len, full, sizeof(full), &out);
	psa_destroy_key(id);
	memcpy(mac, full, IMPLAB_IMPTALK_MAC_LEN);
	memset(full, 0, sizeof(full));
	return st == PSA_SUCCESS ? 0 : -EIO;
}

/* Check the MAC after the first @p body bytes of @p msg, in constant time. @return 0, -EBADMSG or -EIO. */
static int mac_check(const uint8_t *key, const uint8_t *msg, size_t body)
{
	uint8_t mac[IMPLAB_IMPTALK_MAC_LEN];
	uint8_t diff = 0;

	if (mac_of(key, msg, body, mac) != 0) {
		return -EIO;
	}
	/* Constant time, so the time taken does not tell how many bytes matched. */
	for (size_t i = 0; i < IMPLAB_IMPTALK_MAC_LEN; i++) {
		diff |= mac[i] ^ msg[body + i];
	}
	return diff == 0 ? 0 : -EBADMSG;
}

int implab_imptalk_tag(const uint8_t *key, uint8_t *tag)
{
	uint8_t mac[IMPLAB_IMPTALK_MAC_LEN];

	if (key == NULL || tag == NULL || mac_of(key, (const uint8_t *)TAG_INFO, strlen(TAG_INFO), mac) != 0) {
		return -EIO;
	}
	memcpy(tag, mac, IMPLAB_IMPTALK_TAG_LEN);
	return 0;
}

/* After the first @p body bytes of @p buf: the tag of @p key, then the MAC of everything before it. @return the length. */
static int seal(const uint8_t *key, uint8_t *buf, size_t body)
{
	if (implab_imptalk_tag(key, &buf[body]) != 0 ||
	    mac_of(key, buf, body + IMPLAB_IMPTALK_TAG_LEN, &buf[body + IMPLAB_IMPTALK_TAG_LEN]) != 0) {
		return -EIO;
	}
	return (int)(body + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN);
}

/*
 * The tag and the MAC after the first @p body bytes of @p msg. @return 0, -EXDEV (another tag: a message of
 * another nexus's node, not ours), -EBADMSG (our tag, a wrong signature: changed or forged) or -EIO.
 */
static int open_msg(const uint8_t *key, const uint8_t *msg, size_t body)
{
	uint8_t tag[IMPLAB_IMPTALK_TAG_LEN];

	if (implab_imptalk_tag(key, tag) != 0) {
		return -EIO;
	}
	if (memcmp(tag, &msg[body], sizeof(tag)) != 0) {
		return -EXDEV; /* the tag is public: no need for constant time */
	}
	return mac_check(key, msg, body + IMPLAB_IMPTALK_TAG_LEN);
}

int implab_imptalk_readings_encode(const struct implab_imptalk_readings *r, const uint8_t *key, uint8_t *buf,
				    size_t size)
{
	if (r == NULL || key == NULL || buf == NULL || r->count > IMPLAB_IMPTALK_MAX_VALUES) {
		return -EINVAL;
	}
	size_t len = HEADER_LEN + r->count * 6;

	if (size < len + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN) {
		return -ENOSPC;
	}
	buf[0] = IMPLAB_IMPTALK_VERSION;
	buf[1] = IMPLAB_IMPTALK_READINGS;
	sys_put_le16(r->node_id, &buf[2]);
	sys_put_le32(r->counter, &buf[4]);
	sys_put_le16(r->age_s, &buf[8]);
	buf[10] = r->count;
	for (uint8_t i = 0; i < r->count; i++) {
		uint8_t *v = &buf[HEADER_LEN + i * 6];

		v[0] = r->values[i].sensor;
		v[1] = r->values[i].quantity;
		sys_put_le32((uint32_t)r->values[i].value, &v[2]);
	}
	return seal(key, buf, len);
}

int implab_imptalk_readings_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				    struct implab_imptalk_readings *r)
{
	if (key == NULL || r == NULL || implab_imptalk_type(msg, len) != IMPLAB_IMPTALK_READINGS) {
		return -EINVAL;
	}
	uint8_t count = msg[10];
	size_t body = HEADER_LEN + (size_t)count * 6;

	if (count > IMPLAB_IMPTALK_MAX_VALUES || len != body + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN) {
		return -EINVAL;
	}
	int err = open_msg(key, msg, body);

	if (err != 0) {
		return err;
	}
	*r = (struct implab_imptalk_readings){
		.node_id = sys_get_le16(&msg[2]),
		.counter = sys_get_le32(&msg[4]),
		.age_s = sys_get_le16(&msg[8]),
		.count = count,
	};
	for (uint8_t i = 0; i < count; i++) {
		const uint8_t *v = &msg[HEADER_LEN + i * 6];

		r->values[i].sensor = v[0];
		r->values[i].quantity = v[1];
		r->values[i].value = (int32_t)sys_get_le32(&v[2]);
	}
	return 0;
}

int implab_imptalk_command_encode(const struct implab_imptalk_command *c, const uint8_t *key, uint8_t *buf,
				   size_t size)
{
	if (c == NULL || key == NULL || buf == NULL) {
		return -EINVAL;
	}
	if (size < IMPLAB_IMPTALK_COMMAND_LEN) {
		return -ENOSPC;
	}
	buf[0] = IMPLAB_IMPTALK_VERSION;
	buf[1] = IMPLAB_IMPTALK_COMMAND;
	sys_put_le16(c->node_id, &buf[2]);
	sys_put_le32(c->counter, &buf[4]);
	buf[8] = c->code;
	sys_put_le32((uint32_t)c->arg, &buf[9]);
	return seal(key, buf, COMMAND_BODY);
}

int implab_imptalk_command_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				   struct implab_imptalk_command *c)
{
	if (key == NULL || c == NULL || implab_imptalk_type(msg, len) != IMPLAB_IMPTALK_COMMAND) {
		return -EINVAL;
	}
	int err = open_msg(key, msg, COMMAND_BODY);

	if (err != 0) {
		return err;
	}
	*c = (struct implab_imptalk_command){
		.node_id = sys_get_le16(&msg[2]),
		.counter = sys_get_le32(&msg[4]),
		.code = msg[8],
		.arg = (int32_t)sys_get_le32(&msg[9]),
	};
	return 0;
}

int implab_imptalk_status_encode(const struct implab_imptalk_status *s, const uint8_t *key, uint8_t *buf,
				  size_t size)
{
	if (s == NULL || key == NULL || buf == NULL) {
		return -EINVAL;
	}
	if (size < IMPLAB_IMPTALK_STATUS_LEN) {
		return -ENOSPC;
	}
	buf[0] = IMPLAB_IMPTALK_VERSION;
	buf[1] = IMPLAB_IMPTALK_STATUS;
	sys_put_le16(s->node_id, &buf[2]);
	sys_put_le32(s->counter, &buf[4]);
	sys_put_le32(s->cmd_counter, &buf[8]);
	sys_put_le16(s->result, &buf[12]);
	memcpy(&buf[14], s->firmware, 4);
	sys_put_le32(s->uptime_s, &buf[18]);
	sys_put_le16(s->interval_s, &buf[22]);
	buf[24] = s->power;
	sys_put_le16(s->battery_mv, &buf[25]);
	buf[27] = (uint8_t)s->rssi;
	sys_put_le16(s->error, &buf[28]);
	return seal(key, buf, STATUS_BODY);
}

int implab_imptalk_status_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				  struct implab_imptalk_status *s)
{
	if (key == NULL || s == NULL || implab_imptalk_type(msg, len) != IMPLAB_IMPTALK_STATUS) {
		return -EINVAL;
	}
	int err = open_msg(key, msg, STATUS_BODY);

	if (err != 0) {
		return err;
	}
	*s = (struct implab_imptalk_status){
		.node_id = sys_get_le16(&msg[2]),
		.counter = sys_get_le32(&msg[4]),
		.cmd_counter = sys_get_le32(&msg[8]),
		.result = sys_get_le16(&msg[12]),
		.uptime_s = sys_get_le32(&msg[18]),
		.interval_s = sys_get_le16(&msg[22]),
		.power = msg[24],
		.battery_mv = sys_get_le16(&msg[25]),
		.rssi = (int8_t)msg[27],
		.error = sys_get_le16(&msg[28]),
	};
	memcpy(s->firmware, &msg[14], 4);
	return 0;
}

int implab_imptalk_events_encode(const struct implab_imptalk_events *e, const uint8_t *key, uint8_t *buf, size_t size)
{
	if (e == NULL || key == NULL || buf == NULL || e->count == 0 || e->count > IMPLAB_IMPTALK_MAX_EVENTS ||
	    e->priority > IMPLAB_IMPTALK_PRIORITY_CRITICAL) {
		return -EINVAL;
	}
	size_t body = EVENTS_HEADER + (size_t)e->count * EVENT_LEN;

	if (size < body + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN) {
		return -ENOSPC;
	}
	buf[0] = IMPLAB_IMPTALK_VERSION;
	buf[1] = IMPLAB_IMPTALK_EVENTS;
	sys_put_le16(e->node_id, &buf[2]);
	sys_put_le32(e->counter, &buf[4]);
	sys_put_le16(e->age_s, &buf[8]);
	buf[10] = e->priority;
	buf[11] = e->count;
	for (uint8_t i = 0; i < e->count; i++) {
		uint8_t *v = &buf[EVENTS_HEADER + i * EVENT_LEN];

		sys_put_le16(e->events[i].code, &v[0]);
		v[2] = e->events[i].flags;
		sys_put_le32((uint32_t)e->events[i].arg, &v[3]);
	}
	return seal(key, buf, body);
}

int implab_imptalk_events_decode(const uint8_t *msg, size_t len, const uint8_t *key, struct implab_imptalk_events *e)
{
	if (key == NULL || e == NULL || implab_imptalk_type(msg, len) != IMPLAB_IMPTALK_EVENTS) {
		return -EINVAL;
	}
	uint8_t count = msg[11];
	size_t body = EVENTS_HEADER + (size_t)count * EVENT_LEN;

	if (count == 0 || count > IMPLAB_IMPTALK_MAX_EVENTS || msg[10] > IMPLAB_IMPTALK_PRIORITY_CRITICAL ||
	    len != body + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN) {
		return -EINVAL;
	}
	int err = open_msg(key, msg, body);

	if (err != 0) {
		return err;
	}
	*e = (struct implab_imptalk_events){
		.node_id = sys_get_le16(&msg[2]),
		.counter = sys_get_le32(&msg[4]),
		.age_s = sys_get_le16(&msg[8]),
		.priority = msg[10],
		.count = count,
	};
	for (uint8_t i = 0; i < count; i++) {
		const uint8_t *v = &msg[EVENTS_HEADER + i * EVENT_LEN];

		e->events[i].code = sys_get_le16(&v[0]);
		e->events[i].flags = v[2];
		e->events[i].arg = (int32_t)sys_get_le32(&v[3]);
	}
	return 0;
}

int implab_imptalk_ack_encode(const struct implab_imptalk_ack *a, const uint8_t *key, uint8_t *buf, size_t size)
{
	if (a == NULL || key == NULL || buf == NULL) {
		return -EINVAL;
	}
	if (size < IMPLAB_IMPTALK_ACK_LEN) {
		return -ENOSPC;
	}
	buf[0] = IMPLAB_IMPTALK_VERSION;
	buf[1] = IMPLAB_IMPTALK_ACK;
	sys_put_le16(a->node_id, &buf[2]);
	sys_put_le32(a->counter, &buf[4]);
	buf[8] = (uint8_t)a->rssi;
	return seal(key, buf, ACK_BODY);
}

int implab_imptalk_ack_decode(const uint8_t *msg, size_t len, const uint8_t *key, struct implab_imptalk_ack *a)
{
	if (key == NULL || a == NULL || implab_imptalk_type(msg, len) != IMPLAB_IMPTALK_ACK) {
		return -EINVAL;
	}
	int err = open_msg(key, msg, ACK_BODY);

	if (err != 0) {
		return err;
	}
	*a = (struct implab_imptalk_ack){
		.node_id = sys_get_le16(&msg[2]),
		.counter = sys_get_le32(&msg[4]),
		.rssi = (int8_t)msg[8],
	};
	return 0;
}

/* A text of the node information: letters, digits, space and _ . - / + ( ) %, at most @p max (0 allowed if @p empty). */
static bool info_text_ok(const char *t, size_t len, size_t max, bool empty)
{
	static const char other[] = " _.-/+()%";

	if (len > max || (len == 0 && !empty)) {
		return false;
	}
	for (size_t i = 0; i < len; i++) {
		char c = t[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		      (c != '\0' && strchr(other, c) != NULL))) {
			return false;
		}
	}
	return true;
}

/* One field into @p stream at @p *n. @return 0 or -ENOSPC. */
static int put_field(uint8_t *stream, size_t size, size_t *n, uint8_t key, const void *value, size_t len)
{
	if (*n + 2 + len > size || len > UINT8_MAX) {
		return -ENOSPC;
	}
	stream[(*n)++] = key;
	stream[(*n)++] = (uint8_t)len;
	memcpy(&stream[*n], value, len);
	*n += len;
	return 0;
}

/* The longest list of fields (every text at its longest) fits in the parts of the node information. */
BUILD_ASSERT((2 + 4) + (2 + IMPLAB_IMPTALK_NODE_TYPE_MAX) + (2 + IMPLAB_IMPTALK_BOARD_MAX) +
		     (2 + IMPLAB_IMPTALK_LINK_MAX) + (2 + 3) + (2 + 2) + (2 + IMPLAB_IMPTALK_DESCRIPTION_MAX) +
		     (2 + IMPLAB_IMPTALK_BUILD_MAX) <=
	     IMPLAB_IMPTALK_INFO_MAX);

int implab_imptalk_node_info_write(const struct implab_imptalk_node_info *info, uint8_t *stream, size_t size)
{
	uint8_t power[3];
	uint8_t interval[2];
	size_t n = 0;
	int err;

	if (info == NULL || stream == NULL || !implab_imptalk_node_type_valid(info->type) ||
	    !info_text_ok(info->board, strlen(info->board), IMPLAB_IMPTALK_BOARD_MAX, true) ||
	    !info_text_ok(info->link, strlen(info->link), IMPLAB_IMPTALK_LINK_MAX, true) ||
	    !info_text_ok(info->description, strlen(info->description), IMPLAB_IMPTALK_DESCRIPTION_MAX, true) ||
	    !info_text_ok(info->build, strlen(info->build), IMPLAB_IMPTALK_BUILD_MAX, true)) {
		return -EINVAL;
	}
	power[0] = info->power;
	sys_put_le16(info->battery_mv, &power[1]);
	sys_put_le16(info->interval_s, interval);
	err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_FIRMWARE, info->firmware, 4);
	if (err == 0) {
		err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_TYPE, info->type, strlen(info->type));
	}
	if (err == 0) {
		err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_BOARD, info->board, strlen(info->board));
	}
	if (err == 0) {
		err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_LINK, info->link, strlen(info->link));
	}
	if (err == 0) {
		err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_POWER, power, sizeof(power));
	}
	if (err == 0) {
		err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_INTERVAL, interval, sizeof(interval));
	}
	if (err == 0 && info->description[0] != '\0') {
		err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_DESCRIPTION, info->description,
				strlen(info->description));
	}
	if (err == 0 && info->build[0] != '\0') {
		err = put_field(stream, size, &n, IMPLAB_IMPTALK_INFO_BUILD, info->build, strlen(info->build));
	}
	return err != 0 ? err : (int)n;
}

/* A text field into @p out (@p max characters and the NUL). @return 0 or -EINVAL. */
static int take_text(char *out, size_t max, const uint8_t *value, size_t len)
{
	if (!info_text_ok((const char *)value, len, max, true)) {
		return -EINVAL;
	}
	memcpy(out, value, len);
	out[len] = '\0';
	return 0;
}

int implab_imptalk_node_info_read(const uint8_t *stream, size_t len, struct implab_imptalk_node_info *info)
{
	size_t n = 0;
	int err = 0;

	if (stream == NULL || info == NULL) {
		return -EINVAL;
	}
	*info = (struct implab_imptalk_node_info){0};
	while (n < len && err == 0) {
		if (len - n < 2 || len - n - 2 < stream[n + 1]) {
			return -EINVAL; /* cut short */
		}
		uint8_t key = stream[n];
		size_t size = stream[n + 1];
		const uint8_t *v = &stream[n + 2];

		switch (key) {
		case IMPLAB_IMPTALK_INFO_FIRMWARE:
			err = size == 4 ? 0 : -EINVAL;
			if (err == 0) {
				memcpy(info->firmware, v, 4);
			}
			break;
		case IMPLAB_IMPTALK_INFO_TYPE:
			err = take_text(info->type, IMPLAB_IMPTALK_NODE_TYPE_MAX, v, size);
			if (err == 0 && !implab_imptalk_node_type_valid(info->type)) {
				err = -EINVAL;
			}
			break;
		case IMPLAB_IMPTALK_INFO_BOARD:
			err = take_text(info->board, IMPLAB_IMPTALK_BOARD_MAX, v, size);
			break;
		case IMPLAB_IMPTALK_INFO_LINK:
			err = take_text(info->link, IMPLAB_IMPTALK_LINK_MAX, v, size);
			break;
		case IMPLAB_IMPTALK_INFO_POWER:
			err = size == 3 ? 0 : -EINVAL;
			if (err == 0) {
				info->power = v[0];
				info->battery_mv = sys_get_le16(&v[1]);
			}
			break;
		case IMPLAB_IMPTALK_INFO_INTERVAL:
			err = size == 2 ? 0 : -EINVAL;
			if (err == 0) {
				info->interval_s = sys_get_le16(v);
			}
			break;
		case IMPLAB_IMPTALK_INFO_DESCRIPTION:
			err = take_text(info->description, IMPLAB_IMPTALK_DESCRIPTION_MAX, v, size);
			break;
		case IMPLAB_IMPTALK_INFO_BUILD:
			err = take_text(info->build, IMPLAB_IMPTALK_BUILD_MAX, v, size);
			break;
		default:
			break; /* a field of a newer firmware: skipped */
		}
		n += 2 + size;
	}
	/* The type code is the one field every node information must have. */
	return err != 0 || info->type[0] == '\0' ? -EINVAL : 0;
}

int implab_imptalk_info_part_encode(const struct implab_imptalk_info_part *p, const uint8_t *key, uint8_t *buf,
				     size_t size)
{
	if (p == NULL || key == NULL || buf == NULL || p->parts == 0 || p->parts > IMPLAB_IMPTALK_INFO_PARTS_MAX ||
	    p->part >= p->parts || p->len == 0 || p->len > IMPLAB_IMPTALK_INFO_PART_DATA) {
		return -EINVAL;
	}
	if (size < INFO_HEADER + p->len + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN) {
		return -ENOSPC;
	}
	buf[0] = IMPLAB_IMPTALK_VERSION;
	buf[1] = IMPLAB_IMPTALK_NODE_INFO;
	sys_put_le16(p->node_id, &buf[2]);
	sys_put_le32(p->counter, &buf[4]);
	buf[8] = p->part;
	buf[9] = p->parts;
	memcpy(&buf[INFO_HEADER], p->data, p->len);
	return seal(key, buf, INFO_HEADER + p->len);
}

int implab_imptalk_info_part_decode(const uint8_t *msg, size_t len, const uint8_t *key,
				     struct implab_imptalk_info_part *p)
{
	if (key == NULL || p == NULL || implab_imptalk_type(msg, len) != IMPLAB_IMPTALK_NODE_INFO) {
		return -EINVAL;
	}
	size_t body = len - IMPLAB_IMPTALK_TAG_LEN - IMPLAB_IMPTALK_MAC_LEN;

	if (msg[9] == 0 || msg[9] > IMPLAB_IMPTALK_INFO_PARTS_MAX || msg[8] >= msg[9]) {
		return -EINVAL;
	}
	int err = open_msg(key, msg, body);

	if (err != 0) {
		return err;
	}
	*p = (struct implab_imptalk_info_part){
		.node_id = sys_get_le16(&msg[2]),
		.counter = sys_get_le32(&msg[4]),
		.part = msg[8],
		.parts = msg[9],
		.len = (uint8_t)(body - INFO_HEADER),
	};
	memcpy(p->data, &msg[INFO_HEADER], p->len);
	return 0;
}

int implab_imptalk_join_info_encode(const struct implab_imptalk_join_info *info, uint8_t *buf, size_t size)
{
	if (info == NULL || buf == NULL || info->type_count == 0 || info->type_count > IMPLAB_IMPTALK_JOIN_TYPES_MAX ||
	    info->list == NULL || info->list_len == 0 || info->list_len > IMPLAB_IMPTALK_LIST_MAX) {
		return -EINVAL;
	}
	size_t len = JOIN_INFO_FIXED + info->type_count + info->list_len;
	size_t n = 0;

	if (size < len) {
		return -ENOSPC;
	}
	buf[n++] = IMPLAB_IMPTALK_VERSION;
	buf[n++] = info->type_count;
	memcpy(&buf[n], info->types, info->type_count);
	n += info->type_count;
	memcpy(&buf[n], info->public_key, IMPLAB_IMPTALK_PUBKEY_LEN);
	n += IMPLAB_IMPTALK_PUBKEY_LEN;
	memcpy(&buf[n], info->node_uuid, IMPLAB_IMPTALK_UUID_LEN);
	n += IMPLAB_IMPTALK_UUID_LEN;
	memcpy(&buf[n], info->list, info->list_len);
	return (int)len;
}

int implab_imptalk_join_info_decode(const uint8_t *data, size_t len, struct implab_imptalk_join_info *info)
{
	if (data == NULL || info == NULL || len < JOIN_INFO_FIXED + 2 || data[0] != IMPLAB_IMPTALK_VERSION ||
	    data[1] == 0 || data[1] > IMPLAB_IMPTALK_JOIN_TYPES_MAX) {
		return -EINVAL;
	}
	uint8_t count = data[1];
	size_t n = 2 + count + IMPLAB_IMPTALK_PUBKEY_LEN + IMPLAB_IMPTALK_UUID_LEN;

	/* At least one character of the list, at most IMPLAB_IMPTALK_LIST_MAX. */
	if (len <= n || len - n > IMPLAB_IMPTALK_LIST_MAX) {
		return -EINVAL;
	}
	*info = (struct implab_imptalk_join_info){.version = data[0], .type_count = count};
	memcpy(info->types, &data[2], count);
	memcpy(info->public_key, &data[2 + count], IMPLAB_IMPTALK_PUBKEY_LEN);
	memcpy(info->node_uuid, &data[2 + count + IMPLAB_IMPTALK_PUBKEY_LEN], IMPLAB_IMPTALK_UUID_LEN);
	info->list = (const char *)&data[n];
	info->list_len = len - n;
	return 0;
}

bool implab_imptalk_join_info_sends(const struct implab_imptalk_join_info *info, uint8_t type)
{
	for (uint8_t i = 0; info != NULL && i < info->type_count && i < IMPLAB_IMPTALK_JOIN_TYPES_MAX; i++) {
		if (info->types[i] == type) {
			return true;
		}
	}
	return false;
}

bool implab_imptalk_node_type_valid(const char *code)
{
	size_t author = 0;
	size_t len;

	if (code == NULL) {
		return false;
	}
	while (code[author] >= 'A' && code[author] <= 'Z') {
		author++;
	}
	if (author < 2 || author > 6 || code[author] != '-' || code[author + 1] == '\0') {
		return false;
	}
	for (len = author + 1; code[len] != '\0'; len++) {
		char c = code[len];

		if (len >= IMPLAB_IMPTALK_NODE_TYPE_MAX ||
		    !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) {
			return false;
		}
	}
	return true;
}

int implab_imptalk_join_encode(const uint8_t *node_uuid, const char *node_type, uint8_t *buf, size_t size)
{
	if (node_uuid == NULL || buf == NULL || !implab_imptalk_node_type_valid(node_type)) {
		return -EINVAL;
	}
	size_t type_len = strlen(node_type);
	size_t len = 3 + IMPLAB_IMPTALK_UUID_LEN + type_len;

	if (size < len) {
		return -ENOSPC;
	}
	buf[0] = IMPLAB_IMPTALK_VERSION;
	buf[1] = IMPLAB_IMPTALK_JOIN_REQUEST;
	memcpy(&buf[2], node_uuid, IMPLAB_IMPTALK_UUID_LEN);
	buf[2 + IMPLAB_IMPTALK_UUID_LEN] = (uint8_t)type_len;
	memcpy(&buf[3 + IMPLAB_IMPTALK_UUID_LEN], node_type, type_len);
	return (int)len;
}

int implab_imptalk_join_decode(const uint8_t *msg, size_t len, uint8_t *node_uuid, char *node_type)
{
	if (node_uuid == NULL || node_type == NULL || implab_imptalk_type(msg, len) != IMPLAB_IMPTALK_JOIN_REQUEST) {
		return -EINVAL;
	}
	size_t type_len = msg[2 + IMPLAB_IMPTALK_UUID_LEN];

	if (type_len == 0 || len != 3 + IMPLAB_IMPTALK_UUID_LEN + type_len) {
		return -EINVAL;
	}
	memcpy(node_type, &msg[3 + IMPLAB_IMPTALK_UUID_LEN], type_len);
	node_type[type_len] = '\0';
	if (!implab_imptalk_node_type_valid(node_type)) {
		node_type[0] = '\0';
		return -EINVAL;
	}
	memcpy(node_uuid, &msg[2], IMPLAB_IMPTALK_UUID_LEN);
	return 0;
}

static void x25519_attributes(psa_key_attributes_t *attr, psa_key_usage_t usage)
{
	psa_set_key_type(attr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_MONTGOMERY));
	psa_set_key_bits(attr, 255);
	psa_set_key_usage_flags(attr, usage);
	psa_set_key_algorithm(attr, PSA_ALG_ECDH);
}

int implab_imptalk_keypair(uint8_t *private_key, uint8_t *public_key)
{
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t id;
	size_t out;

	if (psa_crypto_init() != PSA_SUCCESS) {
		return -EIO;
	}
	x25519_attributes(&attr, PSA_KEY_USAGE_EXPORT | PSA_KEY_USAGE_DERIVE);
	if (psa_generate_key(&attr, &id) != PSA_SUCCESS) {
		return -EIO;
	}
	psa_status_t st = psa_export_key(id, private_key, IMPLAB_IMPTALK_KEY_LEN, &out);

	if (st == PSA_SUCCESS) {
		st = psa_export_public_key(id, public_key, IMPLAB_IMPTALK_PUBKEY_LEN, &out);
	}
	psa_destroy_key(id);
	return st == PSA_SUCCESS ? 0 : -EIO;
}

int implab_imptalk_derive_key(const uint8_t *private_key, const uint8_t *peer_pub, const uint8_t *node_uuid,
			       const uint8_t *nexus_pub, const uint8_t *node_pub, uint8_t *key)
{
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
	psa_key_id_t id;
	uint8_t info[sizeof(INFO) - 1 + 2 * IMPLAB_IMPTALK_PUBKEY_LEN];
	psa_status_t st;

	if (psa_crypto_init() != PSA_SUCCESS) {
		return -EIO;
	}
	x25519_attributes(&attr, PSA_KEY_USAGE_DERIVE);
	if (psa_import_key(&attr, private_key, IMPLAB_IMPTALK_KEY_LEN, &id) != PSA_SUCCESS) {
		return -EIO;
	}
	memcpy(info, INFO, sizeof(INFO) - 1);
	memcpy(&info[sizeof(INFO) - 1], nexus_pub, IMPLAB_IMPTALK_PUBKEY_LEN);
	memcpy(&info[sizeof(INFO) - 1 + IMPLAB_IMPTALK_PUBKEY_LEN], node_pub, IMPLAB_IMPTALK_PUBKEY_LEN);

	st = psa_key_derivation_setup(&op, PSA_ALG_KEY_AGREEMENT(PSA_ALG_ECDH, PSA_ALG_HKDF(PSA_ALG_SHA_256)));
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT, node_uuid,
						    IMPLAB_IMPTALK_UUID_LEN);
	}
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_key_agreement(&op, PSA_KEY_DERIVATION_INPUT_SECRET, id, peer_pub,
						      IMPLAB_IMPTALK_PUBKEY_LEN);
	}
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_INFO, info, sizeof(info));
	}
	if (st == PSA_SUCCESS) {
		st = psa_key_derivation_output_bytes(&op, key, IMPLAB_IMPTALK_KEY_LEN);
	}
	psa_key_derivation_abort(&op);
	psa_destroy_key(id);
	return st == PSA_SUCCESS ? 0 : -EIO;
}
