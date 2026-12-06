/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reading records as CSV lines (include/implab/record.h): writing and reading back, the time-uncertain
 * flag, values, node names, and rejection of damaged, cut and invalid lines.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

#include <implab/record.h>
#include <implab/storage.h>

static const struct implab_record sample = {
	.seq = 1042,
	.time = {2026, 11, 21, 14, 35, 7},
	.node = 0,
	.node_name = "Imp Nexus",
	.sensor = "sys",
	.quantity = "mcu_temperature",
	.value = 415,
	.decimals = 1,
};

static char line[IMPLAB_RECORD_LINE_MAX + 1];

/* Field by field: struct padding may differ between copies. */
static void assert_same(const struct implab_record *a, const struct implab_record *b)
{
	zassert_equal(a->seq, b->seq);
	zassert_equal(a->time.year, b->time.year);
	zassert_equal(a->time.month, b->time.month);
	zassert_equal(a->time.day, b->time.day);
	zassert_equal(a->time.hour, b->time.hour);
	zassert_equal(a->time.minute, b->time.minute);
	zassert_equal(a->time.second, b->time.second);
	zassert_equal(a->time.zoned, b->time.zoned);
	zassert_equal(a->time.utc_offset, b->time.utc_offset);
	zassert_equal(a->time_uncertain, b->time_uncertain);
	zassert_equal(a->node, b->node);
	zassert_str_equal(a->node_name, b->node_name);
	zassert_str_equal(a->sensor, b->sensor);
	zassert_str_equal(a->quantity, b->quantity);
	zassert_equal(a->value, b->value);
	zassert_equal(a->decimals, b->decimals);
}

ZTEST(implab_record, test_format_gives_a_readable_csv_line)
{
	int len = implab_record_format(&sample, line, sizeof(line));

	TC_PRINT("%s", line);
	zassert_equal(len, (int)strlen(line));
	static const char start[] = "1042,2026-11-21T14:35:07,,0,Imp Nexus,sys,mcu_temperature,41.5,";

	zassert_equal(strncmp(line, start, strlen(start)), 0, "%s", line);
	zassert_equal(line[len - 2], '\r');
	zassert_equal(line[len - 1], '\n');
	zassert_equal(len, strlen(start) + 8 + 2, "8 hex digits of CRC and CR LF");
}

ZTEST(implab_record, test_round_trip)
{
	struct implab_record in = sample;
	struct implab_record out;

	in.time_uncertain = true;
	in.time = (struct implab_datetime){2000, 1, 1, 0, 2, 15};
	in.node = 65535;
	strcpy(in.node_name, "Fermentor 1");
	in.seq = UINT32_MAX;
	zassert_true(implab_record_format(&in, line, sizeof(line)) > 0);
	zassert_not_null(strstr(line, ",U,"), "flag U for time uncertain: %s", line);
	zassert_ok(implab_record_parse(line, &out));
	assert_same(&in, &out);
}

ZTEST(implab_record, test_values_and_decimals)
{
	static const struct {
		int32_t value;
		uint8_t decimals;
		const char *text;
	} cases[] = {
		{2481, 2, ",24.81,"},     {-5, 1, ",-0.5,"},          {10480, 4, ",1.0480,"},
		{400, 0, ",400,"},        {7, 3, ",0.007,"},          {INT32_MIN, 0, ",-2147483648,"},
		{INT32_MAX, 6, ",2147.483647,"},
	};

	for (size_t i = 0; i < ARRAY_SIZE(cases); i++) {
		struct implab_record in = sample;
		struct implab_record out;

		in.value = cases[i].value;
		in.decimals = cases[i].decimals;
		zassert_true(implab_record_format(&in, line, sizeof(line)) > 0);
		zassert_not_null(strstr(line, cases[i].text), "expected %s in %s", cases[i].text, line);
		zassert_ok(implab_record_parse(line, &out), "%s", line);
		zassert_equal(out.value, in.value);
		zassert_equal(out.decimals, in.decimals);
	}
}

