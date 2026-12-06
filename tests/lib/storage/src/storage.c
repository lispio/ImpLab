/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reading storage (include/implab/storage.h) on a FAT file system in RAM: folders and daily files, seq
 * that never repeats (restart, clock set back, damaged or missing CURRENT.TXT), recovery after power
 * loss (cut line, zeros at the end of the file, also of a .SUM file), lines ending with CR LF, and the card format
 * (IMPLAB/FORMAT.TXT: written on a new card; a newer or unreadable one, or none with an EVENTS.CSV, is not written).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ff.h>
#include <zephyr/fs/fs.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

#include <implab/storage.h>

#define MNT "/RAM:"

static FATFS fat;
static struct fs_mount_t mp = {
	.type = FS_FATFS,
	.fs_data = &fat,
	.mnt_point = MNT,
};

static char text[8192];

static const struct implab_datetime day21 = {2026, 11, 21, 14, 35, 7};
static const struct implab_datetime day25 = {2026, 11, 25, 9, 0, 0};

/* One measurement of two values (like a temperature and humidity sensor) at @p time. */
static int64_t store(const struct implab_datetime *time, bool uncertain)
{
	struct implab_record v[2] = {
		{.time = *time, .time_uncertain = uncertain, .node_name = "Imp Nexus", .sensor = "i2c0-44",
		 .quantity = "temperature", .value = 2137, .decimals = 2},
		{.time = *time, .time_uncertain = uncertain, .node_name = "Imp Nexus", .sensor = "i2c0-44",
		 .quantity = "relative_humidity", .value = 482, .decimals = 1},
	};

	return implab_storage_append(v, ARRAY_SIZE(v));
}

/* Whole file into text[]; returns its length or a negative error. */
static int read_file(const char *path)
{
	struct fs_file_t f;

	fs_file_t_init(&f);
	if (fs_open(&f, path, FS_O_READ) != 0) {
		return -ENOENT;
	}
	ssize_t n = fs_read(&f, text, sizeof(text) - 1);

	fs_close(&f);
	text[n > 0 ? n : 0] = '\0';
	return (int)n;
}

static void append_raw(const char *path, const void *data, size_t len)
{
	struct fs_file_t f;

	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, path, FS_O_WRITE | FS_O_APPEND));
	zassert_equal(fs_write(&f, data, len), (ssize_t)len);
	fs_close(&f);
}

/* Every line after the header is a valid record; returns the number of records and the seqs in order. */
static int check_records(const char *path, uint32_t *seqs, int max)
{
	zassert_true(read_file(path) > 0, "%s missing", path);
	zassert_equal(strncmp(text, IMPLAB_RECORD_HEADER IMPLAB_LINE_END, sizeof(IMPLAB_RECORD_HEADER IMPLAB_LINE_END) - 1),
		      0, "header expected in %s", path);

	int count = 0;

	for (char *line = strchr(text, '\n') + 1; *line != '\0';) {
		char *end = strchr(line, '\n');
		struct implab_record rec;

		if (end == NULL) {
			zassert_unreachable("line without newline in %s: %s", path, line);
			break;
		}
		zassert_equal(end[-1], '\r', "a line ending with CR LF in %s", path);
		*end = '\0';
		zassert_ok(implab_record_parse(line, &rec), "invalid record in %s: %s", path, line);
		if (count < max) {
			seqs[count] = rec.seq;
		}
		count++;
		line = end + 1;
	}
	return count;
}

static void reopen(void)
{
	zassert_ok(implab_storage_close());
	zassert_ok(implab_storage_open(MNT));
}

ZTEST(implab_storage, test_new_card_gets_folders_and_daily_file)
{
	uint32_t seqs[4];

	zassert_equal(store(&day21, false), 1, "first measurement has seq 1");
	zassert_equal(store(&day21, false), 2);
	zassert_ok(implab_storage_close());

	zassert_equal(check_records(MNT "/IMPLAB/DATA/2026/20261121.CSV", seqs, 4), 4, "2 x 2 values");
	zassert_true(seqs[0] == 1 && seqs[1] == 1 && seqs[2] == 2 && seqs[3] == 2, "one seq per measurement");
	zassert_true(read_file(MNT "/IMPLAB/DATA/CURRENT.TXT") > 0);
	TC_PRINT("CURRENT.TXT: %s", text);
	zassert_equal(strncmp(text, "2026/20261121.CSV,1,", 20), 0);
	zassert_ok(implab_storage_open(MNT));
}

ZTEST(implab_storage, test_seq_continues_after_restart)
{
	store(&day21, false);
	store(&day21, false);
	reopen();
	zassert_equal(implab_storage_next_seq(), 3);
	zassert_equal(store(&day21, false), 3);
}

