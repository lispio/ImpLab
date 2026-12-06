/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ImpTalk (include/implab/imptalk.h): readings written and read back, the 50-byte limit, wrong key,
 * changed or cut messages, join requests, commands and status messages, the key both sides agree on, and the
 * ImpTalk entry of a BLE advertisement (include/implab/imptalk_ble.h), and the test vectors of the specification.
 */

#include <stdlib.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <implab/imptalk.h>
#include <implab/imptalk_ble.h>

static const uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
						      17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};

static const struct implab_imptalk_readings sample = {
	.node_id = 3,
	.counter = 70000,
	.age_s = 5,
	.count = 2,
	.values = {{.sensor = 0, .quantity = 0, .value = 2137}, {.sensor = 0, .quantity = 1, .value = -482}},
};

ZTEST(implab_imptalk, test_readings_round_trip)
{
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];
	struct implab_imptalk_readings out;
	uint16_t node_id;
	int len = implab_imptalk_readings_encode(&sample, key, msg, sizeof(msg));

	zassert_equal(len, 11 + 2 * 6 + IMPLAB_IMPTALK_TAG_LEN + 8, "two values, the tag and the MAC: %d B", len);
	zassert_equal(implab_imptalk_type(msg, len), IMPLAB_IMPTALK_READINGS);
	zassert_ok(implab_imptalk_node_id(msg, len, &node_id));
	zassert_equal(node_id, 3);
	zassert_ok(implab_imptalk_readings_decode(msg, len, key, &out));
	zassert_equal(out.node_id, 3);
	zassert_equal(out.counter, 70000);
	zassert_equal(out.age_s, 5);
	zassert_equal(out.count, 2);
	zassert_equal(out.values[0].value, 2137);
	zassert_equal(out.values[1].quantity, 1);
	zassert_equal(out.values[1].value, -482, "negative values");
}

ZTEST(implab_imptalk, test_size_limit)
{
	uint8_t msg[64];
	struct implab_imptalk_readings r = sample;

	r.count = IMPLAB_IMPTALK_MAX_VALUES;
	int len = implab_imptalk_readings_encode(&r, key, msg, sizeof(msg));

	zassert_equal(len, IMPLAB_IMPTALK_READINGS_MAX);
	zassert_true(len <= 51, "fits a LoRa SF12 message (51 B): %d B", len);
	r.count = IMPLAB_IMPTALK_MAX_VALUES + 1;
	zassert_equal(implab_imptalk_readings_encode(&r, key, msg, sizeof(msg)), -EINVAL);
	r.count = 2;
	zassert_equal(implab_imptalk_readings_encode(&r, key, msg, 20), -ENOSPC);
}

ZTEST(implab_imptalk, test_wrong_key_and_changes_rejected)
{
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];
	uint8_t other[IMPLAB_IMPTALK_KEY_LEN];
	struct implab_imptalk_readings out;
	int len = implab_imptalk_readings_encode(&sample, key, msg, sizeof(msg));

	memcpy(other, key, sizeof(other));
	other[0] ^= 1;
	zassert_equal(implab_imptalk_readings_decode(msg, len, other, &out), -EXDEV,
		      "another pair's key: another tag, passed over (not ours)");

	/* With our tag but a changed signature: forged or damaged (E3901 on the nexus). */
	msg[len - 1] ^= 1;
	zassert_equal(implab_imptalk_readings_decode(msg, len, key, &out), -EBADMSG);
	msg[len - 1] ^= 1;

	/* The tag: the same for one key, before the MAC; another key, another tag. */
	uint8_t tag[IMPLAB_IMPTALK_TAG_LEN], other_tag[IMPLAB_IMPTALK_TAG_LEN];

	zassert_ok(implab_imptalk_tag(key, tag));
	zassert_ok(implab_imptalk_tag(other, other_tag));
	zassert_mem_equal(&msg[len - IMPLAB_IMPTALK_MAC_LEN - IMPLAB_IMPTALK_TAG_LEN], tag, sizeof(tag));
	zassert_false(memcmp(tag, other_tag, sizeof(tag)) == 0, "another key, another tag");

	/* Every single changed bit of the body, the tag or the signature is noticed. */
	for (int i = 0; i < len; i++) {
		for (int bit = 0; bit < 8; bit++) {
			msg[i] ^= BIT(bit);
			int ret = implab_imptalk_readings_decode(msg, len, key, &out);

			zassert_true(ret == -EBADMSG || ret == -EINVAL || ret == -EXDEV, "byte %d bit %d accepted", i, bit);
			msg[i] ^= BIT(bit);
		}
	}
	zassert_equal(implab_imptalk_readings_decode(msg, len - 1, key, &out), -EINVAL, "cut");
	zassert_equal(implab_imptalk_readings_decode(msg, 5, key, &out), -EINVAL, "too short");
	zassert_ok(implab_imptalk_readings_decode(msg, len, key, &out), "unchanged it is accepted");
}

