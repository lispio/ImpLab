/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nodes known to the nexus (include/implab/nodes.h): joining, joining again with the same node_uuid,
 * node_ids never given again, the limit, replayed messages refused, names, everything kept over a restart,
 * no key in the events.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

#include <implab/config.h>
#include <implab/events.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>

static const struct implab_node_quantity sys_list[] = {
	{.sensor = 0, .quantity = 0, .decimals = 1, .sensor_name = "sys", .name = "mcu_temperature"},
	{.sensor = 0, .quantity = 1, .decimals = 0, .sensor_name = "sys", .name = "uptime"},
};

static void uuid_of(uint8_t n, uint8_t *uuid)
{
	memset(uuid, 0, IMPLAB_IMPTALK_UUID_LEN);
	uuid[0] = 0x10 + n;
	uuid[15] = n;
}

static void key_of(uint8_t n, uint8_t *key)
{
	memset(key, 0xa0 + n, IMPLAB_IMPTALK_KEY_LEN);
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

static uint16_t join(uint8_t n)
{
	uint8_t uuid[16], key[32];
	uint16_t id = 0;

	uuid_of(n, uuid);
	key_of(n, key);
	zassert_ok(implab_nodes_add(uuid, key, sys_list, ARRAY_SIZE(sys_list), &id));
	return id;
}

ZTEST(implab_nodes, test_1_join_and_find)
{
	struct implab_node node;
	uint8_t uuid[16];
	uint16_t found;
	uint16_t id = join(1);

	zassert_equal(id, 1, "the first node_id is 1");
	zassert_ok(implab_nodes_get(id, &node));
	zassert_str_equal(node.name, "node-1", "default name");
	zassert_equal(node.count, 2);
	zassert_str_equal(node.quantities[0].name, "mcu_temperature");
	zassert_equal(node.quantities[0].decimals, 1);
	zassert_equal(node.key[0], 0xa1);
	uuid_of(1, uuid);
	zassert_ok(implab_nodes_find(uuid, &found));
	zassert_equal(found, 1);
	uuid_of(9, uuid);
	zassert_equal(implab_nodes_find(uuid, &found), -ENOENT);
	zassert_equal(implab_nodes_get(77, &node), -ENOENT);
}

ZTEST(implab_nodes, test_2_replay_refused)
{
	zassert_ok(implab_nodes_accept(1, 1));
	zassert_ok(implab_nodes_accept(1, 2));
	zassert_equal(implab_nodes_accept(1, 2), -EALREADY, "the same message again");
	zassert_equal(implab_nodes_accept(1, 1), -ESTALE, "an older message: played again");
	zassert_ok(implab_nodes_accept(1, 10), "a gap (lost messages) is fine");
	zassert_equal(implab_nodes_accept(5, 1), -ENOENT);
}

ZTEST(implab_nodes, test_3_join_again_keeps_id_and_name)
{
	struct implab_node node;
	uint8_t uuid[16], key[32];
	uint16_t id;

	zassert_ok(implab_nodes_set_name(1, "Cellar"));
	uuid_of(1, uuid);
	memset(key, 0x55, sizeof(key));
	zassert_ok(implab_nodes_add(uuid, key, sys_list, 1, &id));
	zassert_equal(id, 1, "same node_uuid, same node_id");
	zassert_ok(implab_nodes_get(1, &node));
	zassert_str_equal(node.name, "Cellar", "name kept");
	zassert_equal(node.key[0], 0x55, "new key");
	zassert_equal(node.count, 1, "new list");
	zassert_ok(implab_nodes_accept(1, 1), "a new key counts from 1 again");
}

ZTEST(implab_nodes, test_4_ids_not_given_again_and_limit)
{
	uint16_t ids[8];
	uint8_t uuid[16], key[32];
	uint16_t id;

	zassert_equal(join(2), 2);
	zassert_ok(implab_nodes_remove(2));
	zassert_equal(join(3), 3, "node_id 2 is not given to another node");
	zassert_equal(join(4), 4);
	/* CONFIG_IMPLAB_NODES_MAX = 3: nodes 1, 3, 4 */
	uuid_of(5, uuid);
	key_of(5, key);
	zassert_equal(implab_nodes_add(uuid, key, sys_list, 2, &id), -ENOMEM);
	zassert_equal(implab_nodes_list(ids, ARRAY_SIZE(ids)), 3);
	zassert_true(ids[0] == 1 && ids[1] == 3 && ids[2] == 4);
	zassert_equal(implab_nodes_set_name(3, "-x"), -EINVAL);
	zassert_equal(implab_nodes_add(uuid, key, sys_list, 0, &id), -EINVAL, "empty list");
}

ZTEST(implab_nodes, test_5_kept_over_a_restart)
{
	struct implab_node node;
	uint16_t ids[8];

	for (uint32_t c = 2; c <= 40; c++) {
		zassert_ok(implab_nodes_accept(3, c));
	}
	/* As at the next start: everything read again from flash. */
	zassert_ok(implab_config_init());
	zassert_equal(implab_nodes_list(ids, ARRAY_SIZE(ids)), 3);
	zassert_ok(implab_nodes_get(1, &node));
	zassert_str_equal(node.name, "Cellar");

	/* The counter is kept every IMPLAB_NODES_COUNTER_SAVE messages: 32 here (the last was 40). */
	zassert_equal(implab_nodes_accept(3, 30), -ESTALE, "older than the kept counter");
	zassert_ok(implab_nodes_accept(3, 41));

	zassert_ok(implab_nodes_remove(4));
	zassert_equal(join(6), 5, "node_ids go on after a restart, 5 not 2 or 4");
}

ZTEST(implab_nodes, test_6_no_key_in_events)
{
	struct implab_event_rec ev;
	int joined = 0;

	while (implab_events_peek(&ev)) {
		zassert_is_null(strstr(ev.detail, "a1a1"), "key in an event: %s", ev.detail);
		if (ev.code == IMPLAB_EVENT_NODE_JOINED) {
			joined++;
		}
		implab_events_commit();
	}
	zassert_true(joined >= 4);
}

ZTEST(implab_nodes, test_7_list_of_quantities)
{
	struct implab_node_quantity q[IMPLAB_IMPTALK_MAX_VALUES];
	static const char list[] = "sys/mcu_temperature/1;i2c0-38/temperature/2;sys/uptime/0;i2c0-38/humidity/1";

	zassert_equal(implab_nodes_parse_list(list, sizeof(list) - 1, q, ARRAY_SIZE(q)), 4);
	zassert_true(q[0].sensor == 0 && q[0].quantity == 0 && q[0].decimals == 1);
	zassert_str_equal(q[0].sensor_name, "sys");
	zassert_str_equal(q[0].name, "mcu_temperature");
	zassert_true(q[1].sensor == 1 && q[1].quantity == 0 && q[1].decimals == 2, "second sensor");
	zassert_true(q[2].sensor == 0 && q[2].quantity == 1, "second quantity of sys");
	zassert_true(q[3].sensor == 1 && q[3].quantity == 1);

	static const char *const bad[] = {"", "sys", "sys/uptime", "sys/uptime/9", "sys/Uptime/0", "sys//0",
					  "sys/uptime/0;", "a/b/0;a/c/0;a/d/0;a/e/0;a/f/0;a/g/0"};

	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		zassert_equal(implab_nodes_parse_list(bad[i], strlen(bad[i]), q, ARRAY_SIZE(q)), -EINVAL, "\"%s\"",
			      bad[i]);
	}
}

