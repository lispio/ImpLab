/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Events and the recent log in RAM (include/implab/events.h): the EVENTS.CSV line, unsafe characters
 * in details, newest-first list for the screen, events and log text waiting for the card (lost when the
 * RAM ring wraps), events also in the log.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

#include <implab/errors.h>
#include <implab/events.h>

LOG_MODULE_REGISTER(test_events, LOG_LEVEL_INF);

static char text[1024];

/* Wait until the log thread has passed the messages to the backend. */
static void flush_log(void)
{
	log_flush();
}

/* Take all events waiting for the card; returns their number. */
static int drain_events(struct implab_event_rec *last)
{
	int n = 0;

	while (implab_events_peek(last)) {
		implab_events_commit();
		n++;
	}
	return n;
}

ZTEST(implab_events, test_1_csv_line)
{
	struct implab_event_rec ev = {
		.time = {2026, 11, 21, 19, 0, 0},
		.code = IMPLAB_EVENT_BOOT,
		.detail = "reset=power_on fw=0.0.1-dev",
	};
	char line[IMPLAB_EVENT_LINE_MAX + 1];
	int n = implab_event_format(&ev, line, sizeof(line));
	char expected[90] = "2026-11-21T19:00:00,,boot,S0000,reset=power_on fw=0.0.1-dev,";
	size_t len = strlen(expected);

	snprintf(&expected[len], sizeof(expected) - len, "%08x\r\n", crc32_ieee((const uint8_t *)expected, len - 1));
	TC_PRINT("%s", line);
	zassert_equal(n, (int)strlen(expected));
	zassert_str_equal(line, expected);

	ev.time_uncertain = true;
	implab_event_format(&ev, line, sizeof(line));
	zassert_not_null(strstr(line, ",U,boot,S0000,"), "flag U");

	/* The code in its column, right after the event. */
	ev.result = IMPLAB_ERROR_RESET_WATCHDOG;
	implab_event_format(&ev, line, sizeof(line));
	zassert_not_null(strstr(line, ",boot,E4501,reset="), "%s", line);
	ev.result = IMPLAB_SUCCESS;

	/* Local time with its offset from UTC. */
	ev.time_uncertain = false;
	ev.time.zoned = true;
	ev.time.utc_offset = 60;
	implab_event_format(&ev, line, sizeof(line));
	zassert_equal(strncmp(line, "2026-11-21T19:00:00+01:00,,boot,", 32), 0, "%s", line);
}

ZTEST(implab_events, test_1b_csv_line_read_back)
{
	struct implab_event_rec ev = {
		.time = {2026, 11, 25, 14, 30, 5},
		.code = IMPLAB_EVENT_WARNING,
		.result = IMPLAB_ERROR_ABOVE_MAX,
		.detail = "node=1 q=temperature limit=max value=25.31"};
	struct implab_event_rec back;
	char line[IMPLAB_EVENT_DETAIL_MAX + 64];

	zassert_true(implab_event_format(&ev, line, sizeof(line)) > 0);
	zassert_ok(implab_event_parse(line, &back));
	zassert_equal(back.code, IMPLAB_EVENT_WARNING);
	zassert_equal(back.result, IMPLAB_ERROR_ABOVE_MAX, "the code from its column");
	zassert_str_equal(back.detail, ev.detail);
	zassert_true(back.time.year == 2026 && back.time.minute == 30 && back.time.second == 5);
	zassert_false(back.time_uncertain);

	ev.time_uncertain = true;
	ev.detail[0] = '\0';
	zassert_true(implab_event_format(&ev, line, sizeof(line)) > 0);
	zassert_ok(implab_event_parse(line, &back), "an empty detail");
	zassert_true(back.time_uncertain);
	zassert_str_equal(back.detail, "");

	/* Flags as in the data files: U among letters of a newer firmware; anything else is not an event line. */
	static const char *const flags[] = {"UX", "XU", "X", "u", "U1"};
	static const bool uncertain[] = {true, true, false};

	for (size_t i = 0; i < ARRAY_SIZE(flags); i++) {
		char flagged[96];
		int n = snprintf(flagged, sizeof(flagged), "2026-11-25T10:00:00,%s,card_removed,S0000,,", flags[i]);

		snprintf(&flagged[n], sizeof(flagged) - n, "%08x\r\n", crc32_ieee((const uint8_t *)flagged, n - 1));
		if (i < ARRAY_SIZE(uncertain)) {
			zassert_ok(implab_event_parse(flagged, &back), "%s", flagged);
			zassert_equal(back.time_uncertain, uncertain[i], "%s", flagged);
		} else {
			zassert_equal(implab_event_parse(flagged, &back), -EINVAL, "%s", flagged);
		}
	}

	line[3] ^= 1;
	zassert_equal(implab_event_parse(line, &back), -EBADMSG, "a changed line");
	zassert_equal(implab_event_parse(IMPLAB_EVENT_HEADER, &back), -EBADMSG, "the header");
	zassert_equal(implab_event_parse("time,flags,event,detail,crc", &back), -EBADMSG, "the older header");
	zassert_equal(implab_event_parse("2026-11-25T10:00:00,,bo", &back), -EBADMSG, "a cut line");

	/* A line without the code column (a layout before the release), even with a right checksum: not read. */
	char old[96] = "2026-11-25T10:06:00,,node_error,node=1 code=E1201 sensor=i2c0-38,";
	size_t len = strlen(old);

	snprintf(&old[len], sizeof(old) - len, "%08x\r\n", crc32_ieee((const uint8_t *)old, len - 1));
	zassert_equal(implab_event_parse(old, &back), -EBADMSG, "%s", old);

	/* The code column without a code: not an event line. */
	char no_code[64] = "2026-11-25T10:00:00,,card_removed,,,";

	len = strlen(no_code);
	snprintf(&no_code[len], sizeof(no_code) - len, "%08x\r\n", crc32_ieee((const uint8_t *)no_code, len - 1));
	zassert_equal(implab_event_parse(no_code, &back), -EINVAL, "%s", no_code);
}