/* Every single changed bit of a message is noticed by @p decode (0 = accepted). */
static void check_every_bit(uint8_t *msg, int len, int (*decode)(const uint8_t *, size_t, const uint8_t *, void *),
			    void *out)
{
	for (int i = 0; i < len; i++) {
		for (int bit = 0; bit < 8; bit++) {
			msg[i] ^= BIT(bit);
			int ret = decode(msg, len, key, out);

			zassert_true(ret == -EBADMSG || ret == -EINVAL || ret == -EXDEV, "byte %d bit %d accepted", i, bit);
			msg[i] ^= BIT(bit);
		}
	}
}

static int command_decode(const uint8_t *msg, size_t len, const uint8_t *k, void *out)
{
	return implab_imptalk_command_decode(msg, len, k, out);
}

static int status_decode(const uint8_t *msg, size_t len, const uint8_t *k, void *out)
{
	return implab_imptalk_status_decode(msg, len, k, out);
}

ZTEST(implab_imptalk, test_command_round_trip)
{
	const struct implab_imptalk_command cmd = {
		.node_id = 3, .counter = 12, .code = IMPLAB_IMPTALK_CMD_SET_INTERVAL, .arg = 60};
	uint8_t msg[IMPLAB_IMPTALK_COMMAND_LEN];
	struct implab_imptalk_command out;
	struct implab_imptalk_status st;
	uint16_t node_id;
	int len = implab_imptalk_command_encode(&cmd, key, msg, sizeof(msg));

	zassert_equal(len, IMPLAB_IMPTALK_COMMAND_LEN);
	zassert_equal(implab_imptalk_type(msg, len), IMPLAB_IMPTALK_COMMAND);
	zassert_ok(implab_imptalk_node_id(msg, len, &node_id));
	zassert_equal(node_id, 3, "the node finds its own commands before checking them");
	zassert_ok(implab_imptalk_command_decode(msg, len, key, &out));
	zassert_true(out.node_id == cmd.node_id && out.counter == cmd.counter && out.code == cmd.code &&
		     out.arg == cmd.arg);
	zassert_equal(implab_imptalk_command_encode(&cmd, key, msg, len - 1), -ENOSPC);
	zassert_equal(implab_imptalk_status_decode(msg, len, key, &st), -EINVAL, "a command is no status");
	check_every_bit(msg, len, command_decode, &out);
}

ZTEST(implab_imptalk, test_status_round_trip)
{
	const struct implab_imptalk_status st = {
		.node_id = 3,
		.counter = 70001,
		.cmd_counter = 12,
		.result = IMPLAB_ERROR_CMD_INVALID, /* E3402: more than one byte */
		.firmware = {0, 0, 1, 7},
		.uptime_s = 86400 * 3,
		.interval_s = 60,
		.power = IMPLAB_IMPTALK_POWER_BATTERY,
		.battery_mv = 2450,
		.rssi = -67,
		.error = IMPLAB_ERROR_SENSOR_READ, /* E1201: more than one byte */
	};
	uint8_t msg[IMPLAB_IMPTALK_STATUS_LEN];
	struct implab_imptalk_status out;
	struct implab_imptalk_readings r;
	int len = implab_imptalk_status_encode(&st, key, msg, sizeof(msg));

	zassert_equal(len, IMPLAB_IMPTALK_STATUS_LEN);
	zassert_true(len <= 51, "fits a LoRa SF12 frame");
	zassert_ok(implab_imptalk_status_decode(msg, len, key, &out));
	zassert_true(out.node_id == st.node_id && out.counter == st.counter && out.cmd_counter == st.cmd_counter &&
		     out.result == st.result && memcmp(out.firmware, st.firmware, 4) == 0 &&
		     out.uptime_s == st.uptime_s && out.interval_s == st.interval_s && out.power == st.power &&
		     out.battery_mv == st.battery_mv && out.rssi == st.rssi && out.error == st.error);
	zassert_equal(implab_imptalk_readings_decode(msg, len, key, &r), -EINVAL, "a status is no readings");

	/* The type is signed: relabelled as another type it fails. */
	msg[1] = IMPLAB_IMPTALK_READINGS;
	zassert_not_equal(implab_imptalk_readings_decode(msg, len, key, &r), 0);
	msg[1] = IMPLAB_IMPTALK_STATUS;
	check_every_bit(msg, len, status_decode, &out);
}

ZTEST(implab_imptalk, test_join_request)
{
	const uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0xaa, 0xbb, 0xcc, 0xdd, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
	uint8_t msg[IMPLAB_IMPTALK_JOIN_LEN];
	uint8_t out[IMPLAB_IMPTALK_UUID_LEN];
	char type[IMPLAB_IMPTALK_NODE_TYPE_MAX + 1];
	int len = implab_imptalk_join_encode(uuid, "IL-TH1", msg, sizeof(msg));

	/* With the node type code, so the join list shows what node it is. */
	zassert_equal(len, 3 + IMPLAB_IMPTALK_UUID_LEN + 6);
	zassert_equal(implab_imptalk_type(msg, len), IMPLAB_IMPTALK_JOIN_REQUEST);
	zassert_ok(implab_imptalk_join_decode(msg, len, out, type));
	zassert_mem_equal(out, uuid, sizeof(uuid));
	zassert_str_equal(type, "IL-TH1");
	zassert_equal(implab_imptalk_join_decode(msg, len - 1, out, type), -EINVAL, "the code cut short");
	zassert_equal(implab_imptalk_join_encode(uuid, "il-th1", msg, sizeof(msg)), -EINVAL, "not a type code");
	zassert_equal(implab_imptalk_join_encode(uuid, "IL-TH1", msg, 10), -ENOSPC);

	/* A code that is not valid is refused on reading too (the request is not listed). */
	len = implab_imptalk_join_encode(uuid, "IL-TH1", msg, sizeof(msg));
	msg[3 + IMPLAB_IMPTALK_UUID_LEN] = 'x';
	zassert_equal(implab_imptalk_join_decode(msg, len, out, type), -EINVAL);
	msg[0] = 9;
	zassert_equal(implab_imptalk_type(msg, len), -EINVAL, "unknown version");
}