ZTEST(implab_record, test_crlf_lf_and_no_newline_are_accepted)
{
	struct implab_record out;
	int len = implab_record_format(&sample, line, sizeof(line));

	zassert_ok(implab_record_parse(line, &out), "CR LF, as written");
	strcpy(&line[len - 2], "\n"); /* a file of the firmware before CR LF, or saved by an editor */
	zassert_ok(implab_record_parse(line, &out));
	line[len - 2] = '\0';
	zassert_ok(implab_record_parse(line, &out));
}

ZTEST(implab_record, test_damaged_line_is_rejected)
{
	struct implab_record out;
	int len = implab_record_format(&sample, line, sizeof(line));

	/* Every single changed character must be noticed. */
	for (int i = 0; i < len - IMPLAB_LINE_END_LEN; i++) {
		char saved = line[i];

		line[i] = (saved == '7') ? '8' : '7';
		zassert_not_ok(implab_record_parse(line, &out), "change at %d not detected: %s", i, line);
		line[i] = saved;
	}
}

ZTEST(implab_record, test_cut_line_is_rejected)
{
	struct implab_record out;
	int len = implab_record_format(&sample, line, sizeof(line));

	/* Power loss in the middle of writing a line. */
	for (int cut = 0; cut < len - IMPLAB_LINE_END_LEN; cut++) {
		char copy[sizeof(line)];

		memcpy(copy, line, cut);
		copy[cut] = '\0';
		zassert_equal(implab_record_parse(copy, &out), -EBADMSG, "cut at %d accepted", cut);
	}
}

ZTEST(implab_record, test_header_and_garbage_are_rejected)
{
	struct implab_record out;
	char long_line[IMPLAB_RECORD_LINE_MAX + 16];

	zassert_equal(implab_record_parse(IMPLAB_RECORD_HEADER "\n", &out), -EBADMSG);
	zassert_equal(implab_record_parse("", &out), -EBADMSG);
	memset(long_line, '1', sizeof(long_line) - 1);
	long_line[sizeof(long_line) - 1] = '\0';
	zassert_equal(implab_record_parse(long_line, &out), -EBADMSG);
}

ZTEST(implab_record, test_invalid_records_are_not_written)
{
	struct implab_record r;

	r = sample;
	strcpy(r.sensor, "Sys");
	zassert_equal(implab_record_format(&r, line, sizeof(line)), -EINVAL, "upper case");
	r = sample;
	strcpy(r.quantity, "a,b");
	zassert_equal(implab_record_format(&r, line, sizeof(line)), -EINVAL, "comma");
	r = sample;
	strcpy(r.quantity, "=1+1");
	zassert_equal(implab_record_format(&r, line, sizeof(line)), -EINVAL, "spreadsheet formula");
	r = sample;
	r.sensor[0] = '\0';
	zassert_equal(implab_record_format(&r, line, sizeof(line)), -EINVAL, "empty name");
	r = sample;
	r.time.day = 31;
	r.time.month = 11;
	zassert_equal(implab_record_format(&r, line, sizeof(line)), -EINVAL, "2026-11-31");
	r = sample;
	r.decimals = 7;
	zassert_equal(implab_record_format(&r, line, sizeof(line)), -EINVAL, "too many decimals");
	zassert_equal(implab_record_format(&sample, line, 20), -ENOSPC, "buffer too small");
}

ZTEST(implab_record, test_node_names)
{
	static const char *const valid[] = {"Imp Nexus", "Fermentor 1", "cellar_2", "A.b-c", "12345678901234567890"};
	static const char *const invalid[] = {
		"", "123456789012345678901", "a,b", "\"x\"", "-1", "=1+1", "+1", "@x", "Piwnica\xc5\x82", "a\tb",
	};

	for (size_t i = 0; i < ARRAY_SIZE(valid); i++) {
		zassert_true(implab_node_name_is_valid(valid[i]), "\"%s\" should be valid", valid[i]);
	}
	for (size_t i = 0; i < ARRAY_SIZE(invalid); i++) {
		zassert_false(implab_node_name_is_valid(invalid[i]), "\"%s\" should be invalid", invalid[i]);
	}
	zassert_false(implab_node_name_is_valid(NULL));

	struct implab_record r = sample;

	strcpy(r.node_name, "a,b");
	zassert_equal(implab_record_format(&r, line, sizeof(line)), -EINVAL, "comma in the node name");
}