ZTEST(implab_storage, test_new_day_new_file_and_uncertain_time)
{
	static const struct implab_datetime unset = {2000, 1, 1, 0, 2, 15};
	uint32_t seqs[2];

	store(&day21, false);
	store(&day25, false);
	store(&unset, true);
	zassert_ok(implab_storage_close());
	zassert_equal(check_records(MNT "/IMPLAB/DATA/2026/20261121.CSV", seqs, 2), 2);
	zassert_equal(check_records(MNT "/IMPLAB/DATA/2026/20261125.CSV", seqs, 2), 2);
	zassert_equal(seqs[0], 2);
	zassert_equal(check_records(MNT "/IMPLAB/DATA/2000/20000101.CSV", seqs, 2), 2);
	zassert_equal(seqs[0], 3);
	zassert_not_null(strstr(text, ",U,"), "time uncertain flag");
	zassert_ok(implab_storage_open(MNT));
}

ZTEST(implab_storage, test_clock_set_back_does_not_repeat_seq)
{
	store(&day25, false); /* seq 1 */
	store(&day21, false); /* seq 2: the user set the clock back; the newest file name is the 25th */
	reopen();
	zassert_equal(implab_storage_next_seq(), 3, "seq from the file being written, not the newest name");
}

ZTEST(implab_storage, test_damaged_or_missing_pointer_scans_all_files)
{
	store(&day25, false); /* seq 1 */
	store(&day21, false); /* seq 2 */
	zassert_ok(implab_storage_close());

	struct fs_file_t f;

	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, MNT "/IMPLAB/DATA/CURRENT.TXT", FS_O_WRITE));
	fs_write(&f, "2026/20261125.CSV,1,00000000\n", 29); /* wrong checksum */
	fs_close(&f);
	zassert_ok(implab_storage_open(MNT));
	zassert_equal(implab_storage_next_seq(), 3, "damaged pointer: all files checked");

	zassert_ok(implab_storage_close());
	zassert_ok(fs_unlink(MNT "/IMPLAB/DATA/CURRENT.TXT"));
	zassert_ok(implab_storage_open(MNT));
	zassert_equal(implab_storage_next_seq(), 3, "missing pointer: all files checked");
}

ZTEST(implab_storage, test_pointer_written_before_first_record)
{
	/* Power loss right after choosing a new file: CURRENT.TXT names an empty file. */
	store(&day21, false); /* seq 1 */
	store(&day21, false); /* seq 2 */
	zassert_ok(implab_storage_close());

	struct fs_file_t f;
	char pointer[48];
	int n = snprintf(pointer, sizeof(pointer), "2026/20261125.CSV,3,");

	snprintf(&pointer[n], sizeof(pointer) - n, "%08x\n", crc32_ieee((const uint8_t *)pointer, n - 1));
	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, MNT "/IMPLAB/DATA/CURRENT.TXT", FS_O_WRITE));
	fs_truncate(&f, 0);
	fs_write(&f, pointer, strlen(pointer));
	fs_close(&f);

	zassert_ok(implab_storage_open(MNT));
	zassert_equal(implab_storage_next_seq(), 3, "seq from CURRENT.TXT when its file has no records");
}

ZTEST(implab_storage, test_cut_line_is_removed)
{
	static const char cut[] = "3,2026-11-21T14:3";
	const char *path = MNT "/IMPLAB/DATA/2026/20261121.CSV";
	uint32_t seqs[8];

	store(&day21, false); /* seq 1 */
	store(&day21, false); /* seq 2 */
	zassert_ok(implab_storage_close());
	append_raw(path, cut, sizeof(cut) - 1); /* power loss while writing seq 3 */

	zassert_ok(implab_storage_open(MNT));
	zassert_equal(implab_storage_next_seq(), 3);
	zassert_equal(store(&day21, false), 3);
	zassert_ok(implab_storage_close());
	zassert_equal(check_records(path, seqs, 8), 6, "cut line removed, new records valid");
	zassert_equal(seqs[4], 3);
	zassert_ok(implab_storage_open(MNT));
}

ZTEST(implab_storage, test_zeros_after_power_loss_are_removed)
{
	static const char zeros[600];
	const char *path = MNT "/IMPLAB/DATA/2026/20261121.CSV";
	uint32_t seqs[8];

	store(&day21, false);
	zassert_ok(implab_storage_close());
	append_raw(path, zeros, sizeof(zeros)); /* file size updated, data never written */

	zassert_ok(implab_storage_open(MNT));
	zassert_equal(store(&day21, false), 2);
	zassert_ok(implab_storage_close());
	zassert_equal(check_records(path, seqs, 8), 4);
	zassert_ok(implab_storage_open(MNT));
}

