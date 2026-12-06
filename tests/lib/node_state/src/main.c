/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The node's own state (include/implab/node_state.h): node_uuid made once and kept, joining, the counter
 * never repeating over restarts, forgetting the nexus keeps the node_uuid, a changed list of quantities,
 * the version of the settings layout.
 */

#include <string.h>

#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include <implab/node_state.h>

#define LIST     "sys/mcu_temperature/1;sys/uptime/0"
#define NEW_LIST "i2c0-38/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0"

static uint8_t first_uuid[IMPLAB_IMPTALK_UUID_LEN];

static void *setup(void)
{
	const struct flash_area *fa;

	zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &fa));
	zassert_ok(flash_area_erase(fa, 0, fa->fa_size));
	flash_area_close(fa);
	zassert_ok(implab_node_state_init());
	return NULL;
}

ZTEST(implab_node_state, test_1_uuid_made_once)
{
	uint8_t again[IMPLAB_IMPTALK_UUID_LEN];
	static const uint8_t zero[IMPLAB_IMPTALK_UUID_LEN];

	implab_node_state_uuid(first_uuid);
	zassert_false(memcmp(first_uuid, zero, sizeof(zero)) == 0);
	zassert_equal(first_uuid[6] >> 4, 4, "UUID version 4");
	zassert_equal(first_uuid[8] >> 6, 2, "RFC 9562 variant");
	zassert_false(implab_node_state_joined(NULL, NULL), "not joined on the first start");

	zassert_ok(implab_node_state_init(), "as at the next start");
	implab_node_state_uuid(again);
	zassert_mem_equal(again, first_uuid, sizeof(again), "the same node_uuid after a restart");
}

ZTEST(implab_node_state, test_2_join_and_counter)
{
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN];
	uint8_t got[IMPLAB_IMPTALK_KEY_LEN];
	uint16_t id;

	memset(key, 0x5a, sizeof(key));
	zassert_equal(implab_node_state_join(0, key, LIST, sizeof(LIST) - 1), -EINVAL);
	zassert_ok(implab_node_state_join(7, key, LIST, sizeof(LIST) - 1));
	zassert_true(implab_node_state_joined(&id, got));
	zassert_equal(id, 7);
	zassert_mem_equal(got, key, sizeof(key));
	zassert_equal(implab_node_state_next_counter(), 1, "counts from 1 after joining");
	zassert_equal(implab_node_state_next_counter(), 2);
}

ZTEST(implab_node_state, test_3_counter_never_repeats_over_restarts)
{
	uint32_t last = 0;

	for (int restart = 0; restart < 3; restart++) {
		for (int i = 0; i < 40; i++) {
			uint32_t c = implab_node_state_next_counter();

			zassert_true(c > last, "counter %u after %u", c, last);
			last = c;
		}
		zassert_ok(implab_node_state_init(), "restart %d", restart);
		zassert_true(implab_node_state_joined(NULL, NULL), "still joined");
	}
	uint32_t c = implab_node_state_next_counter();

	zassert_true(c > last, "after a restart %u > %u", c, last);
}

ZTEST(implab_node_state, test_4_forget_keeps_uuid)
{
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];

	zassert_ok(implab_node_state_forget());
	zassert_false(implab_node_state_joined(NULL, NULL));
	zassert_ok(implab_node_state_init());
	zassert_false(implab_node_state_joined(NULL, NULL), "still forgotten after a restart");
	implab_node_state_uuid(uuid);
	zassert_mem_equal(uuid, first_uuid, sizeof(uuid), "the node_uuid stays");
}

ZTEST(implab_node_state, test_5_changed_list_of_quantities)
{
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {1};

	zassert_false(implab_node_state_list_changed(LIST, sizeof(LIST) - 1), "not joined: nothing to compare");
	zassert_ok(implab_node_state_join(3, key, LIST, sizeof(LIST) - 1));
	zassert_ok(implab_node_state_init(), "as at the next start");
	zassert_false(implab_node_state_list_changed(LIST, sizeof(LIST) - 1), "the same list after a restart");
	zassert_true(implab_node_state_list_changed(NEW_LIST, sizeof(NEW_LIST) - 1), "new firmware, another list");
}

ZTEST(implab_node_state, test_6_commands_and_interval)
{
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {2};

	zassert_ok(implab_node_state_join(4, key, LIST, sizeof(LIST) - 1));
	zassert_ok(implab_node_state_command(1), "the first command");
	zassert_equal(implab_node_state_command(1), -EALREADY, "the same again: answer, do not do it twice");
	zassert_ok(implab_node_state_command(5), "numbers may be skipped");
	zassert_equal(implab_node_state_command(3), -ESTALE, "older: a replay");
	zassert_ok(implab_node_state_init(), "as at the next start");
	zassert_equal(implab_node_state_command(5), -EALREADY, "kept over a restart");
	zassert_ok(implab_node_state_join(4, key, LIST, sizeof(LIST) - 1));
	zassert_ok(implab_node_state_command(1), "joined again: commands count from 1");

	zassert_equal(implab_node_state_interval(10), 10, "not set: the default");
	zassert_ok(implab_node_state_set_interval(60));
	zassert_ok(implab_node_state_init());
	zassert_equal(implab_node_state_interval(10), 60, "kept over a restart");
}

/* The settings layout version: written at the first start; a newer one is noticed and not overwritten, and the
 * node keeps its identity and its nexus. */
ZTEST(implab_node_state, test_7_settings_format)
{
	uint8_t newer = IMPLAB_NODE_STATE_FORMAT + 1;
	uint8_t current = IMPLAB_NODE_STATE_FORMAT;
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {3};
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];
	uint8_t again[IMPLAB_IMPTALK_UUID_LEN];
	uint16_t id;

	zassert_false(implab_node_state_format_newer(), "written at the first start");
	zassert_ok(implab_node_state_join(9, key, LIST, sizeof(LIST) - 1));
	implab_node_state_uuid(uuid);

	zassert_ok(settings_save_one("implab/node/format", &newer, sizeof(newer)));
	zassert_ok(implab_node_state_init(), "as at the next start");
	zassert_true(implab_node_state_format_newer());
	implab_node_state_uuid(again);
	zassert_mem_equal(uuid, again, sizeof(uuid), "the same node");
	zassert_true(implab_node_state_joined(&id, NULL) && id == 9, "still joined");

	zassert_ok(implab_node_state_init(), "not overwritten: still newer at the next start");
	zassert_true(implab_node_state_format_newer());
	zassert_ok(settings_save_one("implab/node/format", &current, sizeof(current)));
	zassert_ok(implab_node_state_init());
	zassert_false(implab_node_state_format_newer());
}

ZTEST_SUITE(implab_node_state, NULL, setup, NULL, NULL, NULL);