ZTEST(implab_record, test_longest_record_fits)
{
	struct implab_record r = sample;
	struct implab_record out;

	r.seq = UINT32_MAX;
	r.node = UINT16_MAX;
	r.time_uncertain = true;
	memset(r.node_name, 'N', IMPLAB_NODE_NAME_MAX);
	r.node_name[IMPLAB_NODE_NAME_MAX] = '\0';
	r.value = INT32_MIN;
	r.decimals = 6;
	memset(r.sensor, 's', IMPLAB_RECORD_NAME_MAX);
	r.sensor[IMPLAB_RECORD_NAME_MAX] = '\0';
	memset(r.quantity, 'q', IMPLAB_RECORD_NAME_MAX);
	r.quantity[IMPLAB_RECORD_NAME_MAX] = '\0';

	int len = implab_record_format(&r, line, sizeof(line));

	TC_PRINT("longest record: %d B of %d\n", len, IMPLAB_RECORD_LINE_MAX);
	zassert_true(len > 0 && len <= IMPLAB_RECORD_LINE_MAX);
	zassert_ok(implab_record_parse(line, &out));
	assert_same(&r, &out);
}

ZTEST(implab_record, test_time_with_offset)
{
	struct implab_record in = sample;
	struct implab_record out;
	static const int offsets[] = {60, 120, -300, 345, -720, 840, 0};

	for (size_t i = 0; i < ARRAY_SIZE(offsets); i++) {
		in.time.zoned = true;
		in.time.utc_offset = offsets[i];
		zassert_true(implab_record_format(&in, line, sizeof(line)) > 0);
		zassert_ok(implab_record_parse(line, &out), "%s", line);
		assert_same(&in, &out);
	}
	in.time.utc_offset = 60;
	implab_record_format(&in, line, sizeof(line));
	TC_PRINT("%s", line);
	zassert_not_null(strstr(line, ",2026-11-21T14:35:07+01:00,"), "local time with its offset");
	in.time.utc_offset = -300;
	implab_record_format(&in, line, sizeof(line));
	zassert_not_null(strstr(line, "T14:35:07-05:00,"));

	/* Not valid: an offset outside -12:00..+14:00 or not in steps of 15 minutes. */
	in.time.utc_offset = 50;
	zassert_equal(implab_record_format(&in, line, sizeof(line)), -EINVAL);
	in.time.utc_offset = 900;
	zassert_equal(implab_record_format(&in, line, sizeof(line)), -EINVAL);
}

ZTEST(implab_record, test_lines_without_offset_are_read)
{
	/* Written before stage 7 (local time without a time zone), or while the time is not set. */
	static const char old[] = "1042,2026-11-21T14:35:07,,0,Imp Nexus,sys,mcu_temperature,41.5,";
	struct implab_record out;

	snprintf(line, sizeof(line), "%s%08x\n", old, crc32_ieee((const uint8_t *)old, strlen(old) - 1));
	zassert_ok(implab_record_parse(line, &out));
	zassert_false(out.time.zoned);
	zassert_equal(out.seq, 1042);
}

/*
 * The test vectors of the card format (doc/card.md, "Test vectors", the files of doc/card-example/IMPLAB/): the
 * same lines from the same data, byte for byte. Their checksums were worked out by zlib.crc32, not by this code.
 */