ZTEST(implab_nodes, test_8_records_for_the_card)
{
	struct implab_node node = {.id = 4, .count = 2};
	struct implab_imptalk_readings r = {
		.node_id = 4,
		.counter = 9,
		.count = 3,
		.values = {{.sensor = 0, .quantity = 1, .value = 812},
			   {.sensor = 0, .quantity = 0, .value = 364},
			   {.sensor = 7, .quantity = 0, .value = 1}},
	};
	struct implab_datetime t = {2026, 11, 24, 10, 0, 5, .zoned = true, .utc_offset = 60};
	struct implab_record out[IMPLAB_IMPTALK_MAX_VALUES];

	node.quantities[0] = sys_list[0];
	node.quantities[1] = sys_list[1];
	size_t n = implab_nodes_records(&node, &r, &t, false, out, ARRAY_SIZE(out));

	zassert_equal(n, 2, "the value of an unknown sensor is left out");
	zassert_str_equal(out[0].quantity, "uptime");
	zassert_equal(out[0].decimals, 0);
	zassert_equal(out[0].value, 812);
	zassert_str_equal(out[1].sensor, "sys");
	zassert_str_equal(out[1].quantity, "mcu_temperature");
	zassert_equal(out[1].decimals, 1);
	zassert_equal(out[1].node, 4);
	zassert_true(out[1].time.zoned && out[1].time.second == 5);
	zassert_equal(implab_nodes_records(&node, &r, &t, true, out, 1), 1, "at most max");
	zassert_true(out[0].time_uncertain);
}

/* The NODES.CSV lines waiting: all dropped. */
static void history_drop(void)
{
	struct implab_node_history h;

	while (implab_nodes_history_peek(&h)) {
		implab_nodes_history_commit();
	}
}

/* The next NODES.CSV line waiting, taken: of @p event, with @p text in it. @return false if there is none. */
static bool history_line(enum implab_node_event event, const char *text)
{
	struct implab_node_history h;
	char line[IMPLAB_NODES_HISTORY_LINE_MAX + 1];

	if (!implab_nodes_history_peek(&h)) {
		return false;
	}
	zassert_true(implab_nodes_history_format(&h, line, sizeof(line)) > 0);
	implab_nodes_history_commit();
	zassert_equal(h.event, event, "%s", line);
	zassert_not_null(strstr(line, text), "%s", line);
	return true;
}

ZTEST(implab_nodes, test_9_history_for_nodes_csv)
{
	struct implab_node_history h;
	char line[IMPLAB_NODES_HISTORY_LINE_MAX + 1];
	uint8_t uuid[16], key[32];
	uint16_t id;
	int joined = 0, renamed = 0, forgotten = 0;

	/* CONFIG_IMPLAB_NODES_MAX = 3 is reached: make room. */
	zassert_ok(implab_nodes_remove(5));
	while (implab_nodes_history_peek(&h)) {
		implab_nodes_history_commit(); /* what the earlier tests left */
	}
	uuid_of(9, uuid);
	key_of(9, key);
	zassert_equal(implab_nodes_add_models(uuid, key, sys_list, ARRAY_SIZE(sys_list), NULL, NULL, 0, "il-th1", &id),
		      -EINVAL, "not a node type code");
	zassert_ok(implab_nodes_add_models(uuid, key, sys_list, ARRAY_SIZE(sys_list), NULL, NULL, 0, "IL-TH1", &id));
	zassert_ok(implab_nodes_set_name(id, "Attic"));
	zassert_ok(implab_nodes_remove(id));

	while (implab_nodes_history_peek(&h)) {
		int n = implab_nodes_history_format(&h, line, sizeof(line));

		zassert_true(n > 0);
		TC_PRINT("%s", line);
		zassert_is_null(strstr(line, "a9a9"), "never the key");
		/* CRC of the line up to the comma before it. */
		char *comma = strrchr(line, ',');

		zassert_equal(strtoul(comma + 1, NULL, 16), crc32_ieee((const uint8_t *)line, comma - line));
		if (h.event == IMPLAB_NODE_JOINED) {
			joined++;
			zassert_not_null(strstr(line, ",joined,"));
			zassert_not_null(strstr(line, ",sys/mcu_temperature/1;sys/uptime/0,"), "the list of quantities");
		} else if (h.event == IMPLAB_NODE_RENAMED) {
			renamed++;
			zassert_not_null(strstr(line, ",Attic,,"), "new name, no list");
		} else if (h.event == IMPLAB_NODE_FORGOTTEN) {
			forgotten++;
		}
		/* The node type code (of the join request: no information yet) in every line, after the node_uuid. */
		zassert_not_null(strstr(line, "19000000-0000-0000-0000-000000000009,IL-TH1,"), "node_uuid, node_type");
		implab_nodes_history_commit();
	}
	zassert_true(joined == 1 && renamed == 1 && forgotten == 1);

	/* "known": one line for every node. */
	uint16_t ids[8];
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t lines = 0;

	implab_nodes_history_known();
	while (implab_nodes_history_peek(&h)) {
		zassert_equal(h.event, IMPLAB_NODE_KNOWN);
		lines++;
		implab_nodes_history_commit();
	}
	zassert_equal(lines, known);
}

/* The events of one kind (and drop all others), with the detail of the last one. */
/* The code of the event whose detail was taken last. */
static uint16_t last_result;

static int events_of(uint8_t code, char *detail, size_t size)
{
	struct implab_event_rec ev;
	int n = 0;

	while (implab_events_peek(&ev)) {
		if (ev.code == code) {
			n++;
			last_result = ev.result;
			strncpy(detail, ev.detail, size - 1);
			detail[size - 1] = '\0';
		}
		implab_events_commit();
	}
	return n;
}