/* Node type codes (doc/devices.en.md, "Node types and their names"). */
ZTEST(implab_imptalk, test_node_type_codes)
{
	zassert_true(implab_imptalk_node_type_valid("IL-TH1"));
	zassert_true(implab_imptalk_node_type_valid("IL-TH1_V2"), "a hardware version");
	zassert_true(implab_imptalk_node_type_valid("JKOWAL-WS1"), "another author");
	zassert_true(implab_imptalk_node_type_valid("ABCDEF-TH1_V2000"), "16 characters");
	zassert_false(implab_imptalk_node_type_valid("ABCDEF-TH1_V20000"), "17 characters");
	zassert_false(implab_imptalk_node_type_valid("ABCDEFG-TH1"), "an author of 7 letters");
	zassert_false(implab_imptalk_node_type_valid("I-TH1"), "an author of 1 letter");
	zassert_false(implab_imptalk_node_type_valid("il-th1"), "small letters");
	zassert_false(implab_imptalk_node_type_valid("IL-"), "nothing after the author");
	zassert_false(implab_imptalk_node_type_valid("ILTH1"), "no -");
	zassert_false(implab_imptalk_node_type_valid("IL-TH 1"), "a space");
	zassert_false(implab_imptalk_node_type_valid("IL-TH1.2"), "a dot");
	zassert_false(implab_imptalk_node_type_valid(""));
	zassert_false(implab_imptalk_node_type_valid(NULL));
}

static int ack_decode(const uint8_t *msg, size_t len, const uint8_t *k, void *out)
{
	return implab_imptalk_ack_decode(msg, len, k, out);
}

/* An acknowledgement: signed, small, for one node and one message; another key or a change is refused. */
ZTEST(implab_imptalk, test_ack_round_trip)
{
	static const uint8_t other[IMPLAB_IMPTALK_KEY_LEN] = {9};
	const struct implab_imptalk_ack ack = {.node_id = 3, .counter = 70001, .rssi = -71};
	uint8_t msg[IMPLAB_IMPTALK_ACK_LEN];
	struct implab_imptalk_ack out;
	struct implab_imptalk_command cmd;
	uint16_t node_id;
	int len = implab_imptalk_ack_encode(&ack, key, msg, sizeof(msg));

	zassert_equal(len, IMPLAB_IMPTALK_ACK_LEN);
	zassert_equal(len, 19);
	zassert_equal(implab_imptalk_type(msg, len), IMPLAB_IMPTALK_ACK);
	zassert_ok(implab_imptalk_node_id(msg, len, &node_id));
	zassert_equal(node_id, 3, "the node finds its own acknowledgements before checking them");
	zassert_ok(implab_imptalk_ack_decode(msg, len, key, &out));
	zassert_true(out.node_id == ack.node_id && out.counter == ack.counter && out.rssi == ack.rssi);
	zassert_equal(implab_imptalk_ack_decode(msg, len, other, &out), -EXDEV, "another pair's");
	zassert_equal(implab_imptalk_command_decode(msg, len, key, &cmd), -EINVAL, "an acknowledgement is no command");
	zassert_equal(implab_imptalk_ack_encode(&ack, key, msg, len - 1), -ENOSPC);
	len = implab_imptalk_ack_encode(&ack, key, msg, sizeof(msg));
	check_every_bit(msg, len, ack_decode, &out);
}

