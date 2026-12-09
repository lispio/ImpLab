/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Events kept in RAM (see include/implab/events.h).
 *
 * A ring of the latest CONFIG_IMPLAB_EVENTS_QUEUE events: the screen shows all of them, the SD card
 * thread writes the ones not on the card yet. An event not written before the ring wraps is counted
 * as lost (only possible after many events without a card).
 *
 * The audit events (table "audit" below) also go to the security log in flash at once
 * (include/implab/seclog.h), so they stay when the card is taken away. A new event that shows access,
 * a change of settings or of the device, or a security code (Ex9xx), belongs in that table.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/crc.h>

#include <implab/errors.h>
#include <implab/events.h>
#include <implab/record.h>
#if defined(CONFIG_IMPLAB_SECLOG)
#include <implab/seclog.h>
#endif

LOG_MODULE_REGISTER(implab_event, LOG_LEVEL_INF);

#define SIZE CONFIG_IMPLAB_EVENTS_QUEUE

static const char *const names[IMPLAB_EVENT_COUNT] = {
	[IMPLAB_EVENT_BOOT] = "boot",
	[IMPLAB_EVENT_TIME_SET] = "time_set",
	[IMPLAB_EVENT_CARD_INSERTED] = "card_inserted",
	[IMPLAB_EVENT_CARD_REMOVED] = "card_removed",
	[IMPLAB_EVENT_CARD_UNREADABLE] = "card_unreadable",
	[IMPLAB_EVENT_DATA_WARNING] = "data_warning",
	[IMPLAB_EVENT_DATA_CRITICAL] = "data_critical",
	[IMPLAB_EVENT_DATA_DELETED] = "data_deleted",
	[IMPLAB_EVENT_VALUES_LOST] = "values_lost",
	[IMPLAB_EVENT_SETTING_CHANGED] = "setting_changed",
	[IMPLAB_EVENT_PIN_SET] = "pin_set",
	[IMPLAB_EVENT_PIN_REMOVED] = "pin_removed",
	[IMPLAB_EVENT_PIN_WRONG] = "pin_wrong",
	[IMPLAB_EVENT_PIN_LOCKED] = "pin_locked",
	[IMPLAB_EVENT_WIFI_CONNECTED] = "wifi_connected",
	[IMPLAB_EVENT_WIFI_LOST] = "wifi_lost",
	[IMPLAB_EVENT_WIFI_FAILED] = "wifi_failed",
	[IMPLAB_EVENT_NODE_JOINED] = "node_joined",
	[IMPLAB_EVENT_NODE_REMOVED] = "node_removed",
	[IMPLAB_EVENT_NODE_ERROR] = "node_error",
	[IMPLAB_EVENT_NODE_ERROR_CLEARED] = "node_error_cleared",
	[IMPLAB_EVENT_NODE_COMMAND] = "node_cmd",
	[IMPLAB_EVENT_NODE_COMMAND_RESULT] = "node_cmd_result",
	[IMPLAB_EVENT_NODE_SILENT] = "node_silent",
	[IMPLAB_EVENT_NODE_BACK] = "node_back",
	[IMPLAB_EVENT_WARNING] = "warning",
	[IMPLAB_EVENT_WARNING_CLEARED] = "warning_cleared",
	[IMPLAB_EVENT_NODE_OFFLINE] = "node_offline",
	[IMPLAB_EVENT_NODE_ONLINE] = "node_online",
	[IMPLAB_EVENT_WEB_CERTIFICATE] = "web_certificate",
	[IMPLAB_EVENT_WEB_LOGIN] = "web_login",
	[IMPLAB_EVENT_WEB_LOGOUT] = "web_logout",
	[IMPLAB_EVENT_WEB_BUSY] = "web_busy",
	[IMPLAB_EVENT_WEB_DOWNLOAD] = "web_download",
	[IMPLAB_EVENT_WEB_ENABLED] = "web_enabled",
	[IMPLAB_EVENT_WEB_DISABLED] = "web_disabled",
	[IMPLAB_EVENT_WIFI_AP_STARTED] = "wifi_ap_started",
	[IMPLAB_EVENT_WIFI_AP_JOINED] = "wifi_ap_joined",
	[IMPLAB_EVENT_WIFI_AP_LEFT] = "wifi_ap_left",
	[IMPLAB_EVENT_SETTINGS_NEWER] = "settings_newer",
	[IMPLAB_EVENT_CARD_NEWER] = "card_newer",
	[IMPLAB_EVENT_NODE_REFUSED] = "node_refused",
	[IMPLAB_EVENT_NODE_FIRMWARE] = "node_firmware",
	[IMPLAB_EVENT_NODE_EVENT] = "node_event",
	[IMPLAB_EVENT_NODE_EVENT_CLEARED] = "node_event_cleared",
	[IMPLAB_EVENT_CARD_FAILED] = "card_failed",
	[IMPLAB_EVENT_SETUP_STARTED] = "setup_started",
	[IMPLAB_EVENT_SETUP_ENDED] = "setup_ended",
};