ZTEST(implab_storage, test_invalid_measurement_is_not_written)
{
	struct implab_record v[2] = {
		{.time = day21, .node_name = "Imp Nexus", .sensor = "sys", .quantity = "uptime", .value = 1},
		{.time = day21, .node_name = "Imp Nexus", .sensor = "sys", .quantity = "Bad", .value = 2},
	};

	zassert_equal(implab_storage_append(v, 2), -EINVAL);
	zassert_equal(implab_storage_append(v, 0), -EINVAL);
	zassert_equal(implab_storage_next_seq(), 1, "no seq used");
	zassert_ok(implab_storage_close());
	zassert_equal(read_file(MNT "/IMPLAB/DATA/2026/20261121.CSV"), -ENOENT, "nothing written");
	zassert_ok(implab_storage_open(MNT));
}

ZTEST(implab_storage, test_tick_and_closed_storage)
{
	store(&day21, false);
	zassert_ok(implab_storage_tick());
	zassert_ok(implab_storage_close());
	zassert_equal(store(&day21, false), -ENODEV, "closed storage writes nothing");
	zassert_ok(implab_storage_open(MNT));
}

static bool exists(const char *path)
{
	struct fs_dirent entry;

	return fs_stat(path, &entry) == 0;
}

static uint64_t used(void)
{
	struct implab_storage_usage u;

	implab_storage_usage(&u);
	return u.used_bytes;
}

static struct implab_datetime day(uint16_t year, uint8_t month, uint8_t d)
{
	return (struct implab_datetime){year, month, d, 12, 0, 0};
}

ZTEST(implab_storage, test_usage_levels)
{
	struct implab_storage_usage u;

	for (int i = 0; i < 10; i++) {
		store(&day21, false);
	}
	uint64_t size = used();

	zassert_true(size > 0);
	zassert_ok(implab_storage_set_limit(size * 100 / 70));
	implab_storage_usage(&u);
	zassert_equal(u.level, IMPLAB_STORAGE_OK, "70%%");
	zassert_ok(implab_storage_set_limit(size * 100 / 85));
	implab_storage_usage(&u);
	zassert_equal(u.level, IMPLAB_STORAGE_WARNING, "85%%");
	zassert_ok(implab_storage_set_limit(size * 100 / 97));
	implab_storage_usage(&u);
	zassert_equal(u.level, IMPLAB_STORAGE_CRITICAL, "97%%");
	zassert_equal(used(), size, "nothing deleted below the limit");
}

ZTEST(implab_storage, test_oldest_day_deleted_above_limit)
{
	struct implab_datetime d21 = day(2026, 11, 21), d22 = day(2026, 11, 22), d23 = day(2026, 11, 23);

	store(&d21, false);
	store(&d22, false);
	store(&d23, false);
	uint64_t size = used();

	zassert_ok(implab_storage_set_limit(size - 1));
	zassert_false(exists(MNT "/IMPLAB/DATA/2026/20261121.CSV"), "oldest day deleted");
	zassert_true(exists(MNT "/IMPLAB/DATA/2026/20261122.CSV"), "only as much as needed");
	zassert_true(exists(MNT "/IMPLAB/DATA/2026/20261123.CSV"));
	zassert_true(used() < size);
}

ZTEST(implab_storage, test_file_being_written_is_never_deleted)
{
	struct implab_datetime d21 = day(2026, 11, 21), d22 = day(2026, 11, 22);

	store(&d21, false);
	store(&d22, false);
	zassert_ok(implab_storage_set_limit(1));
	zassert_false(exists(MNT "/IMPLAB/DATA/2026/20261121.CSV"));
	zassert_true(exists(MNT "/IMPLAB/DATA/2026/20261122.CSV"), "the file being written stays");
	zassert_equal(store(&d22, false), 3, "writing continues");
}

ZTEST(implab_storage, test_uncertain_time_folder_deleted_last)
{
	struct implab_datetime unset = day(2000, 1, 1), d21 = day(2026, 11, 21), d22 = day(2026, 11, 22);

	store(&unset, true);
	store(&d21, false);
	store(&d22, false);
	uint64_t size = used();

	zassert_ok(implab_storage_set_limit(size - 1));
	zassert_true(exists(MNT "/IMPLAB/DATA/2000/20000101.CSV"), "2000 kept while other files exist");
	zassert_false(exists(MNT "/IMPLAB/DATA/2026/20261121.CSV"), "the oldest dated file goes first");
	zassert_ok(implab_storage_set_limit(1));
	zassert_false(exists(MNT "/IMPLAB/DATA/2000/20000101.CSV"), "2000 goes when nothing else is left");
}