ZTEST(implab_nodes, test_9b_sensor_errors)
{
	uint16_t ids[8];
	struct implab_node_error e;
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	struct implab_imptalk_readings ok = {.count = 1, .values = {{.sensor = 0, .quantity = 1, .value = 60}}};
	struct implab_imptalk_readings e2 = {
		.count = 2,
		.values = {{.sensor = 0, .quantity = 1, .value = 70},
			   {.sensor = 0, .quantity = IMPLAB_IMPTALK_ERROR_QUANTITY, .value = IMPLAB_ERROR_SENSOR_READ}}};

	zassert_true(implab_nodes_list(ids, ARRAY_SIZE(ids)) > 0);
	uint16_t id = ids[0];

	events_of(0xff, detail, sizeof(detail)); /* what the earlier tests left */
	zassert_ok(implab_nodes_error_update(id, &ok, 1000));
	zassert_ok(implab_nodes_error_get(id, &e));
	zassert_equal(e.code, 0, "no error entry: no error");
	zassert_false(implab_nodes_any_error());

	/* The error begins: one event, also when it is repeated in the next messages. */
	zassert_ok(implab_nodes_error_update(id, &e2, 2000));
	zassert_ok(implab_nodes_error_update(id, &e2, 3000));
	zassert_ok(implab_nodes_error_get(id, &e));
	zassert_equal(e.code, IMPLAB_ERROR_SENSOR_READ);
	zassert_equal(e.since_ms, 2000, "since the first message with it");
	zassert_true(implab_nodes_any_error());
	zassert_equal(events_of(IMPLAB_EVENT_NODE_ERROR, detail, sizeof(detail)), 1);
	TC_PRINT("node_error %s\n", detail);
	zassert_not_null(strstr(detail, "sensor=sys"), "%s", detail);
	zassert_equal(last_result, IMPLAB_ERROR_SENSOR_READ, "the code in its column");

	/* It ends: the last error is kept with its time. */
	zassert_ok(implab_nodes_error_update(id, &ok, 9000));
	zassert_ok(implab_nodes_error_get(id, &e));
	zassert_equal(e.code, 0);
	zassert_equal(e.past[0].code, IMPLAB_ERROR_SENSOR_READ, "the error that ended is kept");
	zassert_equal(e.past[0].since_ms, 2000);
	zassert_equal(e.past[0].end_ms, 9000);
	zassert_false(implab_nodes_any_error());
	zassert_equal(events_of(IMPLAB_EVENT_NODE_ERROR_CLEARED, detail, sizeof(detail)), 1);
	zassert_equal(last_result, IMPLAB_ERROR_SENSOR_READ, "the code of the error that ended");


	/* The last IMPLAB_NODES_ERROR_HISTORY errors, newest first. */
	for (int i = 0; i < IMPLAB_NODES_ERROR_HISTORY + 1; i++) {
		e2.values[1].value = 10 + i;
		zassert_ok(implab_nodes_error_update(id, &e2, 10000 + i * 100));
		zassert_ok(implab_nodes_error_update(id, &ok, 10050 + i * 100));
	}
	zassert_ok(implab_nodes_error_get(id, &e));
	for (int i = 0; i < IMPLAB_NODES_ERROR_HISTORY; i++) {
		zassert_equal(e.past[i].code, 10 + IMPLAB_NODES_ERROR_HISTORY - i, "newest first");
	}

	zassert_equal(implab_nodes_error_update(0xffff, &ok, 1), -ENOENT, "unknown node");
}

ZTEST(implab_nodes, test_9c_commands)
{
	uint16_t ids[8];
	struct implab_imptalk_command cmd, first;
	struct implab_imptalk_status st = {.interval_s = 30};
	struct implab_imptalk_status got;
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	int64_t at;
	uint8_t code;

	zassert_true(implab_nodes_list(ids, ARRAY_SIZE(ids)) > 0);
	uint16_t id = ids[0];

	events_of(0xff, detail, sizeof(detail));
	zassert_equal(implab_nodes_command_next(id, &cmd), -ENOENT, "nothing waits");
	zassert_equal(implab_nodes_status_get(id, &got, &at), -ENOENT, "no status yet");

	/* Queued: sent after each message of the node until it answers. */
	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_SET_INTERVAL, 30));
	zassert_equal(events_of(IMPLAB_EVENT_NODE_COMMAND, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "cmd=set_interval arg=30"), "%s", detail);
	zassert_true(implab_nodes_command_waiting(id, &code) && code == IMPLAB_IMPTALK_CMD_SET_INTERVAL);
	zassert_ok(implab_nodes_command_next(id, &first));
	zassert_ok(implab_nodes_command_next(id, &cmd));
	zassert_equal(cmd.counter, first.counter, "a repeat keeps its counter");
	zassert_equal(cmd.node_id, id);

	/* A status for another (older) command does not answer it. */
	st.cmd_counter = first.counter - 1;
	zassert_ok(implab_nodes_status(id, &st, 1000));
	zassert_true(implab_nodes_command_waiting(id, NULL), "still waiting");
	st.cmd_counter = first.counter;
	zassert_ok(implab_nodes_status(id, &st, 2000));
	zassert_false(implab_nodes_command_waiting(id, NULL), "answered");
	/* Done: an event without a code, and the result for the screen. */
	struct implab_node_command_result res;

	zassert_equal(events_of(IMPLAB_EVENT_NODE_COMMAND_RESULT, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "cmd=set_interval arg=30"), "%s", detail);
	zassert_equal(last_result, IMPLAB_SUCCESS);
	zassert_ok(implab_nodes_command_result(id, &res));
	zassert_true(res.code == IMPLAB_IMPTALK_CMD_SET_INTERVAL && res.result == IMPLAB_ERROR_NONE);
	zassert_equal(implab_nodes_command_next(id, &cmd), -ENOENT);
	zassert_ok(implab_nodes_status_get(id, &got, &at));
	zassert_equal(at, 2000);
	zassert_equal(implab_nodes_interval(id), 30, "the interval the node reported");
	zassert_equal(implab_nodes_silent_ms(id), 61000, "silent after 2 missed reports + 1 s");
	zassert_equal(implab_nodes_silent_ms(0xffff), CONFIG_IMPLAB_NODES_ACTIVE_S * 1000, "interval not known");

	/* Refused by the node: the event with the node's error code. */
	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_SET_INTERVAL, 5000));
	zassert_ok(implab_nodes_command_next(id, &cmd));
	events_of(0xff, detail, sizeof(detail));
	st.cmd_counter = cmd.counter;
	st.result = IMPLAB_ERROR_CMD_INVALID;
	zassert_ok(implab_nodes_status(id, &st, 2500));
	zassert_equal(events_of(IMPLAB_EVENT_NODE_COMMAND_RESULT, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "cmd=set_interval arg=5000"), "%s", detail);
	zassert_equal(last_result, IMPLAB_ERROR_CMD_INVALID);
	zassert_ok(implab_nodes_command_result(id, &res));
	zassert_equal(res.result, IMPLAB_ERROR_CMD_INVALID);
	st.result = IMPLAB_ERROR_NONE;

	/* A newer command takes the place of one still waiting: that one ends too (E3403). */
	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_PING, 0));
	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_SET_INTERVAL, 30));
	zassert_equal(events_of(IMPLAB_EVENT_NODE_COMMAND_RESULT, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "cmd=ping"), "%s", detail);
	zassert_equal(last_result, IMPLAB_ERROR_CMD_REPLACED);
	zassert_ok(implab_nodes_command_next(id, &cmd));
	st.cmd_counter = cmd.counter;
	zassert_ok(implab_nodes_status(id, &st, 2600));
	zassert_false(implab_nodes_command_waiting(id, NULL));

	/* A new command gets a new counter, also over a restart. */
	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_PING, 0));
	zassert_ok(implab_nodes_command_next(id, &cmd));
	zassert_true(cmd.counter > first.counter);
	zassert_ok(implab_config_init(), "settings loaded again, as at a restart");
	zassert_equal(implab_nodes_interval(id), 30, "kept in flash");
	uint32_t before = cmd.counter;

	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_PING, 0));
	zassert_ok(implab_nodes_command_next(id, &cmd));
	zassert_true(cmd.counter > before, "%u after %u", cmd.counter, before);

	/* No answer: given up after IMPLAB_NODES_COMMAND_TRIES, with an event. */
	for (int i = 1; i < IMPLAB_NODES_COMMAND_TRIES; i++) {
		zassert_ok(implab_nodes_command_next(id, &cmd));
	}
	events_of(0xff, detail, sizeof(detail));
	zassert_equal(implab_nodes_command_next(id, &cmd), -ENOENT, "given up");
	zassert_false(implab_nodes_command_waiting(id, NULL));
	zassert_equal(events_of(IMPLAB_EVENT_NODE_COMMAND_RESULT, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "cmd=ping"), "%s", detail);
	zassert_equal(last_result, IMPLAB_ERROR_NODE_NOT_REACHED, "never answered: out of reach");

	/* "forget" confirmed: the node is removed. */
	zassert_ok(implab_nodes_command(id, IMPLAB_IMPTALK_CMD_FORGET, 0));
	zassert_ok(implab_nodes_command_next(id, &cmd));
	st.cmd_counter = cmd.counter;
	st.result = IMPLAB_ERROR_NONE;
	zassert_ok(implab_nodes_status(id, &st, 3000));
	struct implab_node node;

	zassert_equal(implab_nodes_get(id, &node), -ENOENT, "removed after it confirmed");
}