/* The join information: the version, the types the node sends, its keys and list; checked on reading. */
ZTEST(implab_imptalk, test_join_info)
{
	static const char list[] = "i2c0-38:AHT10/temperature/2;sys/uptime/0";
	struct implab_imptalk_join_info info = {
		.type_count = 2,
		.types = {IMPLAB_IMPTALK_READINGS, IMPLAB_IMPTALK_STATUS},
		.public_key = {1, 2, 3},
		.node_uuid = {0xaa, 0xbb},
		.list = list,
		.list_len = sizeof(list) - 1,
	};
	uint8_t buf[IMPLAB_IMPTALK_JOIN_INFO_MAX];
	struct implab_imptalk_join_info out;
	int len = implab_imptalk_join_info_encode(&info, buf, sizeof(buf));

	zassert_equal(len, 2 + 2 + IMPLAB_IMPTALK_PUBKEY_LEN + IMPLAB_IMPTALK_UUID_LEN + (int)strlen(list));
	zassert_ok(implab_imptalk_join_info_decode(buf, len, &out));
	zassert_equal(out.version, IMPLAB_IMPTALK_VERSION);
	zassert_equal(out.type_count, 2);
	zassert_mem_equal(out.public_key, info.public_key, IMPLAB_IMPTALK_PUBKEY_LEN);
	zassert_mem_equal(out.node_uuid, info.node_uuid, IMPLAB_IMPTALK_UUID_LEN);
	zassert_equal(out.list_len, strlen(list));
	zassert_mem_equal(out.list, list, strlen(list));
	zassert_true(implab_imptalk_join_info_sends(&out, IMPLAB_IMPTALK_READINGS));
	zassert_true(implab_imptalk_join_info_sends(&out, IMPLAB_IMPTALK_STATUS));
	zassert_false(implab_imptalk_join_info_sends(&out, IMPLAB_IMPTALK_ACK), "not named: not accepted from it");

	/* Refused: another version, no list, no or too many types, too long a list, too small a buffer. */
	buf[0] = IMPLAB_IMPTALK_VERSION + 1;
	zassert_equal(implab_imptalk_join_info_decode(buf, len, &out), -EINVAL);
	buf[0] = IMPLAB_IMPTALK_VERSION;
	zassert_equal(implab_imptalk_join_info_decode(buf, len - (int)strlen(list), &out), -EINVAL, "no list");
	buf[1] = 0;
	zassert_equal(implab_imptalk_join_info_decode(buf, len, &out), -EINVAL, "no types");
	buf[1] = IMPLAB_IMPTALK_JOIN_TYPES_MAX + 1;
	zassert_equal(implab_imptalk_join_info_decode(buf, len, &out), -EINVAL, "too many types");
	info.type_count = 0;
	zassert_equal(implab_imptalk_join_info_encode(&info, buf, sizeof(buf)), -EINVAL);
	info.type_count = 2;
	info.list_len = IMPLAB_IMPTALK_LIST_MAX + 1;
	zassert_equal(implab_imptalk_join_info_encode(&info, buf, sizeof(buf)), -EINVAL);
	info.list_len = sizeof(list) - 1;
	zassert_equal(implab_imptalk_join_info_encode(&info, buf, 10), -ENOSPC);
}

static int info_part_decode(const uint8_t *msg, size_t len, const uint8_t *k, void *out)
{
	return implab_imptalk_info_part_decode(msg, len, k, out);
}