/* An event at hh:mm of 2026-11-25. */
static struct implab_event_rec at_code(int h, int m, enum implab_event_code code, uint16_t result, const char *detail)
{
	struct implab_event_rec ev = {.time = {2026, 11, 25, h, m, 0, true, 60}, .code = code, .result = result};

	snprintf(ev.detail, sizeof(ev.detail), "%s", detail);
	return ev;
}

static struct implab_event_rec at(int h, int m, enum implab_event_code code, const char *detail)
{
	return at_code(h, m, code, IMPLAB_SUCCESS, detail);
}

ZTEST(implab_events, test_1c_periods_of_a_node)
{
	/* EVENTS.CSV of the day, oldest first; they are fed newest first. */
	const struct implab_event_rec day[] = {
		at(9, 0, IMPLAB_EVENT_BOOT, "reset=power"),
		at(10, 5, IMPLAB_EVENT_WARNING, "node=1 q=temperature limit=max value=25.31"),
		at_code(10, 6, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_SENSOR_READ, "node=1 sensor=i2c0-38"),
		at_code(10, 6, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_NO_SENSOR, "node=12 sensor=i2c0-38"), /* another node */
		at_code(10, 7, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_OUT_OF_RANGE, "node=1 sensor=i2c0-38"), /* replaces it */
		at_code(10, 8, IMPLAB_EVENT_NODE_ERROR_CLEARED, IMPLAB_ERROR_OUT_OF_RANGE, "node=1"),
		at(10, 12, IMPLAB_EVENT_WARNING_CLEARED, "node=1 q=temperature limit=max"),
		at(10, 20, IMPLAB_EVENT_NODE_SILENT, "node=1 quiet_s=21"),
		at(10, 25, IMPLAB_EVENT_NODE_BACK, "node=1"),
		at(12, 0, IMPLAB_EVENT_WARNING, "node=1 q=relative_humidity limit=min value=28.1"),
		at(13, 0, IMPLAB_EVENT_BOOT, "reset=power"),
		at(13, 30, IMPLAB_EVENT_WARNING, "node=1 q=temperature limit=max value=26.0"),
	};
	struct implab_period_reader r;
	struct implab_period p[8];
	int n = 0;

	implab_period_reader_init(&r, 1, IMPLAB_PERIODS_ALL);
	for (int i = ARRAY_SIZE(day) - 1; i >= 0; i--) {
		if (implab_period_feed(&r, &day[i], &p[n])) {
			n++;
		}
	}
	zassert_equal(n, 6, "periods of node 1 only");
	/* Newest first. */
	zassert_true(p[0].type == IMPLAB_PERIOD_WARNING && p[0].how == IMPLAB_PERIOD_STILL_ON, "still on");
	zassert_true(p[1].type == IMPLAB_PERIOD_WARNING && p[1].how == IMPLAB_PERIOD_RESTART && p[1].end.hour == 13,
		     "ended by the restart");
	zassert_not_null(strstr(p[1].detail, "q=relative_humidity limit=min"));
	zassert_true(p[2].type == IMPLAB_PERIOD_NO_DATA && p[2].how == IMPLAB_PERIOD_ENDED && p[2].end.minute == 25);
	zassert_true(p[3].type == IMPLAB_PERIOD_ERROR && p[3].how == IMPLAB_PERIOD_ENDED && p[3].end.minute == 8);
	zassert_equal(p[3].result, IMPLAB_ERROR_OUT_OF_RANGE, "the code of the error, from its column");
	zassert_true(p[4].type == IMPLAB_PERIOD_ERROR && p[4].how == IMPLAB_PERIOD_REPLACED && p[4].end.minute == 7,
		     "E1201 ended by E1202");
	zassert_true(p[5].type == IMPLAB_PERIOD_WARNING && p[5].how == IMPLAB_PERIOD_ENDED && p[5].end.minute == 12 &&
		     p[5].begin.minute == 5, "the warning with its own end");

	/* Only errors: the same reading, fewer periods handed out. */
	implab_period_reader_init(&r, 1, IMPLAB_PERIODS_ERRORS);
	n = 0;
	for (int i = ARRAY_SIZE(day) - 1; i >= 0; i--) {
		if (implab_period_feed(&r, &day[i], &p[n])) {
			n++;
		}
	}
	zassert_equal(n, 2);
	zassert_true(p[0].type == IMPLAB_PERIOD_ERROR && p[1].how == IMPLAB_PERIOD_REPLACED);
}