ZTEST(implab_storage, test_empty_year_folder_removed)
{
	struct implab_datetime last_year = day(2025, 12, 31), new_year = day(2026, 1, 1);

	store(&last_year, false);
	store(&new_year, false);
	zassert_ok(implab_storage_set_limit(1));
	zassert_false(exists(MNT "/IMPLAB/DATA/2025"), "empty year folder removed");
	zassert_true(exists(MNT "/IMPLAB/DATA/2026/20260101.CSV"));
}

ZTEST(implab_storage, test_usage_counted_again_after_restart)
{
	struct implab_datetime d21 = day(2026, 11, 21), d22 = day(2026, 11, 22);

	store(&d21, false);
	store(&d22, false);
	uint64_t size = used();

	reopen();
	zassert_equal(used(), size, "%u B before, %u B after", (unsigned int)size, (unsigned int)used());
}

/* One value of node 1 on 2026-11-@p d at hh:mm:ss local (UTC+1). */
static void value_on(int d, int h, int m, int s, const char *quantity, int32_t value, bool uncertain)
{
	struct implab_record v = {.time = {2026, 11, d, h, m, s, true, 60}, .time_uncertain = uncertain, .node = 1,
				  .node_name = "Cellar", .sensor = "i2c0-38", .value = value, .decimals = 2};

	strcpy(v.quantity, quantity);
	zassert_true(implab_storage_append(&v, 1) > 0);
}

static void value_at(int h, int m, int s, const char *quantity, int32_t value, bool uncertain)
{
	value_on(25, h, m, s, quantity, value, uncertain);
}

/* The summaries of a .SUM file, in file order. */
static int read_summaries(const char *path, struct implab_summary *out, int max)
{
	int n = 0;

	if (read_file(path) <= 0) {
		return -ENOENT;
	}
	for (char *line = strtok(text, "\n"); line != NULL && n < max; line = strtok(NULL, "\n")) {
		if (implab_summary_parse(line, &out[n]) == 0) {
			n++;
		}
	}
	return n;
}

ZTEST(implab_storage, test_summaries_of_15_minutes)
{
	struct implab_summary s[8];

	/* 10:00-10:15: three temperatures and a humidity; a value with uncertain time is left out. */
	value_at(10, 1, 0, "temperature", 2481, false);
	value_at(10, 7, 0, "temperature", 2531, false);
	value_at(10, 14, 59, "temperature", -10, false);
	value_at(10, 5, 0, "relative_humidity", 480, false);
	value_at(10, 9, 0, "temperature", 9999, true);
	zassert_equal(read_file(MNT "/IMPLAB/DATA/2026/20261125.SUM"), -ENOENT, "written when the 15 minutes end");

	/* The next window: the one before is written. */
	value_at(10, 16, 0, "temperature", 2400, false);
	zassert_true(read_file(MNT "/IMPLAB/DATA/2026/20261125.SUM") > 0);
	TC_PRINT("%s", text);
	zassert_equal(strncmp(text, IMPLAB_SUMMARY_HEADER IMPLAB_LINE_END, sizeof(IMPLAB_SUMMARY_HEADER IMPLAB_LINE_END) - 1),
		      0, "a header");
	zassert_equal(read_summaries(MNT "/IMPLAB/DATA/2026/20261125.SUM", s, ARRAY_SIZE(s)), 2);
	zassert_true(s[0].time.hour == 10 && s[0].time.minute == 0 && s[0].time.zoned && s[0].time.utc_offset == 60);
	zassert_str_equal(s[0].quantity, "temperature");
	zassert_equal(s[0].node, 1);
	zassert_equal(s[0].count, 3, "the uncertain one left out");
	zassert_equal(s[0].min, -10);
	zassert_equal(s[0].max, 2531);
	zassert_equal(s[0].avg, (2481 + 2531 - 10 + 1) / 3, "rounded");
	zassert_equal(s[0].decimals, 2);
	zassert_str_equal(s[1].quantity, "relative_humidity");
	zassert_equal(s[1].count, 1);

	/* Closing (e.g. card removed) writes the window so far. */
	reopen();
	zassert_equal(read_summaries(MNT "/IMPLAB/DATA/2026/20261125.SUM", s, ARRAY_SIZE(s)), 3);
	zassert_true(s[2].time.minute == 15 && s[2].count == 1 && s[2].min == 2400);

	/* A damaged line is refused. */
	char line[128];
	int n = implab_summary_format(&s[0], line, sizeof(line));

	zassert_true(n > 0);
	line[5] ^= 1;
	zassert_equal(implab_summary_parse(line, &s[7]), -EBADMSG);
	zassert_equal(implab_summary_parse(IMPLAB_SUMMARY_HEADER, &s[7]), -EBADMSG, "the header");
}