ZTEST(implab_nodes, test_9d_warning_settings)
{
	uint16_t ids[8];
	struct implab_node_warnings w;
	struct implab_imptalk_status st = {.interval_s = 10};
	uint8_t uuid[16], key[32];
	uint16_t id, again;

	/* A node of its own, so the others' state does not matter. */
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));

	for (size_t i = 0; known >= CONFIG_IMPLAB_NODES_MAX && i < known; i++) {
		implab_nodes_remove(ids[i]); /* make room */
	}
	uuid_of(20, uuid);
	key_of(20, key);
	zassert_ok(implab_nodes_add(uuid, key, sys_list, ARRAY_SIZE(sys_list), &id));
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_equal(w.no_data_n, IMPLAB_NODES_NO_DATA_DEFAULT, "default: 2 missed reports");
	zassert_false(w.offline);
	zassert_false(w.rules[0].above_on || w.rules[0].below_on, "thresholds off by default");

	/* N missed reports: silent after N x interval + 1 s. */
	zassert_ok(implab_nodes_status(id, &st, 0));
	zassert_equal(implab_nodes_silent_ms(id), 21000);
	w.no_data_n = 3;
	w.rules[0] = (struct implab_warning_rule){.above_on = true, .above = 450, .hysteresis = 5, .delay_s = 60};
	zassert_ok(implab_nodes_warnings_set(id, &w));
	zassert_equal(implab_nodes_silent_ms(id), 31000);

	/* Kept over a restart. */
	zassert_ok(implab_config_init(), "settings loaded again, as at a restart");
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_equal(w.no_data_n, 3);
	zassert_true(w.rules[0].above_on && w.rules[0].above == 450 && w.rules[0].delay_s == 60);

	/* Invalid settings are refused. */
	struct implab_node_warnings bad = w;

	bad.no_data_n = 0;
	zassert_equal(implab_nodes_warnings_set(id, &bad), -EINVAL);
	bad = w;
	bad.rules[1] = (struct implab_warning_rule){.above_on = true, .below_on = true, .above = 10, .below = 20};
	zassert_equal(implab_nodes_warnings_set(id, &bad), -EINVAL, "below over above");
	zassert_equal(implab_nodes_warnings_set(0xffff, &w), -ENOENT);

	/* Joined again with the same list: kept; with another list: the rules start empty, N stays. */
	zassert_ok(implab_nodes_add(uuid, key, sys_list, ARRAY_SIZE(sys_list), &again));
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_true(w.rules[0].above_on, "same list: rules kept");
	zassert_ok(implab_nodes_add(uuid, key, sys_list, 1, &again));
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_false(w.rules[0].above_on, "another list: rules cleared");
	zassert_equal(w.no_data_n, 3, "N kept");
	zassert_ok(implab_nodes_remove(id));
}

ZTEST(implab_nodes, test_9e_warnings_and_offline)
{
	struct implab_node_warnings w;
	struct implab_node_warning_active act[4];
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	uint8_t uuid[16], key[32];
	uint16_t id, back;
	/* sys_list: quantity 0 = mcu_temperature (1 decimal), 1 = uptime. */
	struct implab_imptalk_readings r = {
		.count = 2, .values = {{.sensor = 0, .quantity = 0, .value = 400}, {.sensor = 0, .quantity = 1, .value = 9}}};

	uuid_of(21, uuid);
	key_of(21, key);
	zassert_ok(implab_nodes_add(uuid, key, sys_list, ARRAY_SIZE(sys_list), &id));
	zassert_ok(implab_nodes_warnings_get(id, &w));
	w.rules[0] = (struct implab_warning_rule){.above_on = true, .above = 450, .hysteresis = 5};
	zassert_ok(implab_nodes_warnings_set(id, &w));
	events_of(0xff, detail, sizeof(detail));

	implab_nodes_warnings_readings(id, &r, 1000);
	zassert_equal(implab_nodes_warnings_active(id, act, ARRAY_SIZE(act)), 0, "40.0 is not above 45.0");
	r.values[0].value = 461;
	implab_nodes_warnings_readings(id, &r, 2000);
	zassert_equal(implab_nodes_warnings_active(id, act, ARRAY_SIZE(act)), 1);
	zassert_true(act[0].node_id == id && act[0].quantity == 0 && act[0].kind == IMPLAB_WARNING_ABOVE &&
		     act[0].since_ms == 2000);
	zassert_equal(implab_nodes_warnings_active(0, act, ARRAY_SIZE(act)), 1, "all nodes");
	zassert_equal(events_of(IMPLAB_EVENT_WARNING, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "q=mcu_temperature limit=max value=46.1"), "%s", detail);
	r.values[0].value = 440;
	implab_nodes_warnings_readings(id, &r, 3000);
	zassert_equal(implab_nodes_warnings_active(id, act, ARRAY_SIZE(act)), 0, "below 44.5: ended");
	zassert_equal(events_of(IMPLAB_EVENT_WARNING_CLEARED, detail, sizeof(detail)), 1);
	struct implab_node_warning_past past[IMPLAB_NODES_WARNING_HISTORY];

	zassert_equal(implab_nodes_warnings_past(id, past, ARRAY_SIZE(past)), 1, "in the history of the node");
	zassert_true(past[0].quantity == 0 && past[0].kind == IMPLAB_WARNING_ABOVE && past[0].since_ms == 2000 &&
		     past[0].end_ms == 3000, "%lld - %lld", past[0].since_ms, past[0].end_ms);

	/* Offline: no warnings; when it sends it is online again by itself, once told to the screen. */
	r.values[0].value = 470;
	implab_nodes_warnings_readings(id, &r, 4000);
	zassert_ok(implab_nodes_warnings_get(id, &w));
	w.offline = true;
	zassert_ok(implab_nodes_warnings_set(id, &w));
	zassert_equal(events_of(IMPLAB_EVENT_NODE_OFFLINE, detail, sizeof(detail)), 1);
	zassert_equal(implab_nodes_warnings_active(id, act, ARRAY_SIZE(act)), 0, "offline: no warnings");
	zassert_false(implab_nodes_back_online(&back));
	implab_nodes_warnings_readings(id, &r, 5000);
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_false(w.offline, "online again by itself");
	zassert_equal(events_of(IMPLAB_EVENT_NODE_ONLINE, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "by=messages"), "%s", detail);
	zassert_true(implab_nodes_back_online(&back) && back == id, "told once");
	zassert_false(implab_nodes_back_online(&back));
	zassert_equal(implab_nodes_warnings_active(id, act, ARRAY_SIZE(act)), 1, "its values are checked again");
	zassert_ok(implab_config_init(), "as at a restart");
	zassert_ok(implab_nodes_warnings_get(id, &w));
	zassert_false(w.offline, "online kept in flash");
	zassert_ok(implab_nodes_remove(id));
}