/* The texts of the History screen and of the local page: one place for both. */
ZTEST(implab_events, test_1d_period_texts)
{
	const struct implab_event_rec day[] = {
		at(9, 0, IMPLAB_EVENT_BOOT, "reset=power"),
		at(10, 5, IMPLAB_EVENT_WARNING, "node=1 q=temperature limit=max value=25.31"),
		at_code(10, 6, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_SENSOR_READ, "node=1 sensor=i2c0-38"),
		at_code(10, 7, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_OUT_OF_RANGE, "node=1 sensor=i2c0-38"),
		at_code(10, 8, IMPLAB_EVENT_NODE_ERROR_CLEARED, IMPLAB_ERROR_OUT_OF_RANGE, "node=1"),
		at(10, 12, IMPLAB_EVENT_WARNING_CLEARED, "node=1 q=temperature limit=max"),
		at(10, 20, IMPLAB_EVENT_NODE_SILENT, "node=1 quiet_s=21"),
		at(12, 0, IMPLAB_EVENT_BOOT, "reset=power"),
		at(12, 30, IMPLAB_EVENT_NODE_OFFLINE, "node=1"),
		at(13, 0, IMPLAB_EVENT_WARNING, "node=1 q=relative_humidity limit=min value=28.1"),
	};
	struct implab_period_reader r;
	struct implab_period p[8];
	char what[128];
	char when[80];
	int n = 0;

	implab_period_reader_init(&r, 1, IMPLAB_PERIODS_ALL);
	for (int i = ARRAY_SIZE(day) - 1; i >= 0; i--) {
		if (implab_period_feed(&r, &day[i], &p[n])) {
			n++;
		}
	}
	zassert_equal(n, 6);
	implab_period_what(&p[0], what, sizeof(what));
	implab_period_when(&p[0], when, sizeof(when));
	zassert_str_equal(what, "Humidity < min, value 28.1");
	zassert_str_equal(when, "11-25 13:00:00 - still on");
	implab_period_what(&p[1], what, sizeof(what));
	zassert_str_equal(what, "Offline");
	implab_period_what(&p[2], what, sizeof(what));
	implab_period_when(&p[2], when, sizeof(when));
	zassert_str_equal(what, "No data");
	zassert_str_equal(when, "11-25 10:20:00 - 12:00:00 (1 h 40 min, Imp Nexus restarted)");
	implab_period_what(&p[3], what, sizeof(what));
	implab_period_when(&p[3], when, sizeof(when));
	zassert_str_equal(what, "E1202 out of range (i2c0-38)");
	zassert_str_equal(when, "11-25 10:07:00 - 10:08:00 (1 min 0 s)");
	implab_period_when(&p[4], when, sizeof(when));
	zassert_str_equal(when, "11-25 10:06:00 - 10:07:00 (1 min 0 s, another error)");
	implab_period_what(&p[5], what, sizeof(what));
	implab_period_when(&p[5], when, sizeof(when));
	zassert_str_equal(what, "Temperature > max, value 25.31");
	zassert_str_equal(when, "11-25 10:05:00 - 10:12:00 (7 min 0 s)");

	/* Over midnight: the end with its day; a long period in days. */
	p[5].end = (struct implab_datetime){2026, 11, 27, 11, 5, 0, true, 60};
	implab_period_when(&p[5], when, sizeof(when));
	zassert_str_equal(when, "11-25 10:05:00 - 11-27 11:05:00 (2 d 1 h)");
}