/* The node information: a list of fields, cut into signed parts of at most 51 B, read back in one piece. */
ZTEST(implab_imptalk, test_node_info)
{
	const struct implab_imptalk_node_info info = {
		.firmware = {0, 0, 1, 0},
		.type = "IL-TH1",
		.board = "xiao_esp32c6",
		.link = "BLE",
		.power = IMPLAB_IMPTALK_POWER_BATTERY,
		.battery_mv = 2950,
		.interval_s = 10,
		.description = "temperature and humidity (AHT10)",
		.build = "IL-TH1-1.2.0-15-g0123456789ab-dirty",
	};
	uint8_t stream[IMPLAB_IMPTALK_INFO_MAX];
	uint8_t joined[IMPLAB_IMPTALK_INFO_MAX];
	struct implab_imptalk_node_info out;
	int len = implab_imptalk_node_info_write(&info, stream, sizeof(stream));

	zassert_true(len > IMPLAB_IMPTALK_INFO_PART_DATA, "more than one part (%d B)", len);
	zassert_ok(implab_imptalk_node_info_read(stream, len, &out));
	zassert_mem_equal(out.firmware, info.firmware, 4);
	zassert_str_equal(out.type, info.type);
	zassert_str_equal(out.board, info.board);
	zassert_str_equal(out.link, info.link);
	zassert_true(out.power == info.power && out.battery_mv == info.battery_mv && out.interval_s == info.interval_s);
	zassert_str_equal(out.description, info.description);
	zassert_str_equal(out.build, info.build);

	/* In parts: each signed, at most 51 B (a LoRa frame), put together in order. */
	int parts = DIV_ROUND_UP(len, IMPLAB_IMPTALK_INFO_PART_DATA);
	size_t got = 0;

	for (int i = 0; i < parts; i++) {
		struct implab_imptalk_info_part p = {.node_id = 3, .counter = 100 + i, .part = i, .parts = parts};
		struct implab_imptalk_info_part back;
		uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];

		p.len = MIN(len - i * IMPLAB_IMPTALK_INFO_PART_DATA, IMPLAB_IMPTALK_INFO_PART_DATA);
		memcpy(p.data, &stream[i * IMPLAB_IMPTALK_INFO_PART_DATA], p.len);
		int n = implab_imptalk_info_part_encode(&p, key, msg, sizeof(msg));

		zassert_true(n > 0 && n <= 51, "part %d: %d B", i, n);
		zassert_equal(implab_imptalk_type(msg, n), IMPLAB_IMPTALK_NODE_INFO);
		zassert_ok(implab_imptalk_info_part_decode(msg, n, key, &back));
		zassert_true(back.node_id == 3 && back.counter == p.counter && back.part == i && back.parts == parts &&
			     back.len == p.len);
		memcpy(&joined[got], back.data, back.len);
		got += back.len;
		if (i == 0) {
			check_every_bit(msg, n, info_part_decode, &back);
		}
	}
	zassert_ok(implab_imptalk_node_info_read(joined, got, &out));
	zassert_str_equal(out.description, info.description);
	zassert_str_equal(out.build, info.build);

	/* A field of a newer firmware is skipped; one cut short, a wrong size, a bad text or no type are refused. */
	uint8_t more[IMPLAB_IMPTALK_INFO_MAX + 8];

	memcpy(more, stream, len);
	more[len] = 99;
	more[len + 1] = 2;
	more[len + 2] = 'x';
	more[len + 3] = 'y';
	zassert_ok(implab_imptalk_node_info_read(more, len + 4, &out), "an unknown key is skipped");
	zassert_equal(implab_imptalk_node_info_read(stream, len - 1, &out), -EINVAL, "cut short");
	zassert_equal(implab_imptalk_node_info_read(stream, 6, &out), -EINVAL, "no type code");

	struct implab_imptalk_node_info bad = info;

	strcpy(bad.description, "a, b");
	zassert_equal(implab_imptalk_node_info_write(&bad, stream, sizeof(stream)), -EINVAL, "a comma is not allowed");
	bad = info;
	strcpy(bad.type, "il-th1");
	zassert_equal(implab_imptalk_node_info_write(&bad, stream, sizeof(stream)), -EINVAL, "not a type code");

	/* The build: up to 40 characters, not sent when empty (as the description). */
	bad = info;
	memset(bad.build, 'a', IMPLAB_IMPTALK_BUILD_MAX);
	bad.build[IMPLAB_IMPTALK_BUILD_MAX] = '\0';
	zassert_true(implab_imptalk_node_info_write(&bad, stream, sizeof(stream)) > 0, "40 characters");
	bad.build[0] = '\0';
	int without = implab_imptalk_node_info_write(&bad, stream, sizeof(stream));

	zassert_equal(without, len - 2 - (int)strlen(info.build), "an empty build is not sent");
	zassert_ok(implab_imptalk_node_info_read(stream, without, &out));
	zassert_str_equal(out.build, "", "missing: an empty text");
	strcpy(bad.build, "0123456 dirty!");
	zassert_equal(implab_imptalk_node_info_write(&bad, stream, sizeof(stream)), -EINVAL, "! is not allowed");
	uint8_t long_build[2 + IMPLAB_IMPTALK_BUILD_MAX + 1];

	long_build[0] = IMPLAB_IMPTALK_INFO_BUILD;
	long_build[1] = IMPLAB_IMPTALK_BUILD_MAX + 1;
	memset(&long_build[2], 'a', IMPLAB_IMPTALK_BUILD_MAX + 1);
	memcpy(more, stream, without);
	memcpy(&more[without], long_build, sizeof(long_build));
	zassert_equal(implab_imptalk_node_info_read(more, without + sizeof(long_build), &out), -EINVAL,
		      "a build of 41 characters");

	struct implab_imptalk_info_part wrong = {.parts = 2, .part = 2, .len = 1};
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];

	zassert_equal(implab_imptalk_info_part_encode(&wrong, key, msg, sizeof(msg)), -EINVAL, "part after the last");
}

static int events_decode(const uint8_t *msg, size_t len, const uint8_t *k, void *out)
{
	return implab_imptalk_events_decode(msg, len, k, out);
}

/* Events: up to 4 entries of one priority, each code, flags (the end of a state) and argument; at most 50 B. */
ZTEST(implab_imptalk, test_events_round_trip)
{
	const struct implab_imptalk_events ev = {
		.node_id = 3,
		.counter = 7001,
		.age_s = 12,
		.priority = IMPLAB_IMPTALK_PRIORITY_HIGH,
		.count = 4,
		.events = {{.code = IMPLAB_ERROR_NODE_RESET_WATCHDOG, .arg = 4},
			   {.code = IMPLAB_ERROR_NODE_TOO_HOT, .arg = 762},
			   {.code = IMPLAB_ERROR_NODE_TOO_HOT, .flags = IMPLAB_IMPTALK_EVENT_ENDED, .arg = 701},
			   {.code = 2950, .arg = -5}},
	};
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];
	struct implab_imptalk_events out;
	struct implab_imptalk_readings r;
	int len = implab_imptalk_events_encode(&ev, key, msg, sizeof(msg));

	zassert_equal(len, 12 + 4 * 7 + IMPLAB_IMPTALK_TAG_LEN + IMPLAB_IMPTALK_MAC_LEN);
	zassert_true(len <= 51, "fits a LoRa SF12 frame");
	zassert_equal(implab_imptalk_type(msg, len), IMPLAB_IMPTALK_EVENTS);
	zassert_ok(implab_imptalk_events_decode(msg, len, key, &out));
	zassert_true(out.node_id == 3 && out.counter == 7001 && out.age_s == 12 && out.priority == ev.priority &&
		     out.count == 4);
	for (int i = 0; i < 4; i++) {
		zassert_true(out.events[i].code == ev.events[i].code && out.events[i].flags == ev.events[i].flags &&
			     out.events[i].arg == ev.events[i].arg, "entry %d", i);
	}
	zassert_equal(implab_imptalk_readings_decode(msg, len, key, &r), -EINVAL, "events are no readings");
	check_every_bit(msg, len, events_decode, &out);

	struct implab_imptalk_events bad = ev;

	bad.count = 0;
	zassert_equal(implab_imptalk_events_encode(&bad, key, msg, sizeof(msg)), -EINVAL, "no entry");
	bad.count = IMPLAB_IMPTALK_MAX_EVENTS + 1;
	zassert_equal(implab_imptalk_events_encode(&bad, key, msg, sizeof(msg)), -EINVAL, "too many");
	bad = ev;
	bad.priority = IMPLAB_IMPTALK_PRIORITY_CRITICAL + 1;
	zassert_equal(implab_imptalk_events_encode(&bad, key, msg, sizeof(msg)), -EINVAL, "no such priority");
}