/* Audit events: also in the security log in flash (doc/security.en.md, "Security log"). */
static const bool audit[IMPLAB_EVENT_COUNT] = {
	[IMPLAB_EVENT_BOOT] = true, /* every start, with the firmware version: updates show too */
	[IMPLAB_EVENT_TIME_SET] = true,
	[IMPLAB_EVENT_CARD_INSERTED] = true,
	[IMPLAB_EVENT_CARD_REMOVED] = true,
	[IMPLAB_EVENT_SETTING_CHANGED] = true,
	[IMPLAB_EVENT_PIN_SET] = true,
	[IMPLAB_EVENT_PIN_REMOVED] = true,
	[IMPLAB_EVENT_PIN_WRONG] = true,
	[IMPLAB_EVENT_PIN_LOCKED] = true,
	[IMPLAB_EVENT_NODE_JOINED] = true,
	[IMPLAB_EVENT_NODE_REMOVED] = true,
	[IMPLAB_EVENT_WEB_CERTIFICATE] = true,
	[IMPLAB_EVENT_WEB_LOGIN] = true,
	[IMPLAB_EVENT_WEB_LOGOUT] = true,
	[IMPLAB_EVENT_WEB_BUSY] = true,
	[IMPLAB_EVENT_WEB_DOWNLOAD] = true,
	[IMPLAB_EVENT_WEB_ENABLED] = true,
	[IMPLAB_EVENT_WEB_DISABLED] = true,
	[IMPLAB_EVENT_WIFI_AP_STARTED] = true,
	[IMPLAB_EVENT_WIFI_AP_JOINED] = true,
	[IMPLAB_EVENT_SETTINGS_NEWER] = true,
	[IMPLAB_EVENT_CARD_NEWER] = true,
	[IMPLAB_EVENT_NODE_REFUSED] = true,
	[IMPLAB_EVENT_NODE_FIRMWARE] = true, /* a node's firmware changed: an update, or someone flashed it */
	[IMPLAB_EVENT_SETUP_STARTED] = true, /* the settings open without a login: someone at the device */
	[IMPLAB_EVENT_SETUP_ENDED] = true,
};

bool implab_event_is_audit(enum implab_event_code code)
{
	return code < IMPLAB_EVENT_COUNT && audit[code];
}

static struct implab_event_rec ring[SIZE];
static uint32_t total;   /* events recorded since start */
static uint32_t written; /* events on the card */
static uint32_t lost;
static uint32_t peeked; /* value of "written" at the last implab_events_peek() */
static K_MUTEX_DEFINE(lock);

const char *implab_event_name(enum implab_event_code code)
{
	return code < IMPLAB_EVENT_COUNT ? names[code] : "unknown";
}

/* Details are made by the firmware; anything unexpected becomes "_" (no commas, quotes, formulas). */
static void sanitize(char *s)
{
	for (; *s != '\0'; s++) {
		char c = *s;

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' ||
		      c == '_' || c == '.' || c == '=' || c == ':' || c == '/' || c == '-')) {
			*s = '_';
		}
	}
}

static void record(enum implab_event_code code, uint16_t result, const char *fmt, va_list args);

void implab_event(enum implab_event_code code, const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	record(code, IMPLAB_SUCCESS, fmt, args);
	va_end(args);
}

void implab_event_code(enum implab_event_code code, uint16_t result, const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	record(code, result, fmt, args);
	va_end(args);
}

static void record(enum implab_event_code code, uint16_t result, const char *fmt, va_list args)
{
	struct implab_event_rec ev = {.code = code, .result = result};

	if (code >= IMPLAB_EVENT_COUNT) {
		return;
	}
	if (fmt != NULL) {
		vsnprintf(ev.detail, sizeof(ev.detail), fmt, args);
	}
	sanitize(ev.detail);
	ev.time_uncertain = !implab_clock_is_set();
	if (implab_clock_get(&ev.time) != 0 || !implab_datetime_is_valid(&ev.time)) {
		/* Before the clock started: the start of the uncertain time, so the event is still written. */
		ev.time = (struct implab_datetime){2000, 1, 1, 0, 0, 0};
		ev.time_uncertain = true;
	}
	/* The code right after the name, as on the screen and in EVENTS.CSV. */
	if (ev.detail[0] != '\0') {
		LOG_INF("event %s " IMPLAB_CODE_FMT " %s", names[code], IMPLAB_CODE_ARG(result), ev.detail);
	} else {
		LOG_INF("event %s " IMPLAB_CODE_FMT, names[code], IMPLAB_CODE_ARG(result));
	}

	k_mutex_lock(&lock, K_FOREVER);
	if (total - written >= SIZE) {
		written++; /* the oldest unwritten event is overwritten */
		lost++;
	}
	ring[total % SIZE] = ev;
	total++;
	k_mutex_unlock(&lock);
#if defined(CONFIG_IMPLAB_SECLOG)
	/*
	 * Outside the lock: a flash write may take a moment. The audit events, and every event with a security code
	 * (kind 9, the golden rule), whatever its name, e.g. a node's own security code in node_event.
	 */
	if (audit[code] || implab_error_is_security(result)) {
		(void)implab_seclog_add(&ev);
	}
#endif
}