ZTEST(implab_events, test_2_detail_is_made_safe)
{
	struct implab_event_rec ev;

	drain_events(&ev);
	implab_event(IMPLAB_EVENT_DATA_DELETED, "file=%s, \"x\" =1+1", "2026/20261121.CSV");
	zassert_true(implab_events_peek(&ev));
	TC_PRINT("detail: %s\n", ev.detail);
	zassert_str_equal(ev.detail, "file=2026/20261121.CSV_ _x_ =1_1");
	zassert_true(ev.time_uncertain, "clock not set in this test");
	implab_events_commit();

	char longer[100];

	memset(longer, 'a', sizeof(longer) - 1);
	longer[sizeof(longer) - 1] = '\0';
	implab_event(IMPLAB_EVENT_BOOT, "%s", longer);
	zassert_true(implab_events_peek(&ev));
	zassert_equal(strlen(ev.detail), IMPLAB_EVENT_DETAIL_MAX, "detail cut");
	implab_events_commit();

	/* The longest detail of the firmware: a start with a build some commits after a tag, changed files. */
	static const char boot[] = "reset=power_on fw=0.0.1-dev build=0.1.0-12-g0123456789ab-dirty";

	implab_event(IMPLAB_EVENT_BOOT, "%s", boot);
	zassert_true(implab_events_peek(&ev));
	zassert_str_equal(ev.detail, boot, "not cut");
	implab_events_commit();
}

ZTEST(implab_events, test_3_recent_newest_first)
{
	implab_event(IMPLAB_EVENT_CARD_REMOVED, NULL);
	implab_event(IMPLAB_EVENT_CARD_INSERTED, "size_mb=%u", 30560);
	implab_events_recent(text, sizeof(text));
	TC_PRINT("%s", text);
	char *inserted = strstr(text, "card_inserted S0000 size_mb=30560");
	char *removed = strstr(text, "card_removed");

	zassert_not_null(inserted);
	zassert_not_null(removed);
	zassert_true(inserted < removed, "newest first");
	zassert_not_null(strstr(text, "(U) "), "uncertain time marked");
}

ZTEST(implab_events, test_4_unwritten_events_lost_when_ring_wraps)
{
	struct implab_event_rec ev;

	drain_events(&ev);
	uint32_t lost_before = implab_events_lost();

	for (int i = 0; i < CONFIG_IMPLAB_EVENTS_QUEUE + 2; i++) {
		implab_event(IMPLAB_EVENT_VALUES_LOST, "count=%d", i);
	}
	zassert_equal(implab_events_lost() - lost_before, 2);
	zassert_equal(drain_events(&ev), CONFIG_IMPLAB_EVENTS_QUEUE, "the newest are kept");
	zassert_str_equal(ev.detail, "count=5");
}

ZTEST(implab_events, test_5_events_and_messages_in_the_log)
{
	uint32_t lost;
	static char chunk[2048];

	flush_log();
	while (implab_log_peek(chunk, sizeof(chunk), &lost) > 0) {
		implab_log_commit(implab_log_peek(chunk, sizeof(chunk), &lost));
	}
	implab_event(IMPLAB_EVENT_TIME_SET, "by=user uptime=%u", 42);
	LOG_INF("a message after the event");
	LOG_DBG("a debug message, not kept");
	flush_log();

	size_t n = implab_log_peek(chunk, sizeof(chunk) - 1, &lost);

	chunk[n] = '\0';
	TC_PRINT("%s", chunk);
	zassert_not_null(strstr(chunk, "event time_set S0000 by=user uptime=42"), "event in the log, with its code");
	zassert_not_null(strstr(chunk, "a message after the event"));
	zassert_is_null(strstr(chunk, "debug message"), "only up to INF");
	implab_log_commit(n);

	implab_log_recent(text, sizeof(text));
	zassert_not_null(strstr(text, "a message after the event"), "shown on the screen");
}