/* Read all files of a chart, as the screen does through the card thread. */
static void chart_read(struct implab_chart *c)
{
	char rel[48];
	char path[64];

	while (implab_chart_next_file(c, rel, sizeof(rel))) {
		int64_t pos = -1;

		snprintf(path, sizeof(path), MNT "/%s", rel);
		if (implab_storage_lines_back(path, &pos, implab_chart_line, c) == -ENOENT) {
			implab_chart_missing(c); /* a day without data, or without summaries */
		}
	}
}

static void value_of(int node, const char *quantity, int d, int h, int m, int s, int32_t v, bool uncertain)
{
	struct implab_record r = {.time = {2026, 11, d, h, m, s, true, 60}, .time_uncertain = uncertain,
				  .node = node, .node_name = "n", .sensor = "i2c0-38", .value = v, .decimals = 2};

	strcpy(r.quantity, quantity);
	zassert_true(implab_storage_append(&r, 1) > 0);
}

ZTEST(implab_storage, test_chart_of_one_hour_from_the_data)
{
	static struct implab_chart c;
	const struct implab_datetime end = {2026, 11, 25, 11, 0, 0, true, 60};

	/* 09:50-11:00 every 30 s; no data 10:30-10:31; other nodes, quantities and uncertain times mixed in. */
	for (int i = 0; i < 140; i++) {
		int m = 50 + i / 2;
		int h = 9 + m / 60;

		m %= 60;
		if (h == 10 && m == 30) {
			continue;
		}
		value_of(1, "temperature", 25, h, m, (i % 2) * 30, 2000 + i, false);
		value_of(2, "temperature", 25, h, m, (i % 2) * 30, 9999, false);
		value_of(1, "relative_humidity", 25, h, m, (i % 2) * 30, 9999, false);
	}
	value_of(1, "temperature", 25, 10, 40, 10, 9999, true);
	reopen(); /* on the card the file is synced every few seconds; here at once */
	implab_chart_begin(&c, 1, "i2c0-38", "temperature", IMPLAB_CHART_1H, &end);
	chart_read(&c);

	zassert_true(c.points == 60 && c.step_s == 60);
	zassert_true(c.any && c.decimals == 2);
	zassert_true(c.done, "stopped at the data older than the hour");
	/* Point 0 = 10:00-10:01: values 20 and 21 of the loop. */
	zassert_equal(c.p[0].count, 2, "two values a minute, only node 1, only the temperature");
	zassert_true(c.p[0].min == 2020 && c.p[0].max == 2021 && c.p[0].sum == 4041);
	zassert_equal(c.p[30].count, 0, "10:30: no data, a gap");
	zassert_equal(c.p[40].count, 2, "the value of uncertain time left out");
	zassert_equal(c.p[59].count, 2);
	zassert_equal(c.local_s - c.start_s, 3600, "local time is UTC+1");
}

ZTEST(implab_storage, test_chart_of_a_day_from_the_summaries)
{
	static struct implab_chart c;
	const struct implab_datetime end = {2026, 11, 25, 10, 20, 0, true, 60};

	/* Yesterday late, today early and now; a window cut by a reopen gets two lines. */
	value_of(1, "temperature", 24, 23, 50, 0, 1000, false);
	value_of(1, "temperature", 25, 0, 5, 0, 1100, false);
	value_of(1, "temperature", 25, 10, 1, 0, 2000, false);
	reopen(); /* writes 10:00 so far */
	value_of(1, "temperature", 25, 10, 2, 0, 2400, false);
	value_of(1, "temperature", 25, 10, 16, 0, 0, false); /* writes 10:00 (second line) */
	value_of(1, "temperature", 25, 10, 17, 0, 100, false);
	reopen(); /* writes 10:15 so far: from the data file instead, not counted twice */
	implab_chart_begin(&c, 1, "i2c0-38", "temperature", IMPLAB_CHART_24H, &end);
	chart_read(&c);

	zassert_true(c.points == 96 && c.step_s == 900);
	/* The chart ends at 10:30 (the next whole 15 minutes): point 95 = 10:15, 94 = 10:00. */
	zassert_equal(c.p[94].count, 2, "the two lines of 10:00 added up");
	zassert_true(c.p[94].min == 2000 && c.p[94].max == 2400 && c.p[94].sum == 4400);
	zassert_equal(c.p[95].count, 2, "10:15, still being counted: from today's data file, once");
	zassert_true(c.p[95].min == 0 && c.p[95].max == 100);
	/* 00:00 is 42 points before 10:30; 23:45 yesterday one more. */
	zassert_equal(c.p[96 - 42].count, 1, "today 00:00");
	zassert_equal(c.p[96 - 43].count, 1, "yesterday 23:45, from the file of yesterday");
	zassert_equal(c.p[0].count, 0);
}