ZTEST(implab_nodes, test_9f_sensor_types)
{
	static const char text[] = "i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/uptime/0";
	struct implab_node_quantity list[IMPLAB_IMPTALK_MAX_VALUES];
	struct implab_node_models models;
	struct implab_node_history h;
	char line[IMPLAB_NODES_HISTORY_LINE_MAX + 1];
	char model[IMPLAB_NODES_MODEL_MAX + 1];
	uint8_t uuid[16], key[32];
	uint16_t id;
	int n = implab_nodes_parse_list_models(text, sizeof(text) - 1, list, ARRAY_SIZE(list), &models);

	zassert_equal(n, 3);
	zassert_str_equal(list[0].sensor_name, "i2c0-38", "the sensor id without its type");
	zassert_equal(list[1].sensor, 0, "the same sensor");
	zassert_str_equal(models.name[0], "AHT10");
	zassert_str_equal(models.name[1], "", "sys: no type");
	zassert_equal(implab_nodes_parse_list(text, sizeof(text) - 1, list, ARRAY_SIZE(list)), 3, "also without models");
	zassert_equal(implab_nodes_parse_list_models("i2c0-38:/t/1", 12, list, ARRAY_SIZE(list), &models), -EINVAL,
		      "an empty type");
	zassert_equal(implab_nodes_parse_list_models("i2c0-38:A,B/t/1", 15, list, ARRAY_SIZE(list), &models), -EINVAL,
		      "a comma would break the CSV");
	zassert_equal(implab_nodes_parse_list_models("i2c0-38:ABCDEFGHIJKLMNOP/t/1", 28, list, ARRAY_SIZE(list), &models),
		      -EINVAL, "too long");

	/* Kept with the node, over a restart; written to NODES.CSV with the list. */
	while (implab_nodes_history_peek(&h)) {
		implab_nodes_history_commit();
	}
	n = implab_nodes_parse_list_models(text, sizeof(text) - 1, list, ARRAY_SIZE(list), &models);
	uuid_of(22, uuid);
	key_of(22, key);
	zassert_ok(implab_nodes_add_models(uuid, key, list, (uint8_t)n, &models, NULL, 0, NULL, &id));
	zassert_ok(implab_config_init(), "as at a restart");
	zassert_ok(implab_nodes_sensor_model(id, 0, model, sizeof(model)));
	zassert_str_equal(model, "AHT10");
	zassert_ok(implab_nodes_sensor_model(id, 1, model, sizeof(model)));
	zassert_str_equal(model, "");
	zassert_true(implab_nodes_history_peek(&h));
	zassert_true(implab_nodes_history_format(&h, line, sizeof(line)) > 0);
	TC_PRINT("%s", line);
	zassert_not_null(strstr(line, ",i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/uptime/0,"),
			 "%s", line);
	implab_nodes_history_commit();
	zassert_ok(implab_nodes_remove(id));
}

ZTEST(implab_nodes, test_9g_screen_order)
{
	uint16_t ids[8];
	size_t n = implab_nodes_list(ids, ARRAY_SIZE(ids));

	for (size_t i = 0; i < n; i++) {
		zassert_ok(implab_nodes_remove(ids[i]));
	}
	uint16_t a = join(30), b = join(31), c = join(32);

	zassert_equal(implab_nodes_list(ids, ARRAY_SIZE(ids)), 3);
	zassert_true(ids[0] == a && ids[1] == b && ids[2] == c, "lowest first before any move");

	zassert_ok(implab_nodes_move(c, -1));
	zassert_ok(implab_nodes_move(c, -1));
	zassert_equal(implab_nodes_list(ids, ARRAY_SIZE(ids)), 3);
	zassert_true(ids[0] == c && ids[1] == a && ids[2] == b, "c moved to the top");
	zassert_equal(implab_nodes_move(c, -1), -EINVAL, "already the first");
	zassert_equal(implab_nodes_move(b, 1), -EINVAL, "already the last");
	zassert_equal(implab_nodes_move(a, 2), -EINVAL, "one place at a time");
	zassert_equal(implab_nodes_move(999, 1), -ENOENT);

	zassert_ok(implab_config_init(), "as at a restart");
	zassert_equal(implab_nodes_list(ids, ARRAY_SIZE(ids)), 3);
	zassert_true(ids[0] == c && ids[1] == a && ids[2] == b, "the order kept in flash");

	/* A removed node leaves the order; a new one comes at the end. */
	zassert_ok(implab_nodes_remove(a));
	uint16_t d = join(33);

	zassert_equal(implab_nodes_list(ids, ARRAY_SIZE(ids)), 3);
	zassert_true(ids[0] == c && ids[1] == b && ids[2] == d, "%u %u %u", ids[0], ids[1], ids[2]);
	zassert_ok(implab_nodes_move(d, -1));
	zassert_equal(implab_nodes_list(ids, 2), 2, "a shorter list: the first ones");
	zassert_true(ids[0] == c && ids[1] == d);
}