ZTEST(implab_events, test_6_log_text_lost_when_ring_wraps)
{
	uint32_t lost;
	static char chunk[1024];

	for (int i = 0; i < 20; i++) {
		LOG_INF("filling the log ring, line %d of 20", i);
	}
	flush_log();
	size_t n = implab_log_peek(chunk, sizeof(chunk) - 1, &lost);

	zassert_true(n <= CONFIG_IMPLAB_LOG_BUFFER);
	zassert_true(lost > 0, "text that did not fit is counted");
	TC_PRINT("kept %u B, lost %u B\n", (unsigned int)n, lost);
	implab_log_commit(n);

	/* The screen shows complete lines only. */
	implab_log_recent(text, sizeof(text));
	zassert_not_null(strstr(text, "line 19 of 20"));
	zassert_true(text[0] == '[', "starts at a complete line: %.20s", text);
}

ZTEST(implab_events, test_7_log_time_since_start_then_date)
{
	uint32_t lost;
	static char chunk[1024];
	size_t n;

	flush_log();
	while ((n = implab_log_peek(chunk, sizeof(chunk), &lost)) > 0) {
		implab_log_commit(n);
	}

	LOG_INF("before the clock is set");
	flush_log();
	n = implab_log_peek(chunk, sizeof(chunk) - 1, &lost);
	chunk[n] = '\0';
	TC_PRINT("%s", chunk);
	zassert_true(chunk[0] == '[' && chunk[3] == ':' && chunk[6] == ':' && chunk[9] == '.' && chunk[13] == ']',
		     "time since start: %.20s", chunk);
	implab_log_commit(n);

	struct implab_datetime set = {2026, 11, 23, 14, 35, 0};

	zassert_ok(implab_clock_set(&set));
	LOG_INF("after the clock is set");
	flush_log();
	n = implab_log_peek(chunk, sizeof(chunk) - 1, &lost);
	chunk[n] = '\0';
	TC_PRINT("%s", chunk);
	zassert_equal(strncmp(chunk, "[2026-11-23T14:35:0", 19), 0, "date and time: %.30s", chunk);
	zassert_equal(strncmp(&chunk[24], "+00:00] ", 8), 0, "with the offset: %.34s", chunk);
	zassert_not_null(strstr(chunk, "<inf> test_events: after the clock is set"));
	implab_log_commit(n);
}

/*
 * Long after start the date is still right: a 32-bit log timestamp wrapped (on the ESP32-C6 every 268 s,
 * on native_sim every 71.6 min) and the date in the log line jumped back.
 */
ZTEST(implab_events, test_8_log_date_long_after_start)
{
	uint32_t lost;
	static char chunk[1024];
	size_t n;
	struct implab_datetime set = {2026, 11, 23, 10, 0, 0};

	zassert_ok(implab_clock_set(&set));
	k_sleep(K_MINUTES(72));
	flush_log();
	while ((n = implab_log_peek(chunk, sizeof(chunk), &lost)) > 0) {
		implab_log_commit(n);
	}
	LOG_INF("72 minutes later");
	flush_log();
	n = implab_log_peek(chunk, sizeof(chunk) - 1, &lost);
	chunk[n] = '\0';
	TC_PRINT("%s", chunk);
	zassert_equal(strncmp(chunk, "[2026-11-23T11:12:0", 19), 0, "date and time: %.30s", chunk);
	implab_log_commit(n);
}

/* An event of the card vectors at hh:mm:ss of 2026-11-23, local time +01:00. */
#define AT(h, m, s) {2026, 11, 23, h, m, s, true, 60}

/*
 * The test vectors of the card format (doc/card.md, "Test vectors", doc/card-example/IMPLAB/EVENTS.CSV): the same
 * lines from the same events, byte for byte, and read back. Their checksums were worked out by zlib.crc32.
 */