ZTEST(implab_storage, test_chart_of_days_without_summaries)
{
	static struct implab_chart c;
	const struct implab_datetime end = {2026, 11, 25, 10, 20, 0, true, 60};

	/* Data from before the summaries were written: only the data files. */
	value_of(1, "temperature", 24, 23, 50, 0, 1000, false);
	value_of(1, "temperature", 25, 0, 5, 0, 1100, false);
	value_of(1, "temperature", 25, 10, 1, 0, 2000, false);
	value_of(1, "temperature", 25, 10, 16, 0, 0, false);
	zassert_ok(implab_storage_close());
	zassert_ok(fs_unlink(MNT "/IMPLAB/DATA/2026/20261124.SUM"));
	zassert_ok(fs_unlink(MNT "/IMPLAB/DATA/2026/20261125.SUM"));
	zassert_ok(implab_storage_open(MNT));
	implab_chart_begin(&c, 1, "i2c0-38", "temperature", IMPLAB_CHART_24H, &end);
	chart_read(&c);

	zassert_equal(c.p[95].count, 1, "10:15, now");
	zassert_true(c.p[94].count == 1 && c.p[94].min == 2000, "10:00 from the data file");
	zassert_equal(c.p[96 - 42].count, 1, "today 00:00");
	zassert_equal(c.p[96 - 43].count, 1, "yesterday 23:45, from the data file of yesterday");

	/* A week: the same, in hours (10:00-11:00 is the last point). */
	implab_chart_begin(&c, 1, "i2c0-38", "temperature", IMPLAB_CHART_7D, &end);
	chart_read(&c);
	zassert_true(c.points == 168 && c.step_s == 3600);
	zassert_equal(c.p[167].count, 2, "10:01 and 10:16");
	zassert_equal(c.p[167 - 10].count, 1, "today 00:05");
	zassert_equal(c.p[167 - 11].count, 1, "yesterday 23:50");
}

ZTEST(implab_storage, test_summaries_written_in_parts)
{
	struct implab_summary s[4];

	value_at(10, 1, 0, "temperature", 2000, false);
	zassert_ok(implab_storage_tick());
	zassert_equal(read_file(MNT "/IMPLAB/DATA/2026/20261125.SUM"), -ENOENT, "not yet");
	k_sleep(K_SECONDS(CONFIG_IMPLAB_STORAGE_SUMMARY_WRITE_S));
	implab_storage_tick();
	zassert_equal(read_summaries(MNT "/IMPLAB/DATA/2026/20261125.SUM", s, ARRAY_SIZE(s)), 1,
		      "the part so far: a power loss now loses nothing of it");
	zassert_equal(s[0].count, 1);
	value_at(10, 2, 0, "temperature", 2400, false);
	implab_storage_tick();
	zassert_equal(read_summaries(MNT "/IMPLAB/DATA/2026/20261125.SUM", s, ARRAY_SIZE(s)), 1,
		      "the next part only after the time again");
	k_sleep(K_SECONDS(CONFIG_IMPLAB_STORAGE_SUMMARY_WRITE_S));
	implab_storage_tick();
	zassert_equal(read_summaries(MNT "/IMPLAB/DATA/2026/20261125.SUM", s, ARRAY_SIZE(s)), 2);
	zassert_true(s[1].time.minute == 0 && s[1].count == 1 && s[1].min == 2400, "a second line of 10:00");
}

ZTEST(implab_storage, test_cut_summary_line_is_removed)
{
	static const char cut[] = "2026-11-25T10:15:00+01:00,1,temp";
	const char *path = MNT "/IMPLAB/DATA/2026/20261125.SUM";
	struct implab_summary s[4];

	value_at(10, 1, 0, "temperature", 2000, false);
	zassert_ok(implab_storage_close()); /* the 10:00 line */
	append_raw(path, cut, sizeof(cut) - 1); /* power loss while writing a line */

	zassert_ok(implab_storage_open(MNT));
	value_at(10, 16, 0, "temperature", 2400, false);
	zassert_ok(implab_storage_close()); /* the 10:15 line */
	zassert_equal(read_summaries(path, s, ARRAY_SIZE(s)), 2, "the cut line removed, not glued to the next one");
	zassert_true(s[1].time.minute == 15 && s[1].min == 2400);
	zassert_ok(implab_storage_open(MNT));
}