/* Error codes (include/implab/errors.h): own texts, ASCII, short; unknown codes by kind, then by area. */
ZTEST(implab_nodes, test_9h_error_codes)
{
	static const int32_t known[] = {
		IMPLAB_ERROR_NO_SENSOR,         IMPLAB_ERROR_SENSOR_READ,       IMPLAB_ERROR_OUT_OF_RANGE,
		IMPLAB_ERROR_BATTERY_LOW,       IMPLAB_ERROR_NODE_NOT_REACHED,  IMPLAB_ERROR_NODE_UNSUPPORTED,
		IMPLAB_ERROR_JOIN_INVALID,      IMPLAB_ERROR_JOIN_NOT_TAKEN,    IMPLAB_ERROR_NEXUS,
		IMPLAB_ERROR_NEXUS_SAVE,       IMPLAB_ERROR_NODES_FULL,        IMPLAB_ERROR_NODE_SAVE,
		IMPLAB_ERROR_CMD_UNSUPPORTED,   IMPLAB_ERROR_CMD_INVALID,       IMPLAB_ERROR_CMD_REPLACED,
	};
	/* Security codes (kind 9): their own texts too, and recognised as security. */
	static const int32_t security[] = {
		IMPLAB_ERROR_PIN_WRONG, IMPLAB_ERROR_PIN_LOCKED, IMPLAB_ERROR_NODE_BAD_SIGNATURE, IMPLAB_ERROR_NODE_REPLAYED,
	};

	for (size_t i = 0; i < ARRAY_SIZE(security); i++) {
		const char *t = implab_error_text(security[i]);

		zassert_true(implab_error_is_security(security[i]), IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(security[i]));
		zassert_true(strlen(t) > 0 && strlen(t) <= IMPLAB_ERROR_TEXT_MAX, "%s", t);
		zassert_true(strcmp(t, "security alert") != 0, IMPLAB_CODE_FMT ": its own text",
			     IMPLAB_CODE_ARG(security[i]));
	}

	for (size_t i = 0; i < ARRAY_SIZE(known); i++) {
		const char *t = implab_error_text(known[i]);

		/* 4 digits, within an area of the project (1-6). */
		zassert_true(known[i] >= 1000 && known[i] <= 6999, IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(known[i]));
		zassert_true(strlen(t) > 0 && strlen(t) <= IMPLAB_ERROR_TEXT_MAX, "E%d: %s", (int)known[i], t);
		for (const char *c = t; *c != '\0'; c++) {
			zassert_true(*c >= ' ' && *c <= '~', "E%d: ASCII only", (int)known[i]);
		}
		for (size_t o = 0; o < i; o++) {
			zassert_true(known[o] != known[i] && strcmp(implab_error_text(known[o]), t) != 0, "E%d and E%d",
				     (int)known[o], (int)known[i]);
		}
	}
	/* The texts of kinds and areas (for unknown codes) fit too. */
	for (int32_t code = 1099; code <= 9999; code += 100) {
		zassert_true(strlen(implab_error_text(code)) <= IMPLAB_ERROR_TEXT_MAX, "E%d", (int)code);
	}
	/* The letter follows from the number: S below 1000 (success), E from 1000 (errors). */
	char code_text[12];

	snprintf(code_text, sizeof(code_text), IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(IMPLAB_SUCCESS));
	zassert_str_equal(code_text, "S0000");
	snprintf(code_text, sizeof(code_text), IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(IMPLAB_ERROR_CMD_INVALID));
	zassert_str_equal(code_text, "E3402");
	snprintf(code_text, sizeof(code_text), IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(101));
	zassert_str_equal(code_text, "S0101", "a later step of a longer operation");
	zassert_str_equal(implab_error_text(IMPLAB_SUCCESS), "done");
	zassert_str_equal(implab_error_text(101), "done", "an unknown success is still a success");
	zassert_str_equal(implab_error_text(-5), "error", "not a code");
	/* Kind 9 of every area: security, recognised from the number alone. */
	zassert_str_equal(implab_error_text(3950), "security alert");
	zassert_str_equal(implab_error_text(6999), "security alert");
	zassert_true(implab_error_is_security(3950) && implab_error_is_security(6999) && implab_error_is_security(5901));
	zassert_false(implab_error_is_security(IMPLAB_SUCCESS));
	zassert_true(implab_error_is_security(IMPLAB_SUCCESS_PIN_SET), "S0901: a success about security is kind 9 too");
	zassert_str_equal(implab_error_text(999), "security done", "an S09xx this firmware does not know");
	zassert_false(implab_error_is_security(101), "S0101: another success");
	for (size_t i = 0; i < ARRAY_SIZE(known); i++) {
		zassert_false(implab_error_is_security(known[i]), IMPLAB_CODE_FMT " is not security",
			      IMPLAB_CODE_ARG(known[i]));
	}
	zassert_equal(implab_error_area(IMPLAB_ERROR_SENSOR_READ), 1);
	zassert_equal(implab_error_kind(IMPLAB_ERROR_SENSOR_READ), 12);
	/* A code of a newer firmware: the text of its kind, else of its area. */
	zassert_str_equal(implab_error_text(1250), "sensor reading error");
	zassert_str_equal(implab_error_text(3299), "joining error");
	zassert_str_equal(implab_error_text(1899), "sensor error", "kind 8 of the sensor: no text of its own");
	zassert_str_equal(implab_error_text(9001), "extension error");
	zassert_str_equal(implab_error_text(7001), "error", "a reserved area");
	/* Without Bluetooth (this build): no join, no error. */
	zassert_equal(implab_nodes_ble_join_error(), IMPLAB_ERROR_NONE);
}

/* Refused messages: one event per node and code per hour at most, with repeats=K the refusals not written. */
ZTEST(implab_nodes, test_9i_refused_messages)
{
	uint16_t ids[8];
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	const int64_t t0 = 5000000;

	zassert_true(implab_nodes_list(ids, ARRAY_SIZE(ids)) > 0);
	uint16_t id = ids[0];
	char expected[48];

	events_of(0xff, detail, sizeof(detail));
	implab_nodes_refused(id, IMPLAB_ERROR_NODE_BAD_SIGNATURE, t0);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_REFUSED, detail, sizeof(detail)), 1, "the first at once");
	snprintf(expected, sizeof(expected), "node=%u", id);
	zassert_str_equal(detail, expected);
	zassert_equal(last_result, IMPLAB_ERROR_NODE_BAD_SIGNATURE);
	zassert_true(implab_event_is_audit(IMPLAB_EVENT_NODE_REFUSED), "kept in the security log too");

	/* A flood within the hour: no events, only counted. */
	for (int i = 1; i <= 50; i++) {
		implab_nodes_refused(id, IMPLAB_ERROR_NODE_BAD_SIGNATURE, t0 + i * 1000);
	}
	zassert_equal(events_of(IMPLAB_EVENT_NODE_REFUSED, detail, sizeof(detail)), 0, "not one per message");

	/* Another code has its own limit. */
	implab_nodes_refused(id, IMPLAB_ERROR_NODE_REPLAYED, t0 + 60000);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_REFUSED, detail, sizeof(detail)), 1);
	snprintf(expected, sizeof(expected), "node=%u", id);
	zassert_str_equal(detail, expected);
	zassert_equal(last_result, IMPLAB_ERROR_NODE_REPLAYED);
	zassert_equal(IMPLAB_NODES_REFUSED_EVERY_MS, IMPLAB_EVENT_REPEAT_EVERY_MS, "one window for all repeats");

	/* After the hour: the next one, with the refusals since the last event. */
	implab_nodes_refused(id, IMPLAB_ERROR_NODE_BAD_SIGNATURE, t0 + IMPLAB_NODES_REFUSED_EVERY_MS);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_REFUSED, detail, sizeof(detail)), 1);
	snprintf(expected, sizeof(expected), "node=%u repeats=50", id);
	zassert_str_equal(detail, expected, "the 50 between, not this one");

	implab_nodes_refused(0xffff, IMPLAB_ERROR_NODE_BAD_SIGNATURE, t0);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_REFUSED, detail, sizeof(detail)), 0, "an unknown node: nothing");
}