ZTEST(implab_imptalk, test_both_sides_agree_on_the_key)
{
	uint8_t m_priv[32], m_pub[32], n_priv[32], n_pub[32], x_priv[32], x_pub[32];
	uint8_t on_nexus[32], on_node[32], other_node[32];
	const uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {1};

	zassert_ok(implab_imptalk_keypair(m_priv, m_pub));
	zassert_ok(implab_imptalk_keypair(n_priv, n_pub));
	zassert_false(memcmp(m_pub, n_pub, 32) == 0, "new keys each time");

	zassert_ok(implab_imptalk_derive_key(m_priv, n_pub, uuid, m_pub, n_pub, on_nexus));
	zassert_ok(implab_imptalk_derive_key(n_priv, m_pub, uuid, m_pub, n_pub, on_node));
	zassert_mem_equal(on_nexus, on_node, 32, "the same key on both sides");

	/* Another node (another key pair) gets another key. */
	zassert_ok(implab_imptalk_keypair(x_priv, x_pub));
	zassert_ok(implab_imptalk_derive_key(m_priv, x_pub, uuid, m_pub, x_pub, other_node));
	zassert_false(memcmp(on_nexus, other_node, 32) == 0);

	/* A message signed by the node is accepted by the nexus. */
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];
	struct implab_imptalk_readings out;
	int len = implab_imptalk_readings_encode(&sample, on_node, msg, sizeof(msg));

	zassert_ok(implab_imptalk_readings_decode(msg, len, on_nexus, &out));
	zassert_equal(implab_imptalk_readings_decode(msg, len, other_node, &out), -EXDEV, "another node: not ours");
}

/*
 * The BLE entry: the service UUID (as on the air), then the messages with their lengths, in order; the nexus's
 * answers for 8 nodes fit what a node's scan keeps; a cut or damaged entry and another UUID are refused.
 */
ZTEST(implab_imptalk, test_ble_entry)
{
	/* 9d2c641c-0000-447b-a1c1-5e9bc690641c, little endian: written out here, not taken from the header. */
	static const uint8_t uuid[] = {0x1c, 0x64, 0x90, 0xc6, 0x9b, 0x5e, 0xc1, 0xa1,
				       0x7b, 0x44, 0x00, 0x00, 0x1c, 0x64, 0x2c, 0x9d};
	uint8_t data[IMPLAB_IMPTALK_BLE_DATA_MAX];
	uint8_t cmd[IMPLAB_IMPTALK_COMMAND_LEN];
	const uint8_t *msg;
	size_t len, pos = 0, used = 0;
	int n = 0;

	for (int i = 0; i < 8; i++) {
		memset(cmd, i + 1, sizeof(cmd));
		zassert_ok(implab_imptalk_ble_add(data, sizeof(data), &used, cmd, sizeof(cmd)), "command %d", i);
	}
	zassert_mem_equal(data, uuid, sizeof(uuid), "the service UUID first");
	zassert_true(used + 2 <= 229, "8 commands and the entry's 2 B fit the 229 B a node's scan keeps");
	size_t full = used;

	zassert_equal(implab_imptalk_ble_add(data, sizeof(data), &used, cmd, sizeof(cmd)), -ENOSPC, "no room for a 9th");
	zassert_equal(used, full, "not changed");
	zassert_equal(implab_imptalk_ble_add(data, sizeof(data), &used, cmd, 0), -EINVAL, "no message");
	while (implab_imptalk_ble_next(data, used, &pos, &msg, &len) == 1) {
		zassert_equal(len, sizeof(cmd));
		zassert_equal(msg[0], n + 1, "in order");
		n++;
	}
	zassert_equal(n, 8);
	zassert_equal(implab_imptalk_ble_next(data, used, &pos, &msg, &len), 0, "the end");

	/* Cut in the last message: the 7 before it are read, then the damage. */
	pos = 0;
	n = 0;
	int ret;

	while ((ret = implab_imptalk_ble_next(data, used - 1, &pos, &msg, &len)) == 1) {
		n++;
	}
	zassert_equal(n, 7);
	zassert_equal(ret, -EINVAL, "cut");

	/* A length of 0, another UUID, too short for the UUID. */
	data[sizeof(uuid)] = 0;
	pos = 0;
	zassert_equal(implab_imptalk_ble_next(data, used, &pos, &msg, &len), -EINVAL, "a length of 0");
	data[0] ^= 1;
	pos = 0;
	zassert_equal(implab_imptalk_ble_next(data, used, &pos, &msg, &len), -ENOENT, "another UUID");
	pos = 0;
	zassert_equal(implab_imptalk_ble_next(uuid, sizeof(uuid) - 1, &pos, &msg, &len), -ENOENT, "too short");
}

