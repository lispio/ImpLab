/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SD card thread (include/implab/storage.h) with a RAM disk named "SD": the card is found at start,
 * queued measurements reach the daily file with seq and node name, every card use is wrapped in the
 * bus lock, the state is reported, events and log text reach IMPLAB/EVENTS.CSV (a line cut by power
 * loss removed) and IMPLAB/LOG/ (with rotation), and node readings carry the node's name while the
 * history of the nodes reaches IMPLAB/NODES.CSV.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include <implab/config.h>
#include <implab/events.h>
#include <implab/nodes.h>
#include <implab/storage.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(test_card, LOG_LEVEL_INF);

static atomic_t locks;
static atomic_t unlocks;
static atomic_t depth_error;

static void bus_lock(void)
{
	if (atomic_get(&locks) != atomic_get(&unlocks)) {
		atomic_set(&depth_error, 1);
	}
	atomic_inc(&locks);
}

static void bus_unlock(void)
{
	atomic_inc(&unlocks);
}

static void submit(int32_t temperature)
{
	struct implab_record v[2] = {
		{.time = {2026, 11, 21, 14, 35, 7}, .node = 0, .sensor = "i2c0-44", .quantity = "temperature",
		 .value = temperature, .decimals = 2},
		{.time = {2026, 11, 21, 14, 35, 7}, .node = 0, .sensor = "i2c0-44",
		 .quantity = "relative_humidity", .value = 482, .decimals = 1},
	};

	zassert_ok(implab_storage_submit(v, ARRAY_SIZE(v)));
}

ZTEST(implab_storage_card, test_queued_measurements_reach_the_card)
{
	struct implab_storage_status st;
	static char text[2048];
	struct fs_file_t f;

	implab_storage_status(&st);
	zassert_equal(st.card, IMPLAB_CARD_OK, "card found at start");
	/* Other tests may have written measurements before (the order of tests is not fixed). */
	uint32_t first = st.next_seq;
	char expected[96];

	submit(2137);
	submit(2140);
	implab_storage_status(&st);
	zassert_equal(st.queued_values, 4, "waiting in RAM");

	k_sleep(K_MSEC(2500)); /* more than one write interval */
	implab_storage_status(&st);
	zassert_equal(st.queued_values, 0, "written");
	zassert_equal(st.next_seq, first + 2, "one seq per measurement");
	zassert_equal(st.lost_values, 0);
	zassert_equal(st.usage.level, IMPLAB_STORAGE_OK);
	zassert_true(st.free_kb > 0 && st.free_kb < 256, "free space of the 256 KB disk: %u KB", st.free_kb);

	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, "/SD:/IMPLAB/DATA/2026/20261121.CSV", FS_O_READ));
	ssize_t n = fs_read(&f, text, sizeof(text) - 1);

	fs_close(&f);
	zassert_true(n > 0);
	text[n] = '\0';
	TC_PRINT("%s", text);
	snprintf(expected, sizeof(expected), "\n%u,2026-11-21T14:35:07,,0,Imp Nexus,i2c0-44,temperature,21.37,", first);
	zassert_not_null(strstr(text, expected));
	snprintf(expected, sizeof(expected), "\n%u,2026-11-21T14:35:07,,0,Imp Nexus,i2c0-44,relative_humidity,48.2,",
		 first);
	zassert_not_null(strstr(text, expected), "the values of one measurement share the seq");
	snprintf(expected, sizeof(expected), "\n%u,2026-11-21T14:35:07,,0,Imp Nexus,i2c0-44,temperature,21.40,",
		 first + 1);
	zassert_not_null(strstr(text, expected));

	zassert_true(atomic_get(&locks) > 0, "the card is used under the bus lock");
	zassert_equal(atomic_get(&locks), atomic_get(&unlocks), "every lock released");
	zassert_false(atomic_get(&depth_error), "no nested locks");
}

/* Whole file into buf; returns its length (0 if missing). */
static size_t read_file(const char *path, char *buf, size_t size)
{
	struct fs_file_t f;

	fs_file_t_init(&f);
	if (fs_open(&f, path, FS_O_READ) != 0) {
		buf[0] = '\0';
		return 0;
	}
	ssize_t n = fs_read(&f, buf, size - 1);

	fs_close(&f);
	n = MAX(n, 0);
	buf[n] = '\0';
	return n;
}