ZTEST(implab_storage, test_summaries_go_with_their_day_at_the_limit)
{
	value_on(21, 10, 1, 0, "temperature", 2481, false);
	value_on(21, 10, 16, 0, "temperature", 2481, false); /* writes 20261121.SUM */
	value_on(25, 10, 1, 0, "temperature", 2481, false);  /* writes the rest of 21 and starts 25 */
	zassert_true(exists(MNT "/IMPLAB/DATA/2026/20261121.SUM"));
	zassert_ok(implab_storage_set_limit(1));
	zassert_false(exists(MNT "/IMPLAB/DATA/2026/20261121.CSV"), "the old day deleted");
	zassert_false(exists(MNT "/IMPLAB/DATA/2026/20261121.SUM"), "its summaries too");
	zassert_true(exists(MNT "/IMPLAB/DATA/2026/20261125.CSV"), "the day being written stays");
}

/* A page of lines read back. */
struct page {
	int n;
	int max;
	char lines[8][IMPLAB_STORAGE_LINE_MAX + 1];
};

static bool take(const char *line, void *user)
{
	struct page *p = user;

	strcpy(p->lines[p->n++], line);
	return p->n < p->max;
}

ZTEST(implab_storage, test_lines_back_newest_first_in_pages)
{
	struct fs_file_t f;
	char line[80];
	int64_t pos = -1;
	int total = 0;
	int expect = 59; /* the newest complete line */

	/* 60 lines of different lengths (they cross the 512 B chunks), CRLF on some, the last one cut. */
	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, MNT "/LINES.TXT", FS_O_CREATE | FS_O_WRITE));
	for (int i = 0; i < 60; i++) {
		int n = snprintf(line, sizeof(line), "line %d %.*s%s", i, (i * 7) % 50, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx",
				 i % 5 == 0 ? "\r\n" : "\n");

		zassert_equal(fs_write(&f, line, n), n);
	}
	zassert_equal(fs_write(&f, "line 60 still being writ", 24), 24);
	fs_close(&f);

	/* Pages of 7, newest first, each page going on before the last. */
	for (int page = 0; pos != 0 && page < 20; page++) {
		struct page p = {.max = 7};
		int n = implab_storage_lines_back(MNT "/LINES.TXT", &pos, take, &p);

		zassert_true(n >= 0, "error %d", n);
		zassert_equal(n, p.n);
		for (int i = 0; i < p.n; i++, expect--) {
			char want[20];

			snprintf(want, sizeof(want), "line %d ", expect);
			zassert_true(strncmp(p.lines[i], want, strlen(want)) == 0, "page %d: \"%s\", want %s", page, p.lines[i],
				     want);
			zassert_is_null(strchr(p.lines[i], '\r'), "no CR");
		}
		total += n;
	}
	zassert_equal(total, 60, "every complete line once, the cut one left out");
	zassert_equal(pos, 0, "the start was reached");
	zassert_equal(implab_storage_lines_back(MNT "/NONE.TXT", &pos, take, NULL), -ENOENT);
}

/* A request for the card thread (implab_storage_read_run()): cancelled while it runs, or before. */
static struct implab_storage_read cancel_req;

static bool take_then_cancel(const char *line, void *user)
{
	struct page *p = user;

	strcpy(p->lines[p->n++], line);
	if (p->n == 3) {
		atomic_set(&cancel_req.cancel, 1); /* as a screen that is left would */
	}
	return true;
}

ZTEST(implab_storage, test_read_request_cancelled)
{
	struct fs_file_t f;
	struct page p = {.max = 8};

	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, MNT "/C.TXT", FS_O_CREATE | FS_O_WRITE));
	for (int i = 0; i < 10; i++) {
		char line[16];
		int n = snprintf(line, sizeof(line), "line %d\n", i);

		zassert_equal(fs_write(&f, line, n), n);
	}
	fs_close(&f);

	/* Cancelled during the reading: no line after the one that saw the cancel. */
	cancel_req = (struct implab_storage_read){.path = "C.TXT", .pos = -1, .line = take_then_cancel, .user = &p};
	implab_storage_read_run(&cancel_req, MNT);
	zassert_equal(cancel_req.result, -ECANCELED);
	zassert_equal(p.n, 3);
	zassert_str_equal(p.lines[0], "line 9");
	zassert_str_equal(p.lines[2], "line 7");

	/* Cancelled before it ran: nothing read. */
	p.n = 0;
	cancel_req.pos = -1;
	implab_storage_read_run(&cancel_req, MNT);
	zassert_equal(cancel_req.result, -ECANCELED);
	zassert_equal(p.n, 0);

	/* Not cancelled: every line (a start clears the flag; here by hand, as there is no card thread). */
	atomic_clear(&cancel_req.cancel);
	cancel_req.line = take;
	cancel_req.pos = -1;
	p = (struct page){.max = 8};
	implab_storage_read_run(&cancel_req, MNT);
	zassert_equal(cancel_req.result, 8);
	zassert_str_equal(p.lines[7], "line 2");
	zassert_true(cancel_req.pos > 0, "two lines left before the page");
}