int implab_event_format(const struct implab_event_rec *ev, char *buf, size_t size)
{
	char time[IMPLAB_DATETIME_TEXT_MAX + 1];

	if (implab_datetime_format(&ev->time, time, sizeof(time)) < 0) {
		return -EINVAL;
	}
	int n = snprintf(buf, size, "%s,%s,%s," IMPLAB_CODE_FMT ",%s,", time, ev->time_uncertain ? "U" : "",
			 implab_event_name(ev->code), IMPLAB_CODE_ARG(ev->result), ev->detail);

	if (n < 0 || (size_t)n + 8 + IMPLAB_LINE_END_LEN + 1 > size) {
		return -ENOSPC;
	}
	n += snprintf(&buf[n], size - n, "%08x" IMPLAB_LINE_END, crc32_ieee((const uint8_t *)buf, n - 1));
	return n;
}

int implab_event_parse(const char *line, struct implab_event_rec *ev)
{
	size_t len = strcspn(line, "\r\n");
	const char *crc = NULL;
	const char *c[4]; /* the commas after time, flags, event and code */
	int n = 0;

	for (size_t i = 0; i < len; i++) {
		if (line[i] == ',') {
			if (n < 4) {
				c[n] = &line[i];
			}
			n++;
			crc = &line[i];
		}
	}
	/* time,flags,event,code,detail,crc: the detail has no comma. */
	if (n != 5 || &line[len] - crc != 9) {
		return -EBADMSG;
	}
	char hex[9];
	char *end;

	memcpy(hex, crc + 1, 8);
	hex[8] = '\0';
	if (strtoul(hex, &end, 16) != crc32_ieee((const uint8_t *)line, crc - line) || *end != '\0') {
		return -EBADMSG;
	}
	*ev = (struct implab_event_rec){0};
	if (!implab_datetime_parse(line, c[0] - line, &ev->time)) {
		return -EINVAL;
	}
	/* Flags as in the data files: "U" time uncertain; other upper-case letters are flags of a newer firmware. */
	for (const char *f = c[0] + 1; f < c[1]; f++) {
		if (*f < 'A' || *f > 'Z') {
			return -EINVAL;
		}
		ev->time_uncertain |= *f == 'U';
	}
	size_t name_len = c[2] - c[1] - 1;
	bool found = false;

	for (int code = 0; code < IMPLAB_EVENT_COUNT && !found; code++) {
		if (names[code] != NULL && strlen(names[code]) == name_len && strncmp(names[code], c[1] + 1, name_len) == 0) {
			ev->code = (uint8_t)code;
			found = true;
		}
	}
	const char *detail = c[3];
	size_t detail_len = crc - detail - 1;

	if (!found || detail_len > IMPLAB_EVENT_DETAIL_MAX) {
		return -EINVAL;
	}
	memcpy(ev->detail, detail + 1, detail_len);
	ev->detail[detail_len] = '\0';
	/* The code column must have a code. */
	const char *code_text = c[2] + 1;

	if (code_text[0] != 'E' && code_text[0] != 'S') {
		return -EINVAL;
	}
	ev->result = (uint16_t)strtoul(&code_text[1], NULL, 10);
	return 0;
}

size_t implab_events_recent(char *buf, size_t size)
{
	size_t len = 0;

	buf[0] = '\0';
	k_mutex_lock(&lock, K_FOREVER);
	for (uint32_t i = 0; i < MIN(total, SIZE) && len + 1 < size; i++) {
		const struct implab_event_rec *ev = &ring[(total - 1 - i) % SIZE];
		int n = snprintf(&buf[len], size - len, "%s%02u:%02u:%02u  %s " IMPLAB_CODE_FMT " %s\n",
				 ev->time_uncertain ? "(U) " : "", ev->time.hour, ev->time.minute, ev->time.second,
				 names[ev->code], IMPLAB_CODE_ARG(ev->result), ev->detail);

		if (n < 0 || len + n >= size) {
			buf[len] = '\0';
			break;
		}
		len += n;
	}
	k_mutex_unlock(&lock);
	return len;
}

bool implab_events_peek(struct implab_event_rec *ev)
{
	bool any;

	k_mutex_lock(&lock, K_FOREVER);
	any = written < total;
	if (any) {
		*ev = ring[written % SIZE];
		peeked = written;
	}
	k_mutex_unlock(&lock);
	return any;
}

void implab_events_commit(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	/* Unless the event was overwritten (and counted as lost) while it was being written. */
	if (written == peeked && written < total) {
		written++;
	}
	k_mutex_unlock(&lock);
}

uint32_t implab_events_lost(void)
{
	return lost;
}