/*
 * The message types a node named when joining: only those are taken from it. Without a list (implab_nodes_add()):
 * readings and status, what every node sends.
 */
ZTEST(implab_nodes, test_9j_message_types)
{
	static const uint8_t only_readings[] = {IMPLAB_IMPTALK_READINGS};
	uint16_t ids[8];
	struct implab_node node;
	uint16_t id;

	zassert_true(implab_nodes_list(ids, ARRAY_SIZE(ids)) > 0);
	zassert_ok(implab_nodes_get(ids[0], &node));
	zassert_true(implab_nodes_sends(node.id, IMPLAB_IMPTALK_READINGS));
	zassert_true(implab_nodes_sends(node.id, IMPLAB_IMPTALK_STATUS));
	zassert_false(implab_nodes_sends(node.id, IMPLAB_IMPTALK_ACK), "only the nexus sends those");
	zassert_false(implab_nodes_sends(0xffff, IMPLAB_IMPTALK_READINGS), "an unknown node: nothing");

	/* Joined again, naming only readings. */
	zassert_ok(implab_nodes_add_models(node.uuid, node.key, node.quantities, node.count, NULL, only_readings,
					   ARRAY_SIZE(only_readings), NULL, &id));
	zassert_equal(id, node.id, "the same node");
	zassert_true(implab_nodes_sends(id, IMPLAB_IMPTALK_READINGS));
	zassert_false(implab_nodes_sends(id, IMPLAB_IMPTALK_STATUS), "not named: not taken");
	zassert_ok(implab_config_init(), "as at a restart");
	zassert_true(implab_nodes_sends(id, IMPLAB_IMPTALK_READINGS), "kept in flash");
	zassert_false(implab_nodes_sends(id, IMPLAB_IMPTALK_STATUS));
	zassert_equal(implab_nodes_add_models(node.uuid, node.key, node.quantities, node.count, NULL, only_readings, 0,
					      NULL, &id),
		      -EINVAL, "no types");
	memset(node.key, 0, sizeof(node.key));
}

/*
 * Acknowledgements: a new message always; the same one again (the node repeats it: its acknowledgement was lost)
 * at most IMPLAB_NODES_ACKS_MAX times in all, so a node that keeps repeating does not keep the nexus's radio busy.
 */
ZTEST(implab_nodes, test_9k_acknowledgements)
{
	uint16_t ids[8];

	zassert_true(implab_nodes_list(ids, ARRAY_SIZE(ids)) > 0);
	uint16_t id = ids[0];

	zassert_true(implab_nodes_ack(id, 100, true), "a new message");
	for (int i = 1; i < IMPLAB_NODES_ACKS_MAX; i++) {
		zassert_true(implab_nodes_ack(id, 100, false), "repeat %d: answered again", i);
	}
	zassert_false(implab_nodes_ack(id, 100, false), "no more for this message");
	zassert_true(implab_nodes_ack(id, 101, true), "the next message: counted again");
	zassert_true(implab_nodes_ack(id, 102, false), "a repeat of a message not answered yet: answered");
	zassert_false(implab_nodes_ack(0xffff, 1, true), "an unknown node: nothing");
}

/*
 * The node information: put together from its parts in order, kept in flash, a firmware change is an event (another
 * build of the same version is kept, but is no event).
 */
ZTEST(implab_nodes, test_9l_node_info)
{
	struct implab_imptalk_node_info info = {.firmware = {0, 0, 1, 0},
						.type = "IL-TH1",
						.board = "xiao_esp32c6",
						.link = "BLE",
						.interval_s = 20,
						.description = "temperature and humidity (AHT10)",
						.build = "0123456789ab-dirty"};
	struct implab_imptalk_node_info out;
	uint8_t stream[IMPLAB_IMPTALK_INFO_MAX];
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	uint16_t ids[8];

	zassert_true(implab_nodes_list(ids, ARRAY_SIZE(ids)) > 0);
	uint16_t id = ids[0];

	zassert_equal(implab_nodes_info_get(0xffff, &out), -ENOENT);
	history_drop();

	int len = implab_imptalk_node_info_write(&info, stream, sizeof(stream));
	int parts = DIV_ROUND_UP(len, IMPLAB_IMPTALK_INFO_PART_DATA);

	zassert_true(parts >= 2);
	events_of(0xff, detail, sizeof(detail));
	for (int i = 0; i < parts; i++) {
		struct implab_imptalk_info_part p = {.part = i, .parts = parts};

		p.len = MIN(len - i * IMPLAB_IMPTALK_INFO_PART_DATA, IMPLAB_IMPTALK_INFO_PART_DATA);
		memcpy(p.data, &stream[i * IMPLAB_IMPTALK_INFO_PART_DATA], p.len);
		zassert_equal(implab_nodes_info_part(id, &p), i + 1 < parts ? 0 : 1, "part %d", i);
	}
	zassert_ok(implab_nodes_info_get(id, &out));
	zassert_str_equal(out.type, "IL-TH1");
	zassert_str_equal(out.description, info.description);
	zassert_equal(implab_nodes_interval(id), 20, "the interval from it: no need to ask the node");
	zassert_equal(events_of(IMPLAB_EVENT_NODE_FIRMWARE, detail, sizeof(detail)), 0, "the first one: no change");
	/* Joined without a code (a test node), now one: a "known" line with it for NODES.CSV. */
	zassert_true(history_line(IMPLAB_NODE_KNOWN, ",IL-TH1,"), "the code of the information");
	zassert_false(history_line(IMPLAB_NODE_KNOWN, ""), "one line");

	/* A part missing between: not taken; the next part 0 starts again. */
	struct implab_imptalk_info_part second = {.part = 1, .parts = parts, .len = 1};

	zassert_equal(implab_nodes_info_part(id, &second), -EINVAL);

	/* Kept in flash; another firmware is an event (also in the security log). */
	zassert_ok(implab_config_init(), "as at a restart");
	zassert_ok(implab_nodes_info_get(id, &out));
	zassert_str_equal(out.board, "xiao_esp32c6");
	zassert_str_equal(out.build, "0123456789ab-dirty");
	strcpy(info.build, "0.0.1-3-g0123456789ab");
	zassert_ok(implab_nodes_info_set(id, &info));
	zassert_equal(events_of(IMPLAB_EVENT_NODE_FIRMWARE, detail, sizeof(detail)), 0, "another build: no event");
	zassert_ok(implab_config_init(), "as at a restart");
	zassert_ok(implab_nodes_info_get(id, &out));
	zassert_str_equal(out.build, "0.0.1-3-g0123456789ab", "kept in flash");
	info.firmware[2] = 2;
	zassert_ok(implab_nodes_info_set(id, &info));
	zassert_equal(events_of(IMPLAB_EVENT_NODE_FIRMWARE, detail, sizeof(detail)), 1);
	char expected[48];

	snprintf(expected, sizeof(expected), "node=%u from=0.0.1 to=0.0.2", id);
	zassert_str_equal(detail, expected);
	zassert_true(implab_event_is_audit(IMPLAB_EVENT_NODE_FIRMWARE));
	zassert_false(history_line(IMPLAB_NODE_KNOWN, ""), "the same code: no line");

	/* Joined again with another code in the (not signed) join request: the signed information decides. */
	struct implab_node node;

	zassert_ok(implab_nodes_get(id, &node));
	zassert_ok(implab_nodes_add_models(node.uuid, node.key, node.quantities, node.count, NULL, NULL, 0, "IL-XX1",
					   &id));
	zassert_true(history_line(IMPLAB_NODE_JOINED, ",IL-XX1,"), "the code of the join request first");
	zassert_ok(implab_nodes_info_set(id, &info));
	zassert_true(history_line(IMPLAB_NODE_KNOWN, ",IL-TH1,"), "then the signed one");
	zassert_ok(implab_config_init(), "as at a restart");
	implab_nodes_history_known();
	struct implab_node_history h;
	bool found = false;

	while (implab_nodes_history_peek(&h)) {
		if (h.id == id) {
			found = true;
			zassert_str_equal(h.type, "IL-TH1", "after a restart: of the information in flash");
		}
		implab_nodes_history_commit();
	}
	zassert_true(found);
}