/* Bytes from hex text. @return how many. */
static size_t from_hex(const char *hex, uint8_t *out, size_t size)
{
	size_t n = 0;

	for (; hex[0] != '\0' && hex[1] != '\0' && n < size; hex += 2) {
		char byte[3] = {hex[0], hex[1], '\0'};

		out[n++] = (uint8_t)strtoul(byte, NULL, 16);
	}
	return n;
}

/* @p len bytes of @p got are the vector @p hex. */
static void check_vector(const char *name, const uint8_t *got, int len, const char *hex)
{
	uint8_t want[160];
	size_t n = from_hex(hex, want, sizeof(want));

	zassert_equal(len, (int)n, "%s: %d bytes, the vector has %u", name, len, (unsigned int)n);
	zassert_mem_equal(got, want, n, "%s: other bytes than the vector", name);
}

/*
 * The test vectors of ImpTalk v1 (doc/imptalk.md), worked out by scripts/imptalk-vectors.py, a second
 * implementation written from the description of the format, not from this code: lib/imptalk must make exactly
 * the same bytes, so the description is enough to write a node or a nexus from scratch. The keys are those of
 * RFC 7748, section 6.1 (Alice: the nexus, Bob: the node).
 */
ZTEST(implab_imptalk, test_vectors)
{
	uint8_t nexus_priv[32], nexus_pub[32], node_priv[32], node_pub[32], uuid[16], k[32], k2[32], tag[2];
	uint8_t msg[160];
	int len;

	from_hex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", nexus_priv, 32);
	from_hex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", nexus_pub, 32);
	from_hex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", node_priv, 32);
	from_hex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f", node_pub, 32);
	from_hex("315caf816c1e4a2b9d3f0123456789ab", uuid, 16);

	/* The key of the pair, on both sides, and its tag. */
	zassert_ok(implab_imptalk_derive_key(nexus_priv, node_pub, uuid, nexus_pub, node_pub, k));
	zassert_ok(implab_imptalk_derive_key(node_priv, nexus_pub, uuid, nexus_pub, node_pub, k2));
	check_vector("key of the pair", k, 32, "1f67de6a5bfebf4bf2c7f69069dda6e2929d4eedc0d41772aebc02783aaefceb");
	zassert_mem_equal(k, k2, 32, "the same on both sides");
	zassert_ok(implab_imptalk_tag(k, tag));
	check_vector("tag", tag, 2, "3722");

	/* 1 readings, also with a sensor error. */
	const struct implab_imptalk_readings r = {
		.node_id = 3,
		.counter = 70000,
		.age_s = 5,
		.count = 2,
		.values = {{.sensor = 0, .quantity = 0, .value = 2137}, {.sensor = 0, .quantity = 1, .value = -482}}};
	const struct implab_imptalk_readings r_error = {
		.node_id = 3,
		.counter = 70001,
		.count = 1,
		.values = {{.sensor = 1, .quantity = IMPLAB_IMPTALK_ERROR_QUANTITY, .value = 1201}}};
	uint8_t node_readings[IMPLAB_IMPTALK_READINGS_MAX];
	int node_readings_len = implab_imptalk_readings_encode(&r, k, node_readings, sizeof(node_readings));

	check_vector("readings", node_readings, node_readings_len,
		     "010103007011010005000200005908000000011efeffff37229e270399b304e4ea");
	len = implab_imptalk_readings_encode(&r_error, k, msg, sizeof(msg));
	check_vector("readings with an error", msg, len, "010103007111010000000101ffb104000037228fed835d6629f4fc");

	/* 2 join request. */
	len = implab_imptalk_join_encode(uuid, "IL-TH1", msg, sizeof(msg));
	check_vector("join request", msg, len, "0102315caf816c1e4a2b9d3f0123456789ab06494c2d544831");

	/* 3 command. */
	const struct implab_imptalk_command c = {
		.node_id = 3, .counter = 7, .code = IMPLAB_IMPTALK_CMD_SET_INTERVAL, .arg = 60};
	uint8_t cmd[IMPLAB_IMPTALK_COMMAND_LEN];
	int cmd_len = implab_imptalk_command_encode(&c, k, cmd, sizeof(cmd));

	check_vector("command", cmd, cmd_len, "0103030007000000023c0000003722ee064abe534ffe4e");

	/* 4 status. */
	const struct implab_imptalk_status st = {.node_id = 3,
						 .counter = 70002,
						 .cmd_counter = 7,
						 .result = 0,
						 .firmware = {0, 1, 0, 0},
						 .uptime_s = 3600,
						 .interval_s = 60,
						 .power = IMPLAB_IMPTALK_POWER_MAINS,
						 .battery_mv = 0,
						 .rssi = -60,
						 .error = 0};

	len = implab_imptalk_status_encode(&st, k, msg, sizeof(msg));
	check_vector("status", msg, len,
		     "010403007211010007000000000000010000100e00003c00000000c4000037226ceeea430d2913a9");

	/* 5 events: S0201 (argument 1, power on), the end of E2504 (70.1 C). */
	const struct implab_imptalk_events e = {
		.node_id = 3,
		.counter = 70003,
		.age_s = 12,
		.priority = IMPLAB_IMPTALK_PRIORITY_HIGH,
		.count = 2,
		.events = {{.code = IMPLAB_SUCCESS_NODE_STARTED, .arg = 1},
			   {.code = IMPLAB_ERROR_NODE_TOO_HOT, .flags = IMPLAB_IMPTALK_EVENT_ENDED, .arg = 701}}};

	len = implab_imptalk_events_encode(&e, k, msg, sizeof(msg));
	check_vector("events", msg, len, "01050300731101000c000102c9000001000000c80901bd0200003722d6f012671c16a8d1");

	/* 6 acknowledgement. */
	const struct implab_imptalk_ack a = {.node_id = 3, .counter = 70000, .rssi = -63};
	uint8_t ack[IMPLAB_IMPTALK_ACK_LEN];
	int ack_len = implab_imptalk_ack_encode(&a, k, ack, sizeof(ack));

	check_vector("acknowledgement", ack, ack_len, "0106030070110100c137221623c16f83c3b5aa");

	/* 7 node information: the list of fields, then its parts of 31 bytes. */
	const struct implab_imptalk_node_info info = {.firmware = {0, 1, 0, 0},
						      .type = "IL-TH1",
						      .board = "xiao_esp32c6",
						      .link = "BLE",
						      .power = IMPLAB_IMPTALK_POWER_MAINS,
						      .battery_mv = 0,
						      .interval_s = 10,
						      .description = "temperature and humidity (AHT10)"};
	static const char *const parts[] = {
		"010703007411010000030104000100000206494c2d544831030c7869616f5f6573703332633604034237220497b5f9ef76d1a9",
		"010703007511010001034c45050300000006020a00072074656d706572617475726520616e6420687537221063ea6b768d535a",
		"010703007611010002036d6964697479202841485431302937229e2745e0a90971f9",
	};
	uint8_t fields[IMPLAB_IMPTALK_INFO_MAX];
	int fields_len = implab_imptalk_node_info_write(&info, fields, sizeof(fields));

	check_vector("node information fields", fields, fields_len,
		     "0104000100000206494c2d544831030c7869616f5f657370333263360403424c45050300000006020a0007207465"
		     "6d706572617475726520616e642068756d69646974792028414854313029");
	for (int i = 0; i < (int)ARRAY_SIZE(parts); i++) {
		struct implab_imptalk_info_part p = {
			.node_id = 3, .counter = 70004 + i, .part = i, .parts = ARRAY_SIZE(parts)};

		p.len = MIN(fields_len - i * IMPLAB_IMPTALK_INFO_PART_DATA, IMPLAB_IMPTALK_INFO_PART_DATA);
		memcpy(p.data, &fields[i * IMPLAB_IMPTALK_INFO_PART_DATA], p.len);
		len = implab_imptalk_info_part_encode(&p, k, msg, sizeof(msg));
		check_vector("node information part", msg, len, parts[i]);
	}

	/* Join information (JOIN_INFO). */
	static const char list[] =
		"i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0";
	struct implab_imptalk_join_info ji = {.type_count = 4,
					      .types = {IMPLAB_IMPTALK_READINGS, IMPLAB_IMPTALK_STATUS,
							IMPLAB_IMPTALK_EVENTS, IMPLAB_IMPTALK_NODE_INFO},
					      .list = list,
					      .list_len = sizeof(list) - 1};

	memcpy(ji.public_key, node_pub, 32);
	memcpy(ji.node_uuid, uuid, 16);
	len = implab_imptalk_join_info_encode(&ji, msg, sizeof(msg));
	check_vector("join information", msg, len,
		     "010401040507de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f315caf816c1e4a2b9d"
		     "3f0123456789ab693263302d33383a41485431302f74656d70657261747572652f323b693263302d33382f72656c"
		     "61746976655f68756d69646974792f313b7379732f6d63755f74656d70657261747572652f313b7379732f757074"
		     "696d652f30");

	/* The BLE entries of the node (its readings) and of the nexus (the acknowledgement and the command). */
	uint8_t entry[IMPLAB_IMPTALK_BLE_DATA_MAX];
	size_t used = 0;

	zassert_ok(implab_imptalk_ble_add(entry, sizeof(entry), &used, node_readings, node_readings_len));
	check_vector("BLE entry of the node", entry, used,
		     "1c6490c69b5ec1a17b4400001c642c9d21010103007011010005000200005908000000011efeffff37229e270399b3"
		     "04e4ea");
	used = 0;
	zassert_ok(implab_imptalk_ble_add(entry, sizeof(entry), &used, ack, ack_len));
	zassert_ok(implab_imptalk_ble_add(entry, sizeof(entry), &used, cmd, cmd_len));
	check_vector("BLE entry of the nexus", entry, used,
		     "1c6490c69b5ec1a17b4400001c642c9d130106030070110100c137221623c16f83c3b5aa170103030007000000023c"
		     "0000003722ee064abe534ffe4e");
}

ZTEST_SUITE(implab_imptalk, NULL, NULL, NULL, NULL, NULL);