ZTEST(implab_storage_card, test_events_and_log_on_the_card)
{
	static char text[4096];

	implab_event(IMPLAB_EVENT_TIME_SET, "by=user uptime=%u", 7);
	k_sleep(K_MSEC(2500));

	zassert_true(read_file("/SD:/IMPLAB/EVENTS.CSV", text, sizeof(text)) > 0, "EVENTS.CSV written");
	TC_PRINT("%s", text);
	zassert_equal(strncmp(text, IMPLAB_EVENT_HEADER IMPLAB_LINE_END, sizeof(IMPLAB_EVENT_HEADER IMPLAB_LINE_END) - 1), 0,
		      "header");
	zassert_not_null(strstr(text, IMPLAB_LINE_END), "lines end with CR LF");
	zassert_not_null(strstr(text, ",card_inserted,S0000,size_mb=0,"), "event from the card thread, with its code");
	zassert_not_null(strstr(text, ",time_set,S0000,by=user uptime=7,"));

	zassert_true(read_file("/SD:/IMPLAB/LOG/LOG0.LOG", text, sizeof(text)) > 0, "LOG0.LOG written");
	zassert_not_null(strstr(text, "event time_set S0000 by=user uptime=7"), "events are also in the log");
}

/* Appends @p arg to EVENTS.CSV in the card thread, as power loss leaves a line cut. */
static int cut_event_line(const char *mount, void *arg)
{
	char path[32];
	struct fs_file_t f;
	size_t len = strlen(arg);
	int ret;

	snprintf(path, sizeof(path), "%s/IMPLAB/EVENTS.CSV", mount);
	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_WRITE | FS_O_APPEND);
	if (ret == 0) {
		ret = fs_write(&f, arg, len) == (ssize_t)len ? 0 : -EIO;
		fs_close(&f);
	}
	return ret;
}

ZTEST(implab_storage_card, test_cut_event_line_removed)
{
	static char cut[] = "2026-11-21T19:00:00,,time_set,S0000,by=us";
	static char text[4096];

	implab_event(IMPLAB_EVENT_TIME_SET, "by=user uptime=%u", 1);
	k_sleep(K_MSEC(2500)); /* EVENTS.CSV on the card */
	zassert_ok(implab_storage_job(cut_event_line, cut));

	implab_event(IMPLAB_EVENT_TIME_SET, "by=user uptime=%u", 8);
	k_sleep(K_MSEC(2500));
	zassert_true(read_file("/SD:/IMPLAB/EVENTS.CSV", text, sizeof(text)) > 0);
	zassert_is_null(strstr(text, "by=us2"), "the cut line not glued to the next one");
	zassert_not_null(strstr(text, ",time_set,S0000,by=user uptime=8,"));
}

/* Events read back by the card thread (static: the card thread may use them until done). */
static struct implab_event_rec read_events[4];
static int read_count;

static bool take_event(const char *line, void *user)
{
	ARG_UNUSED(user);
	if (implab_event_parse(line, &read_events[read_count]) == 0) {
		read_count++;
	}
	return read_count < (int)ARRAY_SIZE(read_events);
}

ZTEST(implab_storage_card, test_events_read_back)
{
	static struct implab_storage_read req = {.path = "IMPLAB/EVENTS.CSV", .line = take_event};

	implab_event(IMPLAB_EVENT_NODE_JOINED, "node=1 again=0");
	implab_event(IMPLAB_EVENT_NODE_JOINED, "node=2 again=0");
	k_sleep(K_MSEC(2500)); /* written to the card */

	read_count = 0;
	req.pos = -1;
	zassert_ok(implab_storage_read_start(&req));
	zassert_equal(implab_storage_read_start(&req), -EBUSY, "one request at a time");
	for (int i = 0; i < 30 && !implab_storage_read_done(&req); i++) {
		k_sleep(K_MSEC(100));
	}
	zassert_true(implab_storage_read_done(&req), "the card thread answers");
	zassert_true(req.result >= 2, "%d", req.result);
	zassert_true(read_count >= 2);
	zassert_equal(read_events[0].code, IMPLAB_EVENT_NODE_JOINED);
	zassert_str_equal(read_events[0].detail, "node=2 again=0", "newest first");
	zassert_str_equal(read_events[1].detail, "node=1 again=0");
	zassert_true(req.pos > 0, "the next page goes on before these");
}