/*
 * Events a node sent: node_event with the code in the code column, readable fields for the codes the nexus knows,
 * node_event_cleared for the end of a state, arg=N for the others; the last link report for Node info.
 */
ZTEST(implab_nodes, test_9m_node_events)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	char expected[64];
	struct implab_node_link_report link;
	uint16_t ids[8];

	zassert_true(implab_nodes_list(ids, ARRAY_SIZE(ids)) > 0);
	uint16_t id = ids[0];
	const struct implab_imptalk_event start = {.code = IMPLAB_ERROR_NODE_RESET_WATCHDOG, .arg = 4};
	const struct implab_imptalk_event hot = {.code = IMPLAB_ERROR_NODE_TOO_HOT, .arg = 762};
	const struct implab_imptalk_event cool = {
		.code = IMPLAB_ERROR_NODE_TOO_HOT, .flags = IMPLAB_IMPTALK_EVENT_ENDED, .arg = 701};
	/* The link report: RSSI here at the node -60, at the nexus -63, 120 sent, 2 without an answer. */
	const struct implab_imptalk_event report = {
		.code = IMPLAB_SUCCESS_LINK_REPORT,
		.arg = (int32_t)((uint8_t)-60 | ((uint32_t)(uint8_t)-63 << 8) | (120u << 16) | (2u << 24))};
	const struct implab_imptalk_event own = {.code = 2801, .arg = -5};

	events_of(0xff, detail, sizeof(detail));
	zassert_equal(implab_nodes_link_report(id, &link), -ENOENT, "none yet");

	implab_nodes_node_event(id, &start, 0, 1000);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_EVENT, detail, sizeof(detail)), 1);
	zassert_equal(last_result, IMPLAB_ERROR_NODE_RESET_WATCHDOG, "the code in its column");
	snprintf(expected, sizeof(expected), "node=%u reason=watchdog", id);
	zassert_str_equal(detail, expected);

	implab_nodes_node_event(id, &hot, 3, 1000);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_EVENT, detail, sizeof(detail)), 1);
	snprintf(expected, sizeof(expected), "node=%u temp=76.2 age_s=3", id);
	zassert_str_equal(detail, expected, "with how long ago it happened");
	implab_nodes_node_event(id, &cool, 0, 1000);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_EVENT_CLEARED, detail, sizeof(detail)), 1, "the end of the state");
	zassert_equal(last_result, IMPLAB_ERROR_NODE_TOO_HOT, "the same code as its beginning");

	implab_nodes_node_event(id, &report, 0, 5000);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_EVENT, detail, sizeof(detail)), 1);
	snprintf(expected, sizeof(expected), "node=%u up=-63 down=-60 sent=120 unacked=2", id);
	zassert_str_equal(detail, expected);
	zassert_ok(implab_nodes_link_report(id, &link));
	zassert_true(link.up == -63 && link.down == -60 && link.sent == 120 && link.unacked == 2 && link.at_ms == 5000);

	implab_nodes_node_event(id, &own, 0, 1000);
	zassert_equal(events_of(IMPLAB_EVENT_NODE_EVENT, detail, sizeof(detail)), 1);
	snprintf(expected, sizeof(expected), "node=%u arg=-5", id);
	zassert_str_equal(detail, expected, "a node type's own code: the nexus shows the argument");
	zassert_false(implab_event_is_audit(IMPLAB_EVENT_NODE_EVENT), "only its security codes (kind 9) are");
}

/*
 * The test vectors of the card format (doc/card.md, "Test vectors", doc/card-example/IMPLAB/NODES.CSV): the same
 * lines from the same history, byte for byte. Their checksums were worked out by zlib.crc32.
 */
ZTEST(implab_nodes, test_card_vectors)
{
	static const char joined[] =
		"2026-11-23T16:00:04+01:00,,joined,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,node-1,"
		"i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0,9576edf8\r\n";
	static const char renamed[] =
		"2026-11-23T16:01:30+01:00,,renamed,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,Cellar,,4241ec4b\r\n";
	struct implab_node_history h = {
		.time = {2026, 11, 23, 16, 0, 4, true, 60},
		.event = IMPLAB_NODE_JOINED,
		.id = 1,
		.uuid = {0x31, 0x5c, 0xaf, 0x81, 0x6c, 0x1e, 0x4a, 0x2b, 0x9d, 0x3f, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab},
		.type = "IL-TH1",
		.name = "node-1",
		.count = 4,
		.quantities = {{0, 0, 2, "i2c0-38", "temperature"},
			       {0, 1, 1, "i2c0-38", "relative_humidity"},
			       {1, 0, 1, "sys", "mcu_temperature"},
			       {1, 1, 0, "sys", "uptime"}},
		.models = {.name = {"AHT10"}},
	};
	char line[IMPLAB_NODES_HISTORY_LINE_MAX + 1];

	zassert_equal(implab_nodes_history_format(&h, line, sizeof(line)), (int)strlen(joined));
	zassert_str_equal(line, joined);

	h.time = (struct implab_datetime){2026, 11, 23, 16, 1, 30, true, 60};
	h.event = IMPLAB_NODE_RENAMED;
	strcpy(h.name, "Cellar");
	h.count = 0;
	zassert_equal(implab_nodes_history_format(&h, line, sizeof(line)), (int)strlen(renamed));
	zassert_str_equal(line, renamed);
}

ZTEST_SUITE(implab_nodes, NULL, setup, NULL, NULL, NULL);