ZTEST(implab_events, test_card_vectors)
{
	static const struct {
		struct implab_event_rec ev;
		const char *line;
	} vectors[] = {
		{{{2000, 1, 1, 0, 0, 0}, true, IMPLAB_EVENT_BOOT, IMPLAB_SUCCESS,
		  "reset=power_on fw=0.1.0 build=0123456789ab"},
		 "2000-01-01T00:00:00,U,boot,S0000,reset=power_on fw=0.1.0 build=0123456789ab,6c8f7119\r\n"},
		{{{2000, 1, 1, 0, 0, 2}, true, IMPLAB_EVENT_CARD_INSERTED, IMPLAB_SUCCESS, "size_mb=7580"},
		 "2000-01-01T00:00:02,U,card_inserted,S0000,size_mb=7580,aa75cfd3\r\n"},
		{{AT(15, 59, 50), false, IMPLAB_EVENT_TIME_SET, IMPLAB_SUCCESS, "by=user uptime=12"},
		 "2026-11-23T15:59:50+01:00,,time_set,S0000,by=user uptime=12,fd6e787a\r\n"},
		{{AT(16, 0, 4), false, IMPLAB_EVENT_NODE_JOINED, IMPLAB_SUCCESS_NODE_JOINED, "node=1 again=0"},
		 "2026-11-23T16:00:04+01:00,,node_joined,S0905,node=1 again=0,c526c8d7\r\n"},
		{{AT(16, 0, 5), false, IMPLAB_EVENT_NODE_EVENT, IMPLAB_SUCCESS_NODE_STARTED, "node=1 reason=power_on"},
		 "2026-11-23T16:00:05+01:00,,node_event,S0201,node=1 reason=power_on,707c00ec\r\n"},
		{{AT(16, 5, 12), false, IMPLAB_EVENT_PIN_WRONG, IMPLAB_ERROR_PIN_WRONG,
		  "attempt=1 by=web ip=192.168.0.23"},
		 "2026-11-23T16:05:12+01:00,,pin_wrong,E6901,attempt=1 by=web ip=192.168.0.23,8ad31308\r\n"},
		{{AT(16, 6, 0), false, IMPLAB_EVENT_NODE_COMMAND, IMPLAB_SUCCESS, "node=1 cmd=set_interval arg=60"},
		 "2026-11-23T16:06:00+01:00,,node_cmd,S0000,node=1 cmd=set_interval arg=60,8e4e1a3f\r\n"},
		{{AT(16, 6, 10), false, IMPLAB_EVENT_NODE_COMMAND_RESULT, IMPLAB_SUCCESS, "node=1 cmd=set_interval arg=60"},
		 "2026-11-23T16:06:10+01:00,,node_cmd_result,S0000,node=1 cmd=set_interval arg=60,b9f43877\r\n"},
		{{AT(16, 7, 20), false, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_SENSOR_READ, "node=1 sensor=i2c0-38"},
		 "2026-11-23T16:07:20+01:00,,node_error,E1201,node=1 sensor=i2c0-38,953b8f7c\r\n"},
		{{AT(16, 8, 20), false, IMPLAB_EVENT_NODE_ERROR_CLEARED, IMPLAB_ERROR_SENSOR_READ, "node=1"},
		 "2026-11-23T16:08:20+01:00,,node_error_cleared,E1201,node=1,00fedff0\r\n"},
	};
	char line[IMPLAB_EVENT_LINE_MAX + 1];

	for (size_t i = 0; i < ARRAY_SIZE(vectors); i++) {
		const struct implab_event_rec *ev = &vectors[i].ev;
		struct implab_event_rec back;

		zassert_equal(implab_event_format(ev, line, sizeof(line)), (int)strlen(vectors[i].line));
		zassert_str_equal(line, vectors[i].line, "vector %u", (unsigned int)i);
		zassert_ok(implab_event_parse(vectors[i].line, &back));
		zassert_true(back.code == ev->code && back.result == ev->result &&
			     back.time_uncertain == ev->time_uncertain && back.time.hour == ev->time.hour &&
			     back.time.second == ev->time.second && back.time.utc_offset == ev->time.utc_offset,
			     "vector %u read back", (unsigned int)i);
		zassert_str_equal(back.detail, ev->detail);
	}
}

ZTEST_SUITE(implab_events, NULL, NULL, NULL, NULL, NULL);