ZTEST(implab_storage_card, test_log_files_rotate)
{
	static char text[4096];

	/* More than one 1 KB log file. */
	for (int i = 0; i < 40; i++) {
		LOG_INF("rotation test line %d", i);
		k_sleep(K_MSEC(60));
	}
	k_sleep(K_MSEC(2500));

	size_t log0 = read_file("/SD:/IMPLAB/LOG/LOG0.LOG", text, sizeof(text));
	size_t log1 = read_file("/SD:/IMPLAB/LOG/LOG1.LOG", text, sizeof(text));

	TC_PRINT("LOG0.LOG %u B, LOG1.LOG %u B\n", (unsigned int)log0, (unsigned int)log1);
	zassert_true(log1 >= 1024, "the full file moved to LOG1");
	zassert_true(log0 < 1024 + 512, "LOG0 started again");
	zassert_equal(read_file("/SD:/IMPLAB/LOG/LOG2.LOG", text, sizeof(text)), 0,
		      "only CONFIG_IMPLAB_STORAGE_LOG_FILES files");
}

ZTEST(implab_storage_card, test_invalid_submit)
{
	struct implab_record v = {0};

	zassert_equal(implab_storage_submit(&v, 0), -EINVAL);
	zassert_equal(implab_storage_submit(NULL, 1), -EINVAL);
}

ZTEST(implab_storage_card, test_nodes_on_the_card)
{
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 1, .sensor_name = "sys", .name = "mcu_temperature"},
	};
	static char text[4096];
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x31, 0x5c};
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {7};
	uint16_t id;

	zassert_ok(implab_nodes_add(uuid, key, list, 1, &id));
	zassert_ok(implab_nodes_set_name(id, "Cellar"));

	/* A node's reading gets the node's name when it is written. */
	struct implab_record v = {.time = {2026, 11, 24, 10, 0, 5}, .node = id, .sensor = "sys",
				  .quantity = "mcu_temperature", .value = 364, .decimals = 1};

	zassert_ok(implab_storage_submit(&v, 1));
	k_sleep(K_MSEC(2500));

	zassert_true(read_file("/SD:/IMPLAB/DATA/2026/20261124.CSV", text, sizeof(text)) > 0);
	zassert_not_null(strstr(text, ",Cellar,sys,mcu_temperature,36.4,"), "the node's name in the data");

	zassert_true(read_file("/SD:/IMPLAB/NODES.CSV", text, sizeof(text)) > 0, "NODES.CSV written");
	TC_PRINT("%s", text);
	zassert_equal(strncmp(text, IMPLAB_NODES_HISTORY_HEADER IMPLAB_LINE_END,
			      sizeof(IMPLAB_NODES_HISTORY_HEADER IMPLAB_LINE_END) - 1),
		      0);
	zassert_not_null(strstr(text, ",joined,"));
	zassert_not_null(strstr(text, ",renamed,"));
	zassert_not_null(strstr(text, "315c0000-"), "node_uuid");
	zassert_not_null(strstr(text, ",Cellar,"));
	zassert_is_null(strstr(text, "0707"), "never the key");
}

static void *setup(void)
{
	const struct flash_area *fa;

	/* Settings (known nodes) in an empty simulated flash. */
	zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &fa));
	zassert_ok(flash_area_erase(fa, 0, fa->fa_size));
	flash_area_close(fa);
	zassert_ok(implab_config_init());

	/* A new "card" with FAT, as the user would prepare it on a computer. */
	zassert_ok(fs_mkfs(FS_FATFS, (uintptr_t)"SD:", NULL, 0));
	zassert_ok(implab_storage_start(bus_lock, bus_unlock));
	return NULL;
}

ZTEST_SUITE(implab_storage_card, NULL, setup, NULL, NULL, NULL);