ZTEST(implab_record, test_card_vectors)
{
	static const struct {
		struct implab_record rec;
		const char *line;
	} vectors[] = {
		{{1, {2000, 1, 1, 0, 0, 5}, true, 0, "Imp Nexus", "sys", "mcu_temperature", 389, 1},
		 "1,2000-01-01T00:00:05,U,0,Imp Nexus,sys,mcu_temperature,38.9,ba6d09db\r\n"},
		{{1, {2000, 1, 1, 0, 0, 5}, true, 0, "Imp Nexus", "sys", "uptime", 5, 0},
		 "1,2000-01-01T00:00:05,U,0,Imp Nexus,sys,uptime,5,0ff0765c\r\n"},
		{{2, {2026, 11, 23, 16, 0, 10, true, 60}, false, 1, "node-1", "i2c0-38", "temperature", 1257, 2},
		 "2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,temperature,12.57,1bba2313\r\n"},
		{{2, {2026, 11, 23, 16, 0, 10, true, 60}, false, 1, "node-1", "i2c0-38", "relative_humidity", 814, 1},
		 "2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,relative_humidity,81.4,8fdd9cf9\r\n"},
		{{3, {2026, 11, 23, 16, 2, 10, true, 60}, false, 1, "Cellar", "i2c0-38", "temperature", 1261, 2},
		 "3,2026-11-23T16:02:10+01:00,,1,Cellar,i2c0-38,temperature,12.61,c74f36be\r\n"},
		{{3, {2026, 11, 23, 16, 2, 10, true, 60}, false, 1, "Cellar", "i2c0-38", "relative_humidity", 812, 1},
		 "3,2026-11-23T16:02:10+01:00,,1,Cellar,i2c0-38,relative_humidity,81.2,f0fd07ee\r\n"},
		{{4, {2026, 11, 23, 16, 10, 0, true, 60}, false, 0, "Imp Nexus", "sys", "mcu_temperature", 413, 1},
		 "4,2026-11-23T16:10:00+01:00,,0,Imp Nexus,sys,mcu_temperature,41.3,0a3aca41\r\n"},
		{{4, {2026, 11, 23, 16, 10, 0, true, 60}, false, 0, "Imp Nexus", "sys", "uptime", 600, 0},
		 "4,2026-11-23T16:10:00+01:00,,0,Imp Nexus,sys,uptime,600,c9731e6d\r\n"},
	};
	static const struct {
		struct implab_summary sum;
		const char *line;
	} summaries[] = {
		{{{2026, 11, 23, 16, 0, 0, true, 60}, 1, "i2c0-38", "temperature", 2, 2, 1257, 1261, 1259},
		 "2026-11-23T16:00:00+01:00,1,i2c0-38,temperature,2,12.57,12.61,12.59,df642a9d\r\n"},
		{{{2026, 11, 23, 16, 0, 0, true, 60}, 1, "i2c0-38", "relative_humidity", 2, 1, 812, 814, 813},
		 "2026-11-23T16:00:00+01:00,1,i2c0-38,relative_humidity,2,81.2,81.4,81.3,d4769a85\r\n"},
		{{{2026, 11, 23, 16, 0, 0, true, 60}, 0, "sys", "mcu_temperature", 1, 1, 413, 413, 413},
		 "2026-11-23T16:00:00+01:00,0,sys,mcu_temperature,1,41.3,41.3,41.3,4099ee0e\r\n"},
		{{{2026, 11, 23, 16, 0, 0, true, 60}, 0, "sys", "uptime", 1, 0, 600, 600, 600},
		 "2026-11-23T16:00:00+01:00,0,sys,uptime,1,600,600,600,8f0a0bd3\r\n"},
	};

	for (size_t i = 0; i < ARRAY_SIZE(vectors); i++) {
		struct implab_record back;

		zassert_equal(implab_record_format(&vectors[i].rec, line, sizeof(line)), (int)strlen(vectors[i].line));
		zassert_str_equal(line, vectors[i].line, "vector %u", (unsigned int)i);
		zassert_ok(implab_record_parse(vectors[i].line, &back));
		assert_same(&back, &vectors[i].rec);
	}
	for (size_t i = 0; i < ARRAY_SIZE(summaries); i++) {
		zassert_equal(implab_summary_format(&summaries[i].sum, line, sizeof(line)),
			      (int)strlen(summaries[i].line));
		zassert_str_equal(line, summaries[i].line, "summary %u", (unsigned int)i);
	}
}

ZTEST_SUITE(implab_record, NULL, NULL, NULL, NULL, NULL);