static void write_file(const char *path, const char *data)
{
	struct fs_file_t f;

	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, path, FS_O_CREATE | FS_O_WRITE | FS_O_TRUNC));
	zassert_equal(fs_write(&f, data, strlen(data)), (ssize_t)strlen(data));
	fs_close(&f);
}

/* A new card gets IMPLAB/FORMAT.TXT; it stays as it is when the card is opened again. */
ZTEST(implab_storage, test_format_file_written)
{
	zassert_true(read_file(MNT "/IMPLAB/FORMAT.TXT") > 0, "written on a new card");
	zassert_str_equal(text, "implab card format 1\r\n");
	reopen();
	zassert_true(read_file(MNT "/IMPLAB/FORMAT.TXT") > 0);
	zassert_str_equal(text, "implab card format 1\r\n", "not written again");
}

/*
 * A card without FORMAT.TXT but with IMPLAB/EVENTS.CSV: a layout this firmware does not know (written by something
 * else, e.g. a firmware before the release). Nothing is written to it, its events stay as they were, and FORMAT.TXT
 * is not made.
 */
ZTEST(implab_storage, test_unknown_card_not_written)
{
	static const char other[] = "time,flags,event,detail,crc\r\n2026-11-21T19:00:00,,boot,reset=power_on,0\r\n";

	zassert_ok(implab_storage_close());
	zassert_ok(fs_unlink(MNT "/IMPLAB/FORMAT.TXT"));
	write_file(MNT "/IMPLAB/EVENTS.CSV", other);
	zassert_equal(implab_storage_open(MNT), -ENOTSUP, "not written");
	zassert_true(store(&day21, false) < 0, "no data written");
	zassert_equal(read_file(MNT "/IMPLAB/EVENTS.CSV"), (int)strlen(other), "its events as they were");
	zassert_str_equal(text, other);
	zassert_true(read_file(MNT "/IMPLAB/FORMAT.TXT") < 0, "no FORMAT.TXT made");
}

/* A card of a newer format, or with a FORMAT.TXT that cannot be read: nothing is written to it. */
ZTEST(implab_storage, test_newer_or_unreadable_format_not_written)
{
	static const char *const formats[] = {"implab card format 2\r\n", "something else\n", ""};

	zassert_equal(store(&day21, false), 1);
	zassert_ok(implab_storage_close());
	zassert_true(read_file(MNT "/IMPLAB/DATA/2026/20261121.CSV") > 0);
	int size = (int)strlen(text);

	for (size_t i = 0; i < ARRAY_SIZE(formats); i++) {
		write_file(MNT "/IMPLAB/FORMAT.TXT", formats[i]);
		zassert_equal(implab_storage_open(MNT), -ENOTSUP, "format \"%s\"", formats[i]);
		zassert_true(store(&day21, false) < 0, "not written");
		zassert_equal(read_file(MNT "/IMPLAB/DATA/2026/20261121.CSV"), size, "the data as it was");
		zassert_equal(read_file(MNT "/IMPLAB/FORMAT.TXT"), (int)strlen(formats[i]), "FORMAT.TXT as it was");
	}

	/* This format again (the file put back): the card is used. */
	write_file(MNT "/IMPLAB/FORMAT.TXT", "implab card format 1\r\n");
	zassert_ok(implab_storage_open(MNT));
	zassert_equal(store(&day21, false), 2, "the seq goes on");
}

/* Every test starts with an empty, freshly formatted RAM disk. */
static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	implab_storage_close();
	fs_unmount(&mp);
	zassert_ok(fs_mkfs(FS_FATFS, (uintptr_t)"RAM:", NULL, 0));
	zassert_ok(fs_mount(&mp));
	zassert_ok(implab_storage_open(MNT));
}

ZTEST_SUITE(implab_storage, NULL, NULL, before, NULL, NULL);
