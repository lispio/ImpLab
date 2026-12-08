
/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The API of the local page (doc/communication.md, /local/v1/...), on the service of web.c:
 *
 *   GET  /local/v1/session            {"access":"open"|"ok"|"login"|"busy"|"setup"}, the firmware once allowed;
 *                                     in the setup mode also "setup_s": the seconds left
 *   POST /local/v1/login   pin=1234   200 + cookie, 401 wrong PIN, 429 wait, 409 busy
 *   POST /local/v1/logout
 *   GET  /local/v1/files[?dir=DATA/2026]   the list (include/implab/webfiles.h)
 *   GET  /local/v1/file?path=EVENTS.CSV    a file, as a download
 *   GET  /local/v1/settings                Wi-Fi, the own network, whether a PIN and a screen exist, the time and
 *                                          the time zone; no password
 *   POST /local/v1/settings                all the settings at once (save_settings()): {"saved":true,"login":...}
 *   POST /local/v1/setup/end               Finish: the setup mode ends (404 when it is off)
 *   GET  /local/v1/info                    what the screen's Info shows (the firmware, the uptime, the card), no hw_id
 *   GET  /local/v1/seclog[?before=N]       the security log in flash, SECLOG_PAGE entries from the newest (or before N)
 *   GET  /local/v1/recent/events, /recent/log   the latest events and log lines in RAM, as text (the files: on the card)
 *   GET  /local/v1/nodes                   the nodes' tiles of Home, in the screen order (one node per part)
 *   GET  /local/v1/node?id=N               one node: its screen and Node info (in parts)
 *   POST /local/v1/node/name (id, name), /node/forget (id[, here=yes])   as on the node's screen
 *   POST /local/v1/node/command (id, command=ping|set_interval, interval)  as in Node settings
 *   POST /local/v1/node/move (id, dir=-1|1)   one place earlier or later in the screen order
 *   POST /local/v1/node/warnings (id, no_data_n, offline, q<i>_above, _below, _hysteresis, _delay_s)   its warnings
 *   GET  /local/v1/node/history?id=N[&kind=all|warnings|errors][&older=yes]   its history from the card, as on
 *                                     its History screen: HISTORY_ROWS periods, newest first (older=yes: the next ones)
 *   GET  /local/v1/node/chart?id=N&q=I[&range=1h|24h|7d]   a chart of its quantity I from the card, as on its
 *                                     Chart screen: the points, drawn by the browser
 *   GET  /local/v1/warnings                what needs attention (the screen's Warnings) and whether the clock is set
 *   GET  /local/v1/join                    the join window of Add node: its state and the nodes asking to join
 *   POST /local/v1/join/open, /join/close, /join/accept (uuid=...)   Add node, as on the screen
 *
 * Files and settings need the session (include/implab/websession.h): 401 without one, 409 while another device
 * has it. A request that changes a setting must also carry the header "X-Implab: 1" (403 without it): a page of
 * another site cannot add it without asking the nexus first (CORS), which it never allows, so such a page cannot
 * change the settings of an open nexus (no PIN) through the browser. The settings are saved with the same functions
 * as on the screen, so the events are the same. The page does not give out the device's secrets: the passwords are
 * only written, never sent back (the own network's password too: the user types it, there is no random one here,
 * which only a screen could show). One connection at a time, so the state of a request or a reply in
 * parts is static. The PIN, the passwords and the token are never logged, and their buffers are cleared after use.
 *
 * In the setup mode (include/implab/setup.h: BOOT held, an open network) the settings need no session, the files,
 * Info, the logs, the nodes (their history and charts too) and the warnings are refused (403 {"error":"setup"}): someone at the device sets Wi-Fi, the PIN and the time, nothing else.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/wifi.h>
#include <zephyr/sys/util.h>

#include <implab/attention.h>
#include <implab/clock.h>
#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>
#include <implab/pin.h>
#include <implab/record.h>
#include <implab/seclog.h>
#include <implab/setup.h>
#include <implab/storage.h>
#include <implab/value.h>
#include <implab/web.h>
#include <implab/webfiles.h>
#include <implab/websession.h>
#include <implab/wifi.h>

LOG_MODULE_REGISTER(implab_web_api, LOG_LEVEL_INF);

#define CHUNK       1024
#define COOKIE_NAME "implab"
#define BODY_MAX    32 /* "pin=12345678" */
/* The settings form with every field at its longest, every byte of the values as %XX. */
#define FORM_MAX                                                                                             \
	(sizeof("mode=client&ssid=&password=&forget=yes&ap_password=&pin=&pin_remove=yes&utc=&time="            \
		"&utc_offset_min=&dst=none&name=") +                                                            \
	 3 * (IMPLAB_WIFI_SSID_MAX + 2 * IMPLAB_WIFI_PASSWORD_MAX + IMPLAB_PIN_MAX + UTC_MAX + TIME_LEN +       \
	      OFFSET_MAX + IMPLAB_NODE_NAME_MAX))
/* The longest values of the time fields: seconds since 1970 (12 digits), "YYYY-MM-DDTHH:MM:SS", "-720". */
#define UTC_MAX    12
#define TIME_LEN   (sizeof("YYYY-MM-DDTHH:MM:SS") - 1)
#define OFFSET_MAX 4
#define WRITE_HEADER "X-Implab"

HTTP_SERVER_REGISTER_HEADER_CAPTURE(implab_web_cookie, "Cookie");
HTTP_SERVER_REGISTER_HEADER_CAPTURE(implab_web_write, WRITE_HEADER);
/* The server drops a header value longer than its buffer: the cookie must fit (with a little room). */
BUILD_ASSERT(CONFIG_HTTP_SERVER_MAX_HEADER_LEN >= sizeof(COOKIE_NAME "=") + IMPLAB_WEB_TOKEN_TEXT + 16,
	     "CONFIG_HTTP_SERVER_MAX_HEADER_LEN too small for the session cookie");
BUILD_ASSERT(CONFIG_HTTP_SERVER_CAPTURE_HEADER_BUFFER_SIZE >=
		     sizeof("Cookie" COOKIE_NAME "=") + IMPLAB_WEB_TOKEN_TEXT + sizeof(WRITE_HEADER "1"),
	     "CONFIG_HTTP_SERVER_CAPTURE_HEADER_BUFFER_SIZE too small for the session cookie and " WRITE_HEADER);

static uint8_t chunk[CHUNK];
static char cookie[sizeof(COOKIE_NAME "=; Path=/; Secure; HttpOnly; SameSite=Strict") + IMPLAB_WEB_TOKEN_TEXT];
static const struct http_header set_cookie[] = {{.name = "Set-Cookie", .value = cookie}};

/* The client's IPv4 address as text ("" if unknown). */
static void client_ip(struct http_client_ctx *client, char ip[IMPLAB_WEB_IP_TEXT])
{
	struct net_sockaddr_in a;
	net_socklen_t len = sizeof(a);

	ip[0] = '\0';
	if (zsock_getpeername(client->fd, (struct net_sockaddr *)&a, &len) == 0 && a.sin_family == NET_AF_INET) {
		zsock_inet_ntop(NET_AF_INET, &a.sin_addr, ip, IMPLAB_WEB_IP_TEXT);
	}
}

/* The session token from the Cookie header ("" if none). */
static void cookie_token(const struct http_request_ctx *rq, char token[IMPLAB_WEB_TOKEN_TEXT])
{
	token[0] = '\0';
	for (size_t i = 0; i < rq->header_count; i++) {
		const char *v = rq->headers[i].value;

		if (strcasecmp(rq->headers[i].name, "Cookie") != 0 || v == NULL) {
			continue;
		}
		for (const char *p = v; (p = strstr(p, COOKIE_NAME "=")) != NULL; p++) {
			if (p == v || p[-1] == ' ' || p[-1] == ';') {
				p += sizeof(COOKIE_NAME);
				size_t n = strcspn(p, "; ");

				if (n < IMPLAB_WEB_TOKEN_TEXT) {
					memcpy(token, p, n);
					token[n] = '\0';
				}
				return;
			}
		}
	}
}

static enum implab_web_access access_of(struct http_client_ctx *client, const struct http_request_ctx *rq)
{
	char token[IMPLAB_WEB_TOKEN_TEXT];
	char ip[IMPLAB_WEB_IP_TEXT];

	cookie_token(rq, token);
	client_ip(client, ip);
	enum implab_web_access a = implab_web_access(token, ip);

	memset(token, 0, sizeof(token));
	return a;
}

static void reply(struct http_response_ctx *rsp, enum http_status status, const char *json)
{
	rsp->status = status;
	rsp->body = (const uint8_t *)json;
	rsp->body_len = strlen(json);
	rsp->final_chunk = true;
}

/* The settings: without a session in the setup mode (someone at the device). */
static enum implab_web_access settings_access(struct http_client_ctx *client, const struct http_request_ctx *rq)
{
	return implab_setup_active() ? IMPLAB_WEB_ALLOWED : access_of(client, rq);
}

/* A refused request: @return true if it was refused (the reply is set). */
static bool refused(enum implab_web_access a, struct http_response_ctx *rsp)
{
	if (a == IMPLAB_WEB_LOGIN) {
		reply(rsp, HTTP_401_UNAUTHORIZED, "{\"error\":\"login\"}");
		return true;
	}
	if (a == IMPLAB_WEB_BUSY) {
		reply(rsp, HTTP_409_CONFLICT, "{\"error\":\"busy\"}");
		return true;
	}
	return false;
}

/* The card's files: also refused in the setup mode, which is for the settings only. */
static bool files_refused(struct http_client_ctx *client, const struct http_request_ctx *rq,
			  struct http_response_ctx *rsp)
{
	if (implab_setup_active()) {
		reply(rsp, HTTP_403_FORBIDDEN, "{\"error\":\"setup\"}");
		return true;
	}
	return refused(access_of(client, rq), rsp);
}

static int hex_value(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* The value of @p name in a query or form text ("a=1&b=2", "?" first allowed), %XX decoded; "" if none. */
static void param(const uint8_t *data, size_t len, const char *name, char *out, size_t size)
{
	size_t n = strlen(name);
	size_t i = len > 0 && data[0] == '?' ? 1 : 0;

	out[0] = '\0';
	while (i < len) {
		size_t end = i;

		while (end < len && data[end] != '&') {
			end++;
		}
		if (end - i > n && memcmp(&data[i], name, n) == 0 && data[i + n] == '=') {
			size_t o = 0;

			for (size_t k = i + n + 1; k < end && o + 1 < size; k++) {
				if (data[k] == '%' && k + 2 < end && hex_value(data[k + 1]) >= 0 && hex_value(data[k + 2]) >= 0) {
					out[o++] = (char)(hex_value(data[k + 1]) * 16 + hex_value(data[k + 2]));
					k += 2;
				} else {
					out[o++] = data[k] == '+' ? ' ' : (char)data[k];
				}
			}
			out[o] = '\0';
			return;
		}
		i = end + 1;
	}
}

static int session_handler(struct http_client_ctx *client, enum http_transaction_status status,
			   const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static char text[96];

	ARG_UNUSED(user_data);
	if (status == HTTP_SERVER_REQUEST_DATA_FINAL) {
		if (implab_setup_active()) {
			snprintf(text, sizeof(text), "{\"access\":\"setup\",\"setup_s\":%u,\"firmware\":\"%s\"}",
				 implab_setup_left_s(k_uptime_get()), implab_web_firmware());
			reply(rsp, HTTP_200_OK, text);
			return 0;
		}
		enum implab_web_access a = access_of(client, rq);
		const char *access = !implab_pin_is_set()         ? "open"
				     : a == IMPLAB_WEB_ALLOWED  ? "ok"
				     : a == IMPLAB_WEB_BUSY     ? "busy"
								: "login";

		/* The firmware version only for whoever may use the page (it tells which flaws it may have). */
		if (a == IMPLAB_WEB_ALLOWED) {
			snprintf(text, sizeof(text), "{\"access\":\"%s\",\"firmware\":\"%s\"}", access,
				 implab_web_firmware());
		} else {
			snprintf(text, sizeof(text), "{\"access\":\"%s\"}", access);
		}
		reply(rsp, HTTP_200_OK, text);
	}
	return 0;
}

static int login_handler(struct http_client_ctx *client, enum http_transaction_status status,
			 const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static char body[BODY_MAX + 1];
	static size_t body_len;
	char pin[BODY_MAX];
	char ip[IMPLAB_WEB_IP_TEXT];
	char token[IMPLAB_WEB_TOKEN_TEXT];
	static char wait[40];

	ARG_UNUSED(user_data);
	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		memset(body, 0, sizeof(body));
		body_len = 0;
		return 0;
	}
	if (body_len + rq->data_len <= BODY_MAX) {
		memcpy(&body[body_len], rq->data, rq->data_len);
		body_len += rq->data_len;
	} else {
		body_len = BODY_MAX + 1; /* too long: not a PIN */
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	param((const uint8_t *)body, MIN(body_len, (size_t)BODY_MAX), "pin", pin, sizeof(pin));
	client_ip(client, ip);
	int ret = body_len > BODY_MAX ? -EACCES : implab_web_login(pin, ip, token);

	memset(pin, 0, sizeof(pin));
	memset(body, 0, sizeof(body));
	body_len = 0;
	switch (ret) {
	case 0:
		snprintf(cookie, sizeof(cookie), COOKIE_NAME "=%s; Path=/; Secure; HttpOnly; SameSite=Strict", token);
		memset(token, 0, sizeof(token));
		rsp->headers = set_cookie;
		rsp->header_count = ARRAY_SIZE(set_cookie);
		reply(rsp, HTTP_200_OK, "{\"access\":\"ok\"}");
		break;
	case -ENOENT:
		reply(rsp, HTTP_200_OK, "{\"access\":\"open\"}");
		break;
	case -EBUSY:
		reply(rsp, HTTP_409_CONFLICT, "{\"error\":\"busy\"}");
		break;
	case -EAGAIN:
		snprintf(wait, sizeof(wait), "{\"error\":\"wait\",\"wait_s\":%u}", implab_pin_wait_s());
		reply(rsp, HTTP_429_TOO_MANY_REQUESTS, wait);
		break;
	default:
		reply(rsp, HTTP_401_UNAUTHORIZED, "{\"error\":\"wrong_pin\"}");
		break;
	}
	return 0;
}

static int logout_handler(struct http_client_ctx *client, enum http_transaction_status status,
			  const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static char token[IMPLAB_WEB_TOKEN_TEXT];

	ARG_UNUSED(client);
	ARG_UNUSED(user_data);
	if (rq != NULL && rq->header_count > 0) {
		cookie_token(rq, token); /* the headers come with the first part only */
	}
	if (status == HTTP_SERVER_REQUEST_DATA_FINAL) {
		implab_web_logout(token);
		memset(token, 0, sizeof(token));
		snprintf(cookie, sizeof(cookie), COOKIE_NAME "=; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=0");
		rsp->headers = set_cookie;
		rsp->header_count = ARRAY_SIZE(set_cookie);
		reply(rsp, HTTP_200_OK, "{\"access\":\"login\"}");
	}
	return 0;
}

static int files_handler(struct http_client_ctx *client, enum http_transaction_status status,
			 const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static struct implab_web_list list;
	static bool started;
	char dir[sizeof(list.dir)];

	ARG_UNUSED(user_data);
	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		started = false;
		return 0;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	if (!started) {
		if (files_refused(client, rq, rsp)) {
			return 0;
		}
		param(rq->data, rq->data_len, "dir", dir, sizeof(dir));
		if (!implab_web_dir_valid(dir)) {
			reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
			return 0;
		}
		implab_web_list_begin(&list, dir);
		started = true;
	}
	int n = implab_web_list_next(&list, (char *)chunk, sizeof(chunk));

	if (n == -ENODEV && !list.started) {
		reply(rsp, HTTP_503_SERVICE_UNAVAILABLE, "{\"error\":\"no_card\"}");
		return 0;
	}
	rsp->status = HTTP_200_OK;
	rsp->body = chunk;
	rsp->body_len = n > 0 ? (size_t)n : 0;
	rsp->final_chunk = n <= 0 || list.done; /* an error midway ends the list short */
	return 0;
}

static int file_handler(struct http_client_ctx *client, enum http_transaction_status status,
			const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static struct implab_web_file file;
	static bool started;
	static char disposition[48];
	static const struct http_header headers[] = {
		{.name = "Content-Type", .value = "text/plain; charset=utf-8"},
		{.name = "Content-Disposition", .value = disposition},
	};
	char path[IMPLAB_WEB_PATH_MAX];

	ARG_UNUSED(user_data);
	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		implab_web_file_end(&file); /* closed also when the client went away midway */
		started = false;
		return 0;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	if (!started) {
		if (files_refused(client, rq, rsp)) {
			return 0;
		}
		param(rq->data, rq->data_len, "path", path, sizeof(path));
		int err = implab_web_file_begin(&file, path);

		if (err == -ENODEV) {
			reply(rsp, HTTP_503_SERVICE_UNAVAILABLE, "{\"error\":\"no_card\"}");
			return 0;
		}
		if (err != 0) {
			reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
			return 0;
		}
		const char *name = strrchr(file.path, '/');

		snprintf(disposition, sizeof(disposition), "attachment; filename=\"%s\"", name != NULL ? name + 1 : file.path);
		rsp->headers = headers;
		rsp->header_count = ARRAY_SIZE(headers);
		implab_event(IMPLAB_EVENT_WEB_DOWNLOAD, "file=%s", file.path);
		started = true;
	}
	int n = implab_web_file_next(&file, chunk, sizeof(chunk));

	if (n < 0) {
		LOG_WRN("download of %s stopped (%d)", file.path, n);
	}
	if (n <= 0) {
		implab_web_file_end(&file); /* the end, or an error: closed at once */
	}
	rsp->status = HTTP_200_OK;
	rsp->body = chunk;
	rsp->body_len = n > 0 ? (size_t)n : 0;
	rsp->final_chunk = n <= 0;
	return 0;
}

/* ---- settings ---- */

/* The form of a request that changes a setting, collected over the parts of the request. */
static struct {
	bool started;
	bool header; /* "X-Implab: 1" */
	enum implab_web_access access;
	size_t len; /* FORM_MAX + 1: too long */
	char text[FORM_MAX + 1];
} form;

static void form_clear(void)
{
	memset(&form, 0, sizeof(form)); /* passwords and the PIN */
}

static bool write_header(const struct http_request_ctx *rq)
{
	for (size_t i = 0; i < rq->header_count; i++) {
		if (strcasecmp(rq->headers[i].name, WRITE_HEADER) == 0 && rq->headers[i].value != NULL &&
		    strcmp(rq->headers[i].value, "1") == 0) {
			return true;
		}
	}
	return false;
}

/*
 * Collect the form; the headers come with the first part only. @return true when the whole form is here and the
 * request may change a setting; false while more is to come, or when it was refused (the reply is set, the form
 * cleared).
 */
static bool form_ready(struct http_client_ctx *client, enum http_transaction_status status,
		       const struct http_request_ctx *rq, struct http_response_ctx *rsp)
{
	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		form_clear();
		return false;
	}
	if (!form.started) {
		form.started = true;
		form.header = write_header(rq);
		form.access = settings_access(client, rq);
	}
	if (form.len + rq->data_len <= FORM_MAX) {
		memcpy(&form.text[form.len], rq->data, rq->data_len);
		form.len += rq->data_len;
	} else {
		form.len = FORM_MAX + 1;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return false;
	}
	if (!form.header) {
		reply(rsp, HTTP_403_FORBIDDEN, "{\"error\":\"header\"}");
	} else if (refused(form.access, rsp)) {
		/* the reply is set */
	} else if (form.len > FORM_MAX) {
		reply(rsp, HTTP_400_BAD_REQUEST, "{\"error\":\"invalid\"}");
	} else {
		return true;
	}
	form_clear();
	return false;
}

/* A field of the form into @p out; false if it does not fit (@p size includes room to tell: max + 2). */
static bool field(const char *name, char *out, size_t size)
{
	param((const uint8_t *)form.text, form.len, name, out, size);
	return strlen(out) + 1 < size;
}

/* The answer to a save: 0 saved, -EINVAL not valid, else not saved (flash). The form is cleared. */
static void saved(struct http_response_ctx *rsp, int err)
{
	form_clear();
	if (err == 0) {
		reply(rsp, HTTP_200_OK, "{\"saved\":true}");
	} else if (err == -EINVAL) {
		reply(rsp, HTTP_400_BAD_REQUEST, "{\"error\":\"invalid\"}");
	} else {
		reply(rsp, HTTP_500_INTERNAL_SERVER_ERROR, "{\"error\":\"not_saved\"}");
	}
}

/* @p in as a JSON string with its quotes, appended at @p *len of @p out (cut short if it does not fit). */
static void json_text(char *out, size_t size, size_t *len, const char *in)
{
	static const char hex[] = "0123456789abcdef";

	for (const char *s = "\""; *len + 1 < size && *s != '\0'; s++) {
		out[(*len)++] = *s;
	}
	for (; *in != '\0' && *len + 7 < size; in++) {
		unsigned char c = (unsigned char)*in;

		if (c == '"' || c == '\\') {
			out[(*len)++] = '\\';
			out[(*len)++] = (char)c;
		} else if (c < 0x20) {
			*len += (size_t)snprintf(&out[*len], size - *len, "\\u00%c%c", hex[c >> 4], hex[c & 0xf]);
		} else {
			out[(*len)++] = (char)c;
		}
	}
	if (*len + 1 < size) {
		out[(*len)++] = '"';
	}
	out[*len] = '\0';
}

static void json_add(char *out, size_t size, size_t *len, const char *text)
{
	*len += (size_t)snprintf(&out[*len], size - *len, "%s", text);
	*len = MIN(*len, size - 1);
}

/* A field not valid: nothing saved, 400 with its name. */
static void not_valid(struct http_response_ctx *rsp, const char *name)
{
	static char text[48];

	form_clear();
	snprintf(text, sizeof(text), "{\"error\":\"invalid\",\"field\":\"%s\"}", name);
	reply(rsp, HTTP_400_BAD_REQUEST, text);
}

/* "" or "yes" into @p yes; false for anything else. */
static bool yes_field(const char *name, bool *yes)
{
	char v[8];

	field(name, v, sizeof(v));
	*yes = strcmp(v, "yes") == 0;
	return *yes || v[0] == '\0';
}

/* "utc": empty (@p utc -1: no change), or the seconds since 1970 UTC within the clock's years. */
static bool utc_field(int64_t *utc)
{
	char v[UTC_MAX + 2];
	struct implab_datetime dt;
	int64_t seconds = 0;

	*utc = -1;
	if (!field("utc", v, sizeof(v))) {
		return false;
	}
	if (v[0] == '\0') {
		return true;
	}
	for (const char *c = v; *c != '\0'; c++) {
		if (*c < '0' || *c > '9') {
			return false;
		}
		seconds = seconds * 10 + (*c - '0');
	}
	implab_datetime_from_seconds(seconds, &dt);
	if (!implab_datetime_is_valid(&dt)) {
		return false;
	}
	*utc = seconds;
	return true;
}

/* "time": empty (@p typed false), or the local time "YYYY-MM-DDTHH:MM:SS" of the nexus, a valid date. */
static bool time_field(struct implab_datetime *dt, bool *typed)
{
	char v[TIME_LEN + 2];

	*typed = false;
	if (!field("time", v, sizeof(v))) {
		return false;
	}
	if (v[0] == '\0') {
		return true;
	}
	*typed = strlen(v) == TIME_LEN && implab_datetime_parse(v, TIME_LEN, dt);
	return *typed;
}

/* "utc_offset_min": empty (the one set stays), or minutes from UTC in the clock's range and steps of 15. */
static bool offset_field(int *offset_min)
{
	char v[OFFSET_MAX + 2];
	char *end;

	if (!field("utc_offset_min", v, sizeof(v))) {
		return false;
	}
	if (v[0] == '\0') {
		return true;
	}
	long n = strtol(v, &end, 10);

	if (*end != '\0' || !implab_clock_offset_is_valid((int)n)) {
		return false;
	}
	*offset_min = (int)n;
	return true;
}

static const char *const dst_names[] = {
	[IMPLAB_DST_NONE] = "none",
	[IMPLAB_DST_EU] = "eu",
	[IMPLAB_DST_US] = "us",
};

/* "dst": empty (the one set stays), or none, eu, us. */
static bool dst_field(enum implab_dst *dst)
{
	char v[8];

	field("dst", v, sizeof(v));
	if (v[0] == '\0') {
		return true;
	}
	for (size_t i = 0; i < ARRAY_SIZE(dst_names); i++) {
		if (strcmp(v, dst_names[i]) == 0) {
			*dst = (enum implab_dst)i;
			return true;
		}
	}
	return false;
}

/* The buffers of save_settings(): the passwords and the PIN, cleared after every request. */
static struct {
	char ssid[IMPLAB_WIFI_SSID_MAX + 2];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 2];
	char ap_pw[IMPLAB_WIFI_PASSWORD_MAX + 2];
	char pin[IMPLAB_PIN_MAX + 2];
} in;

/*
 * POST /local/v1/settings: the whole form of the page, saved at once, so a change that ends the connection or the
 * session (the Wi-Fi mode, the network, the PIN) never stops the rest:
 *
 *   mode=off|client|ap   required
 *   ssid=...&password=   a new network to join (no password: an open network); empty: the saved one stays
 *   forget=yes           forget the network to join
 *   ap_password=...      a new password of the own network (8 to 63 characters); empty: the one set stays
 *   pin=1234             a new PIN (4 to 8 digits); the session ends
 *   pin_remove=yes       remove the PIN
 *   utc=1765206000       the clock from the browser (seconds since 1970 UTC); empty: the clock as it is
 *   time=2026-12-08T16:05:00   or the local time typed by the user, in the time zone saved with it
 *   utc_offset_min=60    the time zone: minutes from UTC (steps of 15); empty: the one set stays
 *   dst=none|eu|us       its daylight saving rule; empty: the one set stays
 *   name=Lab             the nexus's name (as on the screen: implab_node_name_is_valid); empty: the one set stays
 *
 * Every field is checked first: one not valid and nothing is saved (400 {"error":"invalid","field":"..."}). Then
 * saved in this order with the functions of the screen (the same events): the time zone, the time (event time_set
 * by=web), the name, the network, the own network's password, the PIN, the mode; Wi-Fi starts again once, after the answer,
 * and only if what it uses changed.
 */
static int save_settings(struct http_client_ctx *client, enum http_transaction_status status,
			 const struct http_request_ctx *rq, struct http_response_ctx *rsp)
{
	char mode_text[8];
	char network[IMPLAB_WIFI_SSID_MAX + 1];
	enum implab_wifi_mode mode;
	bool forget = false;
	bool pin_remove = false;
	struct implab_datetime typed;
	bool time_typed = false;
	int64_t utc = -1;
	int offset_min;
	enum implab_dst dst;
	char name[IMPLAB_NODE_NAME_MAX + 2] = "";

	if (!form_ready(client, status, rq, rsp)) {
		memset(&in, 0, sizeof(in));
		return 0;
	}
	field("mode", mode_text, sizeof(mode_text));
	if (strcmp(mode_text, "off") == 0) {
		mode = IMPLAB_WIFI_MODE_OFF;
	} else if (strcmp(mode_text, "client") == 0) {
		mode = IMPLAB_WIFI_MODE_CLIENT;
	} else if (strcmp(mode_text, "ap") == 0 && IS_ENABLED(CONFIG_IMPLAB_WIFI_AP)) {
		mode = IMPLAB_WIFI_MODE_AP;
	} else {
		not_valid(rsp, "mode");
		return 0;
	}
	bool ok = field("ssid", in.ssid, sizeof(in.ssid)) && field("password", in.pw, sizeof(in.pw));
	const char *bad = NULL;

	implab_clock_zone(&offset_min, &dst);
	if (!utc_field(&utc)) {
		bad = "utc";
	} else if (!time_field(&typed, &time_typed) || (time_typed && utc >= 0)) {
		bad = "time"; /* the browser's clock or a time typed, not both */
	} else if (!offset_field(&offset_min)) {
		bad = "utc_offset_min";
	} else if (!dst_field(&dst)) {
		bad = "dst";
	} else if (!field("name", name, sizeof(name)) || (name[0] != '\0' && !implab_node_name_is_valid(name))) {
		bad = "name";
	} else if (!ok || (in.ssid[0] == '\0' && in.pw[0] != '\0') ||
	    !implab_config_wifi_password_is_valid(in.pw, in.pw[0] == '\0')) {
		bad = in.ssid[0] == '\0' || strlen(in.ssid) > IMPLAB_WIFI_SSID_MAX ? "ssid" : "password";
	} else if (!yes_field("forget", &forget) || (forget && in.ssid[0] != '\0')) {
		bad = "forget";
	} else if (!field("ap_password", in.ap_pw, sizeof(in.ap_pw)) ||
		   (in.ap_pw[0] != '\0' &&
		    (!IS_ENABLED(CONFIG_IMPLAB_WIFI_AP) || !implab_config_wifi_password_is_valid(in.ap_pw, false)))) {
		bad = "ap_password";
	} else if (!field("pin", in.pin, sizeof(in.pin)) || (in.pin[0] != '\0' && !implab_pin_is_valid(in.pin))) {
		bad = "pin";
	} else if (!yes_field("pin_remove", &pin_remove) || (pin_remove && in.pin[0] != '\0')) {
		bad = "pin_remove";
	}
	/* The mode needs what it uses: the own network its password (only a screen could show a random one). */
	bool has_network = in.ssid[0] != '\0' || (!forget && implab_config_wifi_network(network, sizeof(network), NULL));
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];
	bool has_ap_password = in.ap_pw[0] != '\0' || implab_config_ap_password(pw, sizeof(pw));

	memset(pw, 0, sizeof(pw));
	if (bad == NULL && mode == IMPLAB_WIFI_MODE_CLIENT && !has_network) {
		bad = "ssid";
	} else if (bad == NULL && mode == IMPLAB_WIFI_MODE_AP && !has_ap_password) {
		bad = "ap_password";
	}
	if (bad != NULL) {
		memset(&in, 0, sizeof(in));
		not_valid(rsp, bad);
		return 0;
	}

	/* Valid: saved. A flash error stops it (500): what was saved before stays. */
	bool network_changed = in.ssid[0] != '\0' || forget;
	bool ap_changed = in.ap_pw[0] != '\0';
	bool mode_changed = mode != implab_config_wifi_mode();
	/* The zone first: a time typed is the local time in the zone saved with it. */
	int err = implab_config_set_zone(offset_min, dst);

	if (err == 0 && (utc >= 0 || time_typed)) {
		err = utc >= 0 ? implab_clock_set_utc(utc, IMPLAB_CLOCK_USER) : implab_clock_set(&typed);
		if (err == 0) {
			char ip[IMPLAB_WEB_IP_TEXT];

			client_ip(client, ip);
			/* As on the screen (by=user): with the uptime, readings with flag U can be placed later. */
			implab_event(IMPLAB_EVENT_TIME_SET, "by=web ip=%s uptime=%u", ip,
				     (unsigned int)(k_uptime_get() / 1000));
		}
	}
	if (err == 0 && name[0] != '\0') {
		err = implab_config_set_name(name); /* unchanged: nothing written */
	}
	if (err == 0 && in.ssid[0] != '\0') {
		/* Typed by hand, so its kind is not known: with a password WPA2 (mixed WPA2/WPA3 networks too). */
		err = implab_config_set_wifi_network(
			in.ssid, in.pw[0] == '\0' ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK, in.pw);
	} else if (err == 0 && forget) {
		err = implab_config_forget_wifi_network();
	}
	if (err == 0 && ap_changed) {
		err = implab_config_set_ap_password(in.ap_pw);
	}
	if (err == 0 && in.pin[0] != '\0') {
		err = implab_pin_set(in.pin); /* the session ends: the page logs in again with the new PIN */
	} else if (err == 0 && pin_remove) {
		err = implab_pin_remove();
	}
	if (err == 0 && mode_changed) {
		err = implab_config_set_wifi_mode(mode);
	}
	bool login = err == 0 && in.pin[0] != '\0' && !implab_setup_active();

	memset(&in, 0, sizeof(in));
	if (mode_changed || (network_changed && mode == IMPLAB_WIFI_MODE_CLIENT) ||
	    (ap_changed && mode == IMPLAB_WIFI_MODE_AP)) {
		implab_wifi_apply(); /* in the Wi-Fi thread: the answer goes out first */
	}
	if (err != 0) {
		saved(rsp, err);
		return 0;
	}
	form_clear();
	reply(rsp, HTTP_200_OK, login ? "{\"saved\":true,\"login\":true}" : "{\"saved\":true,\"login\":false}");
	return 0;
}

static int settings_handler(struct http_client_ctx *client, enum http_transaction_status status,
			    const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static char text[208 + 6 * IMPLAB_WIFI_SSID_MAX + IMPLAB_CONFIG_DEVICE_NAME_MAX + IMPLAB_DATETIME_TEXT_MAX +
			 IMPLAB_NODE_NAME_MAX];
	char nexus[IMPLAB_NODE_NAME_MAX + 1];
	char now[IMPLAB_DATETIME_TEXT_MAX + 1];
	struct implab_datetime dt;
	int offset_min;
	enum implab_dst dst;
	char ssid[IMPLAB_WIFI_SSID_MAX + 1];
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];
	size_t len = 0;

	ARG_UNUSED(user_data);
	if (client->method == HTTP_POST) {
		return save_settings(client, status, rq, rsp);
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL || refused(settings_access(client, rq), rsp)) {
		return 0;
	}
	enum implab_wifi_mode mode = implab_config_wifi_mode();

	json_add(text, sizeof(text), &len,
		 mode == IMPLAB_WIFI_MODE_CLIENT ? "{\"wifi\":\"client\""
		 : mode == IMPLAB_WIFI_MODE_AP   ? "{\"wifi\":\"ap\""
						 : "{\"wifi\":\"off\"");
	json_add(text, sizeof(text), &len, ",\"network\":");
	if (implab_config_wifi_network(ssid, sizeof(ssid), NULL)) {
		json_text(text, sizeof(text), &len, ssid);
	} else {
		json_add(text, sizeof(text), &len, "null");
	}
	json_add(text, sizeof(text), &len, ",\"ap\":");
	json_add(text, sizeof(text), &len, IS_ENABLED(CONFIG_IMPLAB_WIFI_AP) ? "true" : "false");
	implab_config_device_name(name, sizeof(name));
	json_add(text, sizeof(text), &len, ",\"ap_name\":");
	json_text(text, sizeof(text), &len, name);
	/* Only whether it is set: the password itself never leaves the nexus. */
	bool ap_password = IS_ENABLED(CONFIG_IMPLAB_WIFI_AP) && implab_config_ap_password(pw, sizeof(pw));

	memset(pw, 0, sizeof(pw));
	json_add(text, sizeof(text), &len, ap_password ? ",\"ap_password\":true" : ",\"ap_password\":false");
	json_add(text, sizeof(text), &len, implab_pin_is_set() ? ",\"pin\":true" : ",\"pin\":false");
	/* Without a screen the page is the only way in: it warns harder before Wi-Fi goes off. */
	json_add(text, sizeof(text), &len, IS_ENABLED(CONFIG_IMPLAB_UI) ? ",\"screen\":true" : ",\"screen\":false");
	/* The local time with its offset, as in the files; null while the clock is not set. */
	json_add(text, sizeof(text), &len, ",\"time\":");
	if (implab_clock_source() != IMPLAB_CLOCK_UNSET && implab_clock_get(&dt) == 0 &&
	    implab_datetime_format(&dt, now, sizeof(now)) > 0) {
		json_text(text, sizeof(text), &len, now);
	} else {
		json_add(text, sizeof(text), &len, "null");
	}
	implab_clock_zone(&offset_min, &dst);
	snprintf(now, sizeof(now), "%d", offset_min);
	json_add(text, sizeof(text), &len, ",\"utc_offset_min\":");
	json_add(text, sizeof(text), &len, now);
	json_add(text, sizeof(text), &len, ",\"dst\":");
	json_text(text, sizeof(text), &len, dst < ARRAY_SIZE(dst_names) ? dst_names[dst] : "none");
	implab_config_name(nexus, sizeof(nexus));
	json_add(text, sizeof(text), &len, ",\"name\":");
	json_text(text, sizeof(text), &len, nexus);
	json_add(text, sizeof(text), &len, "}");
	reply(rsp, HTTP_200_OK, text);
	return 0;
}

/*
 * GET /local/v1/info: what the screen's Info shows, without hw_id (an id of the board, from its MAC: an open page shows
 * it to anyone in the network). The answer in chunk: one connection at a time, and a file in parts is done by then.
 */
static int info_handler(struct http_client_ctx *client, enum http_transaction_status status,
			const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	char *out = (char *)chunk;
	size_t len = 0;

	ARG_UNUSED(user_data);
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL || files_refused(client, rq, rsp)) {
		return 0;
	}
	json_add(out, sizeof(chunk), &len, "{\"firmware\":");
	json_text(out, sizeof(chunk), &len, implab_web_firmware());
	len += snprintf(&out[len], sizeof(chunk) - len, ",\"uptime_s\":%lld", (long long)(k_uptime_get() / 1000));
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
	static const char *const card[] = {
		[IMPLAB_CARD_NONE] = "none",     [IMPLAB_CARD_ABSENT] = "absent", [IMPLAB_CARD_OK] = "ok",
		[IMPLAB_CARD_NO_FAT] = "no_fat", [IMPLAB_CARD_ERROR] = "error",   [IMPLAB_CARD_NEWER] = "newer",
	};
	static const char *const level[] = {
		[IMPLAB_STORAGE_OK] = "ok", [IMPLAB_STORAGE_WARNING] = "warning", [IMPLAB_STORAGE_CRITICAL] = "critical",
	};
	struct implab_storage_status st;

	implab_storage_status(&st);
	len += snprintf(&out[len], sizeof(chunk) - len, ",\"card\":\"%s\",\"queued\":%u,\"lost\":%u",
			st.card < ARRAY_SIZE(card) ? card[st.card] : "error", st.queued_values, st.lost_values);
	if (st.card == IMPLAB_CARD_OK) {
		len += snprintf(&out[len], sizeof(chunk) - len,
				",\"card_mb\":%u,\"free_kb\":%u,\"data_bytes\":%llu,\"limit_bytes\":%llu,\"level\":\"%s\","
				"\"next_seq\":%u",
				st.card_mb, st.free_kb, (unsigned long long)st.usage.used_bytes,
				(unsigned long long)st.usage.limit_bytes,
				st.usage.level < ARRAY_SIZE(level) ? level[st.usage.level] : "critical", st.next_seq);
	}
#else
	json_add(out, sizeof(chunk), &len, ",\"card\":\"none\"");
#endif
	json_add(out, sizeof(chunk), &len, implab_config_format_newer() ? ",\"settings_newer\":true}"
									 : ",\"settings_newer\":false}");
	reply(rsp, HTTP_200_OK, out);
	return 0;
}

#if defined(CONFIG_IMPLAB_SECLOG)
/* Entries of the security log in one answer (the screen shows 10, but this answer has to fit in chunk). */
#define SECLOG_PAGE 5
#endif

/*
 * GET /local/v1/seclog[?before=N]: {"first":F,"next":N,"newer":false,"entries":[{"seq":..,"time":..,"uncertain":..,
 * "event":..,"code":..,"detail":..}, ...]}, the newest first, SECLOG_PAGE of them below N (default: the newest).
 * The entries are those of the screen's Logs -> Security: audit events and security codes, never a secret.
 */
static int seclog_handler(struct http_client_ctx *client, enum http_transaction_status status,
			  const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL || files_refused(client, rq, rsp)) {
		return 0;
	}
#if defined(CONFIG_IMPLAB_SECLOG)
	char *out = (char *)chunk;
	char before[12];
	char when[IMPLAB_DATETIME_TEXT_MAX + 1];
	char code[8];
	struct implab_seclog_entry e;
	uint32_t next = implab_seclog_next_seq();
	uint32_t first = next > CONFIG_IMPLAB_SECLOG_ENTRIES ? next - CONFIG_IMPLAB_SECLOG_ENTRIES : 1;
	uint32_t from = next;
	size_t len = 0;
	int shown = 0;

	param(rq->data, rq->data_len, "before", before, sizeof(before));
	if (before[0] != '\0') {
		char *end;
		unsigned long n = strtoul(before, &end, 10);

		if (*end != '\0' || n == 0) {
			reply(rsp, HTTP_400_BAD_REQUEST, "{\"error\":\"invalid\",\"field\":\"before\"}");
			return 0;
		}
		from = MIN((uint32_t)MIN(n, UINT32_MAX), next);
	}
	len += snprintf(out, sizeof(chunk), "{\"first\":%u,\"next\":%u,\"newer\":%s,\"entries\":[", first, next,
			implab_seclog_format_newer() ? "true" : "false");
	for (uint32_t seq = from - 1; seq >= first && seq > 0 && shown < SECLOG_PAGE; seq--) {
		if (implab_seclog_get(seq, &e) != 0) {
			continue; /* never written, or removed (e.g. the flash erased) */
		}
		if (implab_datetime_format(&e.ev.time, when, sizeof(when)) < 0) {
			when[0] = '\0';
		}
		snprintf(code, sizeof(code), IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(e.ev.result));
		len += snprintf(&out[len], sizeof(chunk) - len, "%s{\"seq\":%u,\"time\":\"%s\",\"uncertain\":%s,\"event\":\"%s\","
				"\"code\":\"%s\",\"detail\":", shown > 0 ? "," : "", (unsigned int)e.seq, when,
				e.ev.time_uncertain ? "true" : "false", implab_event_name(e.ev.code), code);
		len = MIN(len, sizeof(chunk) - 1);
		json_text(out, sizeof(chunk), &len, e.ev.detail); /* letters, digits and a few signs only */
		json_add(out, sizeof(chunk), &len, "}");
		shown++;
	}
	json_add(out, sizeof(chunk), &len, "]}");
	reply(rsp, HTTP_200_OK, out);
#else
	reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
#endif
	return 0;
}

/* GET /local/v1/recent/events and /recent/log: the latest in RAM, newest first (whole files: the card's list). */
static int recent_handler(struct http_client_ctx *client, enum http_transaction_status status,
			  const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL || files_refused(client, rq, rsp)) {
		return 0;
	}
	if (user_data == (void *)1) { /* /recent/log */
		implab_log_recent((char *)chunk, sizeof(chunk));
	} else {
		implab_events_recent((char *)chunk, sizeof(chunk));
	}
	reply(rsp, HTTP_200_OK, (const char *)chunk);
	return 0;
}

#if defined(CONFIG_IMPLAB_NODES)
/* ---- nodes: the answers built in chunk, at *len (cut short, never past its end) ---- */

static void out_add(size_t *len, const char *text)
{
	json_add((char *)chunk, sizeof(chunk), len, text);
}

static void out_text(size_t *len, const char *text)
{
	json_text((char *)chunk, sizeof(chunk), len, text);
}

static void out_fmt(size_t *len, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	*len += (size_t)vsnprintf((char *)&chunk[*len], sizeof(chunk) - *len, fmt, ap);
	va_end(ap);
	*len = MIN(*len, sizeof(chunk) - 1);
}

/* A moment as the nexus's uptime: {"time":"2026-12-08T16:05:12+01:00","ago_s":5}; time null while the clock is unset. */
static void out_moment(size_t *len, int64_t uptime_ms)
{
	struct implab_datetime dt;
	char when[IMPLAB_DATETIME_TEXT_MAX + 1];

	out_add(len, "{\"time\":");
	if (implab_clock_at_uptime(uptime_ms, &dt, NULL) && implab_datetime_format(&dt, when, sizeof(when)) > 0) {
		out_text(len, when);
	} else {
		out_add(len, "null");
	}
	out_fmt(len, ",\"ago_s\":%lld}", (long long)MAX((k_uptime_get() - uptime_ms) / 1000, 0LL));
}

/* An error code with its text: {"code":"E1201","text":"read error"}, the rest of the object left open. */
static void out_code(size_t *len, int32_t code)
{
	out_fmt(len, "{\"code\":\"" IMPLAB_CODE_FMT "\",\"text\":", IMPLAB_CODE_ARG(code));
	out_text(len, implab_error_text(code));
}

/* The node's report interval: ,"interval_s":10, or null while it is not known yet. */
static void out_interval(size_t *len, uint16_t id)
{
	uint16_t interval = implab_nodes_interval(id);

	if (interval != 0) {
		out_fmt(len, ",\"interval_s\":%u", interval);
	} else {
		out_add(len, ",\"interval_s\":null");
	}
}

static const char *kind_name(uint8_t kind)
{
	return kind == IMPLAB_WARNING_ABOVE ? "above" : "below";
}

/*
 * One quantity of a node, the object left open: its name in the list, its readable and short names and its unit as
 * the screen shows them (include/implab/value.h), and the latest value as text (null: "--" on the screen).
 */
static void out_quantity(size_t *len, const struct implab_node_quantity *q, const struct implab_node_last *last,
			 bool have)
{
	char text[IMPLAB_RECORD_NAME_MAX + 1];
	const char *unit = implab_quantity_unit(q->name);

	out_add(len, "{\"quantity\":");
	out_text(len, q->name);
	implab_quantity_name(q->name, text, sizeof(text));
	out_add(len, ",\"name\":");
	out_text(len, text);
	implab_quantity_short(q->name, text, sizeof(text));
	out_add(len, ",\"short\":");
	out_text(len, text);
	out_add(len, ",\"unit\":");
	out_text(len, unit[0] == ' ' ? &unit[1] : unit);
	out_add(len, ",\"value\":");
	for (uint8_t r = 0; have && r < last->readings.count; r++) {
		const struct implab_imptalk_value *v = &last->readings.values[r];

		if (v->sensor == q->sensor && v->quantity == q->quantity) {
			char value[24];

			implab_quantity_format(q->name, v->value, q->decimals, value, sizeof(value));
			out_text(len, value);
			return;
		}
	}
	out_add(len, "null");
}

/*
 * A node's tile (ui/screens/home.c): its name, offline (switched off on purpose), active (not silent), its last
 * message, the contact without a break (s, while active), its error, its active threshold warnings and its first two
 * quantities. @return -ENOENT if the node is not known (any more).
 */
static int out_tile(size_t *len, uint16_t id)
{
	struct implab_node node;
	struct implab_node_last last = {0};
	struct implab_node_warnings cfg = {0};
	struct implab_node_error err = {0};
	struct implab_node_warning_active act[2 * IMPLAB_IMPTALK_MAX_VALUES];

	if (implab_nodes_get(id, &node) != 0) {
		return -ENOENT;
	}
	memset(node.key, 0, sizeof(node.key)); /* not needed here */
	bool have = implab_nodes_ble_last(id, &last) == 0;
	bool active = have && implab_nodes_ble_is_active(id);
	size_t warnings = implab_nodes_warnings_active(id, act, ARRAY_SIZE(act));

	implab_nodes_warnings_get(id, &cfg);
	implab_nodes_error_get(id, &err);
	out_fmt(len, "{\"id\":%u,\"name\":", id);
	out_text(len, node.name);
	out_fmt(len, ",\"offline\":%s,\"active\":%s", cfg.offline ? "true" : "false", active ? "true" : "false");
	out_interval(len, id);
	out_add(len, ",\"last\":");
	if (have) {
		out_moment(len, last.uptime_ms);
	} else {
		out_add(len, "null");
	}
	if (active) {
		out_fmt(len, ",\"contact_s\":%lld", (long long)((k_uptime_get() - last.contact_since_ms) / 1000));
	} else {
		out_add(len, ",\"contact_s\":null");
	}
	out_add(len, ",\"error\":");
	if (err.code != 0) {
		out_code(len, err.code);
		out_add(len, "}");
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"warnings\":[");
	for (size_t i = 0; i < warnings; i++) {
		char name[8] = "";

		if (act[i].quantity < node.count) {
			implab_quantity_short(node.quantities[act[i].quantity].name, name, sizeof(name));
		}
		out_fmt(len, "%s{\"quantity\":%u,\"short\":", i > 0 ? "," : "", act[i].quantity);
		out_text(len, name);
		out_fmt(len, ",\"kind\":\"%s\"}", kind_name(act[i].kind));
	}
	out_add(len, "],\"quantities\":[");
	for (uint8_t q = 0; q < MIN(node.count, 2); q++) {
		out_add(len, q > 0 ? "," : "");
		out_quantity(len, &node.quantities[q], &last, have);
		out_add(len, "}");
	}
	out_add(len, "]}");
	return 0;
}
#endif

/*
 * GET /local/v1/nodes: [tile, ...], every known node in the screen order (implab_nodes_list()), one node per part of
 * the answer, so chunk is enough for any number of nodes.
 */
static int nodes_handler(struct http_client_ctx *client, enum http_transaction_status status,
			 const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
#if defined(CONFIG_IMPLAB_NODES)
	static uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	static size_t count;
	static size_t next;
	static size_t sent;
	static bool started;
	size_t len = 0;

	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		started = false;
		return 0;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	if (!started) {
		if (files_refused(client, rq, rsp)) {
			return 0;
		}
		count = implab_nodes_list(ids, ARRAY_SIZE(ids));
		next = 0;
		sent = 0;
		started = true;
		out_add(&len, "[");
	}
	while (next < count) {
		size_t at = len;

		out_add(&len, sent > 0 ? "," : "");
		if (out_tile(&len, ids[next++]) == 0) {
			sent++;
			break;
		}
		len = at; /* removed meanwhile */
	}
	if (next >= count) {
		out_add(&len, "]");
	}
	rsp->status = HTTP_200_OK;
	rsp->body = chunk;
	rsp->body_len = len;
	rsp->final_chunk = next >= count;
#else
	if (status == HTTP_SERVER_REQUEST_DATA_FINAL && !files_refused(client, rq, rsp)) {
		reply(rsp, HTTP_200_OK, "[]");
	}
#endif
	return 0;
}

#if defined(CONFIG_IMPLAB_NODES)
/* The node of GET /local/v1/node, read once when the answer starts (without its key), so its parts fit together. */
static struct implab_node shown;

/* A node_id as text ("1" to "65535"). */
static bool node_id_parse(const char *text, uint16_t *id)
{
	char *end;
	unsigned long n = strtoul(text, &end, 10);

	if (text[0] < '0' || text[0] > '9' || *end != '\0' || n == 0 || n > UINT16_MAX) {
		return false;
	}
	*id = (uint16_t)n;
	return true;
}

/* A node_uuid as JSON text: "41e0e09e-1c2d-4e5f-8a9b-0c1d2e3f4a5b". */
static void out_uuid(size_t *len, const uint8_t *u)
{
	out_fmt(len, "\"%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x\"", u[0], u[1], u[2], u[3], u[4],
		u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}

/* Part 0: what the node told about itself (Node info: Type, Firmware, the identifiers). */
static void node_about(size_t *len)
{
	struct implab_imptalk_node_info info;

	out_fmt(len, "{\"id\":%u,\"name\":", shown.id);
	out_text(len, shown.name);
	out_add(len, ",\"uuid\":");
	out_uuid(len, shown.uuid);
	/* Its place in the screen order (Home, Settings -> Nodes), from 1, of all nodes. */
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t count = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t place = 0;

	for (size_t i = 0; i < count; i++) {
		if (ids[i] == shown.id) {
			place = i + 1;
		}
	}
	out_fmt(len, ",\"place\":%u,\"of\":%u,\"info\":", (unsigned int)place, (unsigned int)count);
	if (implab_nodes_info_get(shown.id, &info) != 0) {
		out_add(len, "null"); /* the node tells it after its next start */
		return;
	}
	out_add(len, "{\"type\":");
	out_text(len, info.type);
	out_add(len, ",\"description\":");
	out_text(len, info.description);
	out_fmt(len, ",\"firmware\":\"%u.%u.%u\",\"build\":", info.firmware[0], info.firmware[1], info.firmware[2]);
	out_text(len, info.build);
	out_add(len, ",\"board\":");
	out_text(len, info.board);
	out_add(len, ",\"link\":");
	out_text(len, info.link);
	out_fmt(len, ",\"power\":\"%s\"}", info.power == IMPLAB_IMPTALK_POWER_BATTERY ? "battery" : "mains");
}

/* Part 1: the link (the last data, the messages, the node's link report), its status and the last command. */
static void node_link(size_t *len)
{
	struct implab_node_last last = {0};
	struct implab_node_link_report report;
	struct implab_imptalk_status st;
	struct implab_node_command_result r;
	int64_t at;
	uint8_t code;
	bool have = implab_nodes_ble_last(shown.id, &last) == 0;

	out_fmt(len, ",\"active\":%s,\"last\":", have && implab_nodes_ble_is_active(shown.id) ? "true" : "false");
	if (have) {
		out_moment(len, last.uptime_ms);
		out_fmt(len, ",\"rssi\":%d,\"received\":%u,\"counter\":%u", last.rssi, (unsigned int)last.received,
			(unsigned int)last.readings.counter);
	} else {
		out_add(len, "null,\"rssi\":null,\"received\":0,\"counter\":null");
	}
	if (have && implab_nodes_ble_is_active(shown.id)) {
		out_fmt(len, ",\"contact_s\":%lld", (long long)((k_uptime_get() - last.contact_since_ms) / 1000));
	} else {
		out_add(len, ",\"contact_s\":null");
	}
	out_add(len, ",\"report\":");
	if (implab_nodes_link_report(shown.id, &report) == 0) {
		out_fmt(len, "{\"up\":%d,\"down\":%d,\"sent\":%u,\"unacked\":%u,\"at\":", report.up, report.down, report.sent,
			report.unacked);
		out_moment(len, report.at_ms);
		out_add(len, "}");
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"status\":");
	if (implab_nodes_status_get(shown.id, &st, &at) == 0) {
		out_fmt(len, "{\"firmware\":\"%u.%u.%u\",\"uptime_s\":%u,\"interval_s\":%u,\"power\":\"%s\",\"rssi\":%d,\"at\":",
			st.firmware[0], st.firmware[1], st.firmware[2], (unsigned int)st.uptime_s, st.interval_s,
			st.power == IMPLAB_IMPTALK_POWER_BATTERY ? "battery" : "mains", st.rssi);
		out_moment(len, at);
		out_add(len, "}");
	} else {
		out_add(len, "null"); /* not asked since start */
	}
	out_add(len, ",\"command_waiting\":");
	if (implab_nodes_command_waiting(shown.id, &code)) {
		out_text(len, implab_imptalk_command_name(code));
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"command_result\":");
	if (implab_nodes_command_result(shown.id, &r) == 0) {
		out_add(len, "{\"command\":");
		out_text(len, implab_imptalk_command_name(r.code));
		out_add(len, ",\"result\":");
		out_code(len, r.result);
		out_add(len, "}}");
	} else {
		out_add(len, "null");
	}
}

/* Part 2: the interval, the warning settings, the error now and the last error and warning that ended. */
static void node_state(size_t *len)
{
	struct implab_node_warnings cfg = {0};
	struct implab_node_error e = {0};
	struct implab_node_warning_past past[IMPLAB_NODES_WARNING_HISTORY];
	size_t n_past = implab_nodes_warnings_past(shown.id, past, ARRAY_SIZE(past));

	implab_nodes_warnings_get(shown.id, &cfg);
	implab_nodes_error_get(shown.id, &e);
	out_interval(len, shown.id);
	out_fmt(len, ",\"silent_s\":%u,\"no_data_n\":%u,\"offline\":%s,\"error\":",
		(unsigned int)(implab_nodes_silent_ms(shown.id) / 1000), cfg.no_data_n, cfg.offline ? "true" : "false");
	if (e.code != 0) {
		out_code(len, e.code);
		out_add(len, ",\"since\":");
		out_moment(len, e.since_ms);
		out_add(len, "}");
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"past_error\":");
	if (e.past[0].code != 0) {
		out_code(len, e.past[0].code);
		out_add(len, ",\"since\":");
		out_moment(len, e.past[0].since_ms);
		out_add(len, ",\"end\":");
		out_moment(len, e.past[0].end_ms);
		out_add(len, "}");
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"past_warning\":");
	if (n_past > 0 && past[0].quantity < shown.count) {
		char limit[16];

		implab_value_format(past[0].limit, shown.quantities[past[0].quantity].decimals, limit, sizeof(limit));
		out_fmt(len, "{\"quantity\":%u,\"kind\":\"%s\",\"limit\":\"%s\",\"since\":", past[0].quantity,
			kind_name(past[0].kind), limit);
		out_moment(len, past[0].since_ms);
		out_add(len, ",\"end\":");
		out_moment(len, past[0].end_ms);
		out_add(len, "}");
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"quantities\":[");
}

/*
 * A part per quantity: as in the tile, with its sensor (and the sensor's type), its decimals, its warning rule
 * (limits as text with the decimals; null: not set), whether it has a chart and its active warning.
 */
static void node_quantity(size_t *len, uint8_t q)
{
	const struct implab_node_quantity *nq = &shown.quantities[q];
	struct implab_node_last last = {0};
	struct implab_node_warnings cfg = {0};
	struct implab_node_warning_active act[2 * IMPLAB_IMPTALK_MAX_VALUES];
	size_t warnings = implab_nodes_warnings_active(shown.id, act, ARRAY_SIZE(act));
	char model[IMPLAB_NODES_MODEL_MAX + 1] = "";
	char v[16];

	implab_nodes_warnings_get(shown.id, &cfg);
	implab_nodes_sensor_model(shown.id, nq->sensor, model, sizeof(model));
	out_add(len, q > 0 ? "," : "");
	out_quantity(len, nq, &last, implab_nodes_ble_last(shown.id, &last) == 0);
	out_add(len, ",\"sensor\":");
	out_text(len, nq->sensor_name);
	out_add(len, ",\"model\":");
	out_text(len, model);
	out_fmt(len, ",\"decimals\":%u", nq->decimals);

	const struct implab_warning_rule *r = &cfg.rules[q];

	out_add(len, ",\"above\":");
	if (r->above_on) {
		implab_value_format(r->above, nq->decimals, v, sizeof(v));
		out_text(len, v);
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"below\":");
	if (r->below_on) {
		implab_value_format(r->below, nq->decimals, v, sizeof(v));
		out_text(len, v);
	} else {
		out_add(len, "null");
	}
	implab_value_format(r->hysteresis, nq->decimals, v, sizeof(v));
	out_add(len, ",\"hysteresis\":");
	out_text(len, v);
	out_fmt(len, ",\"delay_s\":%u,\"chart\":%s,\"warning\":", r->delay_s,
		implab_quantity_has_chart(nq->name) ? "true" : "false");
	for (size_t i = 0; i < warnings; i++) {
		if (act[i].quantity == q) {
			out_fmt(len, "{\"kind\":\"%s\",\"since\":", kind_name(act[i].kind));
			out_moment(len, act[i].since_ms);
			out_add(len, "}}");
			return;
		}
	}
	out_add(len, "null}");
}
#endif

/*
 * GET /local/v1/node?id=N: what the node's screen and its Node info show, as one object in parts (the answer would not
 * fit in chunk at once): what the node told about itself, the link, the state, then one part per quantity.
 * 400 for a bad id, 404 for a node that is not known.
 */
static int node_handler(struct http_client_ctx *client, enum http_transaction_status status,
			const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
#if defined(CONFIG_IMPLAB_NODES)
	static unsigned int step;
	static bool started;
	size_t len = 0;

	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		started = false;
		return 0;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	if (!started) {
		char id[8];

		if (files_refused(client, rq, rsp)) {
			return 0;
		}
		uint16_t n;

		param(rq->data, rq->data_len, "id", id, sizeof(id));
		if (!node_id_parse(id, &n)) {
			reply(rsp, HTTP_400_BAD_REQUEST, "{\"error\":\"invalid\",\"field\":\"id\"}");
			return 0;
		}
		if (implab_nodes_get(n, &shown) != 0) {
			reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
			return 0;
		}
		memset(shown.key, 0, sizeof(shown.key)); /* never needed here */
		step = 0;
		started = true;
	}
	switch (step) {
	case 0:
		node_about(&len);
		break;
	case 1:
		node_link(&len);
		break;
	case 2:
		node_state(&len);
		break;
	default:
		if (step - 3 < shown.count) {
			node_quantity(&len, (uint8_t)(step - 3));
		}
		break;
	}
	step++;
	bool done = step >= 3 + (unsigned int)shown.count;

	if (done) {
		out_add(&len, "]}");
	}
	rsp->status = HTTP_200_OK;
	rsp->body = chunk;
	rsp->body_len = len;
	rsp->final_chunk = done;
#else
	if (status == HTTP_SERVER_REQUEST_DATA_FINAL && !files_refused(client, rq, rsp)) {
		reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
	}
#endif
	return 0;
}

#if defined(CONFIG_IMPLAB_NODES)
static const char *const join_states[] = {
	[IMPLAB_JOIN_CLOSED] = "closed", [IMPLAB_JOIN_OPEN] = "open",     [IMPLAB_JOIN_JOINING] = "joining",
	[IMPLAB_JOIN_DONE] = "done",     [IMPLAB_JOIN_FAILED] = "failed",
};

/*
 * The join window, as Settings -> Nodes -> Add node shows it (ui/screens/node_join.c): {"state":..,"left_s":..,
 * "node_id":N|null,"error":{"code","text"}|null,"requests":[{"uuid","type","rssi","known"}]}; the requests only
 * while it is open. The type code comes from the request, which is not signed: a label only.
 */
static void out_join(size_t *len)
{
	struct implab_join_request requests[IMPLAB_NODES_BLE_REQUESTS_MAX];
	uint16_t node_id = 0;
	enum implab_join_state state = implab_nodes_ble_join_state(&node_id);
	size_t n = state == IMPLAB_JOIN_OPEN ? implab_nodes_ble_join_requests(requests, ARRAY_SIZE(requests)) : 0;

	out_fmt(len, "{\"state\":\"%s\",\"left_s\":%u,\"node_id\":",
		(size_t)state < ARRAY_SIZE(join_states) ? join_states[state] : "closed",
		(unsigned int)implab_nodes_ble_join_left_s());
	if (state == IMPLAB_JOIN_DONE) {
		out_fmt(len, "%u", node_id);
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"error\":");
	if (state == IMPLAB_JOIN_FAILED) {
		out_code(len, implab_nodes_ble_join_error()); /* the causes: doc/devices.md, "Join errors" */
		out_add(len, "}");
	} else {
		out_add(len, "null");
	}
	out_add(len, ",\"requests\":[");
	for (size_t i = 0; i < n; i++) {
		out_add(len, i > 0 ? ",{\"uuid\":" : "{\"uuid\":");
		out_uuid(len, requests[i].uuid);
		out_add(len, ",\"type\":");
		out_text(len, requests[i].type);
		out_fmt(len, ",\"rssi\":%d,\"known\":%s}", requests[i].rssi, requests[i].known ? "true" : "false");
	}
	out_add(len, "]}");
}

/* "41e0e09e-1c2d-4e5f-8a9b-0c1d2e3f4a5b" (36 characters, hex in either case) into 16 bytes. */
static bool uuid_parse(const char *text, uint8_t *uuid)
{
	size_t k = 0;

	if (strlen(text) != 36) {
		return false;
	}
	for (size_t i = 0; i < 36;) {
		if (i == 8 || i == 13 || i == 18 || i == 23) {
			if (text[i] != '-') {
				return false;
			}
			i++;
			continue;
		}
		int hi = hex_value(text[i]);
		int lo = hex_value(text[i + 1]);

		if (hi < 0 || lo < 0) {
			return false;
		}
		uuid[k++] = (uint8_t)(hi * 16 + lo);
		i += 2;
	}
	return k == IMPLAB_IMPTALK_UUID_LEN;
}
#endif

/* GET /local/v1/join: the join window (out_join()); 404 without the nodes in the firmware. */
static int join_handler(struct http_client_ctx *client, enum http_transaction_status status,
			const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL || files_refused(client, rq, rsp)) {
		return 0;
	}
#if defined(CONFIG_IMPLAB_NODES)
	size_t len = 0;

	out_join(&len);
	reply(rsp, HTTP_200_OK, (const char *)chunk);
#else
	reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
#endif
	return 0;
}

enum join_action {
	JOIN_OPEN,
	JOIN_CLOSE,
	JOIN_ACCEPT,
};

/*
 * POST /local/v1/join/open, /join/close, /join/accept (uuid=...): the functions of the screen's Add node, so the
 * events are the same (node_joined). A change like a setting: the session and the header X-Implab; refused in the
 * setup mode, which is for the settings only. The answer is the join window as after GET. Accepting: 400 a bad uuid,
 * 404 a node that does not ask (any more), 409 {"error":"not_open"} when the window is not open.
 */
static int join_action_handler(struct http_client_ctx *client, enum http_transaction_status status,
			       const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	if (implab_setup_active()) {
		form_clear();
		reply(rsp, HTTP_403_FORBIDDEN, "{\"error\":\"setup\"}");
		return 0;
	}
#if defined(CONFIG_IMPLAB_NODES)
	size_t len = 0;
	int err = 0;

	switch ((enum join_action)(uintptr_t)user_data) {
	case JOIN_OPEN:
		implab_nodes_ble_join_open();
		break;
	case JOIN_CLOSE:
		implab_nodes_ble_join_close();
		break;
	default: {
		char text[36 + 2];
		uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];

		if (!field("uuid", text, sizeof(text)) || !uuid_parse(text, uuid)) {
			not_valid(rsp, "uuid");
			return 0;
		}
		err = implab_nodes_ble_join_accept(uuid);
		break;
	}
	}
	form_clear();
	if (err == -EBUSY) {
		reply(rsp, HTTP_409_CONFLICT, "{\"error\":\"not_open\"}");
	} else if (err != 0) {
		reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
	} else {
		out_join(&len);
		reply(rsp, HTTP_200_OK, (const char *)chunk);
	}
#else
	ARG_UNUSED(user_data);
	form_clear();
	reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
#endif
	return 0;
}

enum node_action {
	NODE_NAME,
	NODE_FORGET,
	NODE_COMMAND,
	NODE_WARNINGS,
	NODE_MOVE,
};

/* The longest form of POST /node/warnings: every field of every quantity at its longest ("-2147483648" + a point). */
#define WARNINGS_FORM_MAX                                                                                    \
	(sizeof("id=65535&no_data_n=10&offline=yes") +                                                      \
	 IMPLAB_IMPTALK_MAX_VALUES * (sizeof("&q0_above=&q0_below=&q0_hysteresis=&q0_delay_s=") + 3 * 12 + 4))
BUILD_ASSERT(FORM_MAX >= WARNINGS_FORM_MAX, "the form buffer is too small for the warnings of a node");

#if defined(CONFIG_IMPLAB_NODES)
/* A threshold or hysteresis field of quantity @p q: "" (@p on false, value 0), or a number with its decimals. */
static bool rule_field(const char *what, uint8_t q, uint8_t decimals, bool *on, int32_t *value)
{
	char name[20];
	char text[16];

	snprintf(name, sizeof(name), "q%u_%s", q, what);
	*value = 0;
	if (!field(name, text, sizeof(text))) {
		return false;
	}
	*on = text[0] != '\0';
	return !*on || implab_value_parse(text, decimals, value) == 0;
}

/*
 * The warnings of a node from the form (Node settings -> Warnings on the screen, ui/screens/node_warnings.c): every
 * field of every quantity, an empty threshold is off. @return NULL, or the name of the field that is not valid.
 */
static const char *warnings_form(const struct implab_node *node, struct implab_node_warnings *w)
{
	static char bad[20];
	char text[8];
	int32_t v;

	if (!field("no_data_n", text, sizeof(text)) || implab_value_parse(text, 0, &v) != 0 || v < 1 ||
	    v > IMPLAB_NODES_NO_DATA_MAX) {
		return "no_data_n";
	}
	w->no_data_n = (uint8_t)v;
	if (!yes_field("offline", &w->offline)) {
		return "offline";
	}
	for (uint8_t q = 0; q < node->count; q++) {
		struct implab_warning_rule r = {0};
		uint8_t decimals = node->quantities[q].decimals;
		bool set;
		const char *what = NULL;

		if (!rule_field("above", q, decimals, &r.above_on, &r.above)) {
			what = "above";
		} else if (!rule_field("below", q, decimals, &r.below_on, &r.below)) {
			what = "below";
		} else if (!rule_field("hysteresis", q, decimals, &set, &r.hysteresis) || r.hysteresis < 0) {
			what = "hysteresis";
		} else if (!rule_field("delay_s", q, 0, &set, &v) || v < 0 || v > IMPLAB_WARNING_DELAY_MAX) {
			what = "delay_s";
		} else if (!implab_warning_rule_is_valid(&r)) {
			what = "below"; /* min not under max */
		}
		if (what != NULL) {
			snprintf(bad, sizeof(bad), "q%u_%s", q, what);
			return bad;
		}
		r.delay_s = (uint16_t)v;
		w->rules[q] = r;
	}
	return NULL;
}
#endif

/*
 * POST /local/v1/node/name (id=N&name=...), /node/forget (id=N[&here=yes]) and /node/command
 * (id=N&command=ping|set_interval[&interval=S]): what the node's screen and its Node settings do, with their functions
 * (the same events). A change like a setting: the session and the header X-Implab; refused in the setup
 * mode. 400 a bad id or name, 404 a node that is not known.
 *
 * Forgetting (ui/screens/node.c, on_forget()): a node that sends gets the command "forget", forgets this Imp Nexus too
 * and asks to join again; Imp Nexus removes it when it confirms ({"forget":"waiting"}: GET /node shows the command
 * waiting, then 404). A silent node, or here=yes (no answer), is removed only on Imp Nexus ({"forget":"removed"}): then
 * BOOT held on the node. The node's data on the card stays; joining again it is a new node.
 *
 * The warnings (POST /node/warnings, ui/screens/node_warnings.c) are saved at once, all of the node:
 *   id=N&no_data_n=2[&offline=yes]&q0_above=25.0&q0_below=&q0_hysteresis=0.5&q0_delay_s=60&q1_above=...
 * one set of q<i>_ fields per quantity of the node's list (an empty threshold is off, an empty hysteresis or delay 0);
 * the numbers with at most the quantity's decimals, as typed (no rounding); 400 names the first field not valid
 * ("q0_below" also when min is not under max).
 *
 * Moving (POST /node/move, id=N&dir=-1|1; Settings -> Nodes on the screen) puts the node one place earlier or later in
 * the screen order; 409 {"error":"edge"} when it is already the first or the last.
 *
 * A command (ui/screens/node_settings.c) waits for the node's next message, when it listens: {"saved":true} when it
 * is queued (it replaces one still waiting); GET /node shows it waiting, then its result. set_interval needs interval,
 * IMPLAB_NODES_INTERVAL_MIN to _MAX seconds.
 */
static int node_action_handler(struct http_client_ctx *client, enum http_transaction_status status,
			       const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	if (implab_setup_active()) {
		form_clear();
		reply(rsp, HTTP_403_FORBIDDEN, "{\"error\":\"setup\"}");
		return 0;
	}
#if defined(CONFIG_IMPLAB_NODES)
	char text[IMPLAB_NODE_NAME_MAX + 2];
	struct implab_node node;
	uint16_t id;
	bool here = false;
	int err;

	if (!field("id", text, sizeof(text)) || !node_id_parse(text, &id)) {
		not_valid(rsp, "id");
		return 0;
	}
	if (implab_nodes_get(id, &node) != 0) {
		form_clear();
		reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
		return 0;
	}
	memset(node.key, 0, sizeof(node.key)); /* not needed here */
	if ((enum node_action)(uintptr_t)user_data == NODE_NAME) {
		if (!field("name", text, sizeof(text)) || !implab_node_name_is_valid(text)) {
			not_valid(rsp, "name");
			return 0;
		}
		saved(rsp, implab_nodes_set_name(id, text)); /* the form is cleared */
		return 0;
	}
	if ((enum node_action)(uintptr_t)user_data == NODE_WARNINGS) {
		struct implab_node_warnings w;
		const char *bad;

		implab_nodes_warnings_get(id, &w);
		bad = warnings_form(&node, &w);
		if (bad != NULL) {
			not_valid(rsp, bad);
			return 0;
		}
		saved(rsp, implab_nodes_warnings_set(id, &w)); /* events setting_changed, node_offline / node_online */
		return 0;
	}
	if ((enum node_action)(uintptr_t)user_data == NODE_MOVE) {
		field("dir", text, sizeof(text));
		int dir = strcmp(text, "-1") == 0 ? -1 : strcmp(text, "1") == 0 ? 1 : 0;

		if (dir == 0) {
			not_valid(rsp, "dir");
			return 0;
		}
		err = implab_nodes_move(id, dir);
		if (err == -EINVAL) {
			form_clear();
			reply(rsp, HTTP_409_CONFLICT, "{\"error\":\"edge\"}"); /* already the first or the last */
		} else {
			saved(rsp, err);
		}
		return 0;
	}
	if ((enum node_action)(uintptr_t)user_data == NODE_COMMAND) {
		char interval[8];
		char *end;
		long seconds = 0;
		uint8_t code;

		field("command", text, sizeof(text));
		if (strcmp(text, "ping") == 0) {
			code = IMPLAB_IMPTALK_CMD_PING;
		} else if (strcmp(text, "set_interval") == 0) {
			code = IMPLAB_IMPTALK_CMD_SET_INTERVAL;
		} else {
			not_valid(rsp, "command");
			return 0;
		}
		field("interval", interval, sizeof(interval));
		if (code == IMPLAB_IMPTALK_CMD_SET_INTERVAL) {
			seconds = strtol(interval, &end, 10);
			if (interval[0] < '0' || interval[0] > '9' || *end != '\0' || seconds < IMPLAB_NODES_INTERVAL_MIN ||
			    seconds > IMPLAB_NODES_INTERVAL_MAX) {
				not_valid(rsp, "interval");
				return 0;
			}
		} else if (interval[0] != '\0') {
			not_valid(rsp, "interval"); /* ping has no argument */
			return 0;
		}
		saved(rsp, implab_nodes_command(id, code, (int32_t)seconds));
		return 0;
	}
	if (!yes_field("here", &here)) {
		not_valid(rsp, "here");
		return 0;
	}
	form_clear();
	if (!here && implab_nodes_ble_is_active(id) && implab_nodes_command(id, IMPLAB_IMPTALK_CMD_FORGET, 0) == 0) {
		reply(rsp, HTTP_200_OK, "{\"forget\":\"waiting\"}"); /* the answer comes at the node's next message */
		return 0;
	}
	err = implab_nodes_remove(id);
	if (err != 0) {
		saved(rsp, err); /* not saved: the node and its key stay */
	} else {
		reply(rsp, HTTP_200_OK, "{\"forget\":\"removed\"}");
	}
#else
	ARG_UNUSED(user_data);
	form_clear();
	reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
#endif
	return 0;
}

#if defined(CONFIG_IMPLAB_ATTENTION)
/* Entries of GET /local/v1/warnings in one part of the answer (each up to ~180 B, so they fit in chunk). */
#define ATTENTION_PART 4

static const char *const attention_types[] = {
	[IMPLAB_ATTENTION_ERROR] = "error",
	[IMPLAB_ATTENTION_THRESHOLD] = "threshold",
	[IMPLAB_ATTENTION_NO_DATA] = "no_data",
	[IMPLAB_ATTENTION_WEB_OPEN] = "web_open",
	[IMPLAB_ATTENTION_SETTINGS_NEWER] = "settings_newer",
	[IMPLAB_ATTENTION_CARD_NEWER] = "card_newer",
	[IMPLAB_ATTENTION_CARD_FAILED] = "card_failed",
};

/* {"node_id":1,"node":"Cellar","type":"threshold","text":"Temperature > max 25.0 °C","since":moment|null}. */
static void out_attention(size_t *len, const struct implab_attention *a)
{
	struct implab_node node;
	char text[64];

	out_fmt(len, "{\"node_id\":%u,\"node\":", a->node_id);
	if (a->node_id != 0 && implab_nodes_get(a->node_id, &node) == 0) {
		memset(node.key, 0, sizeof(node.key)); /* not needed here */
		out_text(len, node.name);
	} else {
		out_add(len, "null"); /* the nexus's own */
	}
	implab_attention_text(a, text, sizeof(text));
	out_fmt(len, ",\"type\":\"%s\",\"text\":",
		a->type < ARRAY_SIZE(attention_types) ? attention_types[a->type] : "error");
	out_text(len, text);
	out_add(len, ",\"since\":");
	if (a->since_ms >= 0) {
		out_moment(len, a->since_ms);
	} else {
		out_add(len, "null");
	}
	out_add(len, "}");
}
#endif

/*
 * GET /local/v1/warnings: what needs attention now, the list of the screen's Warnings (include/implab/attention.h),
 * and whether the clock is set (the screen's status bar: Set time): {"time_set":..,"count":N,"error":..,"warnings":
 * [...]}; error: the first entry is red. ATTENTION_PART entries per part of the answer.
 */
static int warnings_handler(struct http_client_ctx *client, enum http_transaction_status status,
			    const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static size_t next;
	static size_t count;
	static bool started;
	size_t len = 0;

	ARG_UNUSED(user_data);
	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		started = false;
		return 0;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	if (!started) {
		if (files_refused(client, rq, rsp)) {
			return 0;
		}
		next = 0;
		count = 0;
		started = true;
#if defined(CONFIG_IMPLAB_ATTENTION)
		struct implab_attention first;

		count = implab_attention_collect(0, 0, NULL, 0);
		bool error = implab_attention_collect(0, 0, &first, 1) == 1 && implab_attention_is_error(&first);

		out_fmt(&len, "{\"time_set\":%s,\"count\":%u,\"error\":%s,\"warnings\":[",
			implab_clock_is_set() ? "true" : "false", (unsigned int)count, error ? "true" : "false");
#else
		json_add((char *)chunk, sizeof(chunk), &len, implab_clock_is_set() ? "{\"time_set\":true" : "{\"time_set\":false");
		json_add((char *)chunk, sizeof(chunk), &len, ",\"count\":0,\"error\":false,\"warnings\":[");
#endif
	}
#if defined(CONFIG_IMPLAB_ATTENTION)
	struct implab_attention part[ATTENTION_PART];
	size_t n = next < count ? implab_attention_collect(0, next, part, ARRAY_SIZE(part)) : 0;

	for (size_t i = 0; i < n; i++) {
		out_add(&len, next + i > 0 ? "," : "");
		out_attention(&len, &part[i]);
	}
	next = n < ARRAY_SIZE(part) ? count : next + n; /* fewer than asked: the list ended (it may change meanwhile) */
#endif
	bool done = next >= count;

	if (done) {
		json_add((char *)chunk, sizeof(chunk), &len, "]}");
	}
	rsp->status = HTTP_200_OK;
	rsp->body = chunk;
	rsp->body_len = len;
	rsp->final_chunk = done;
	return 0;
}

#if defined(CONFIG_IMPLAB_NODES)
#define HISTORY_ROWS 4 /* periods per page, as on the screen */

static const char *const history_kinds[] = {"all", "warnings", "errors"};
static const uint8_t history_masks[] = {IMPLAB_PERIODS_ALL, IMPLAB_PERIODS_WARNINGS, IMPLAB_PERIODS_ERRORS};
static const char *const period_types[] = {"error", "warning", "no_data", "offline"};

/*
 * The reading of GET /local/v1/node/history: kept between the pages (one session at a time), so the periods that
 * go on over a page's edge keep their end, as on the screen (ui/screens/node_history.c). About 1.8 KB.
 */
static struct {
	struct implab_period_reader reader;
	struct implab_period page[HISTORY_ROWS];
	struct implab_storage_read req;
	uint16_t node_id; /* 0: nothing read yet */
	uint8_t kind;
	int n;
} history;

static bool history_line(const char *line, void *user)
{
	struct implab_event_rec ev;

	ARG_UNUSED(user);
	if (implab_event_parse(line, &ev) == 0 && implab_period_feed(&history.reader, &ev, &history.page[history.n])) {
		history.n++;
	}
	return history.n < HISTORY_ROWS;
}

/* In the SD card thread (implab_storage_job()): the next page of EVENTS.CSV, newest first. */
static int history_job(const char *mount, void *arg)
{
	ARG_UNUSED(arg);
	implab_storage_read_run(&history.req, mount);
	return 0;
}

/* {"type":"warning","code":"E1401","what":"Temperature > max, value 25.31","when":"11-25 10:05:00 - ...","still_on":false} */
static void out_period(size_t *len, const struct implab_period *p)
{
	char text[128];

	out_fmt(len, "{\"type\":\"%s\",\"code\":\"" IMPLAB_CODE_FMT "\",\"what\":",
		p->type < ARRAY_SIZE(period_types) ? period_types[p->type] : "error", IMPLAB_CODE_ARG(p->result));
	implab_period_what(p, text, sizeof(text));
	out_text(len, text);
	out_add(len, ",\"when\":");
	implab_period_when(p, text, sizeof(text));
	out_text(len, text);
	out_fmt(len, ",\"still_on\":%s}", p->how == IMPLAB_PERIOD_STILL_ON ? "true" : "false");
}
#endif

/*
 * GET /local/v1/node/history?id=N[&kind=all|warnings|errors][&older=yes]: a page of the node's history from the card
 * (IMPLAB/EVENTS.CSV), as its History screen: {"node_id":N,"kind":"all","newest":true,"older":true,"periods":[...]};
 * newest: the page starts at the newest; older: there may be older periods (older=yes reads them, after the last
 * page of the same node and kind, else from the newest). 503 no_card. One period per part of the answer.
 */
static int history_handler(struct http_client_ctx *client, enum http_transaction_status status,
			   const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
#if defined(CONFIG_IMPLAB_NODES)
	static int next;
	static bool started;
	size_t len = 0;

	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		started = false;
		return 0;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	if (!started) {
		char id[8];
		char kind[12];
		char older[4];
		uint16_t n;
		uint8_t k = 0;

		if (files_refused(client, rq, rsp)) {
			return 0;
		}
		param(rq->data, rq->data_len, "id", id, sizeof(id));
		param(rq->data, rq->data_len, "kind", kind, sizeof(kind));
		param(rq->data, rq->data_len, "older", older, sizeof(older));
		if (!node_id_parse(id, &n)) {
			not_valid(rsp, "id");
			return 0;
		}
		while (kind[0] != '\0' && k < ARRAY_SIZE(history_kinds) && strcmp(kind, history_kinds[k]) != 0) {
			k++;
		}
		if (k == ARRAY_SIZE(history_kinds)) {
			not_valid(rsp, "kind");
			return 0;
		}
		if (older[0] != '\0' && strcmp(older, "yes") != 0) {
			not_valid(rsp, "older");
			return 0;
		}
		if (implab_nodes_get(n, &shown) != 0) {
			reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
			return 0;
		}
		memset(shown.key, 0, sizeof(shown.key)); /* never needed here */
		/* Older: after the last page of the same node and kind, while there is more; else from the newest. */
		bool more = older[0] != '\0' && history.node_id == n && history.kind == k && history.req.result >= 0 &&
			    history.req.pos > 0;

		if (!more) {
			implab_period_reader_init(&history.reader, n, history_masks[k]);
			history.req.pos = -1;
			history.node_id = n;
			history.kind = k;
		}
		history.n = 0;
		history.req.path = "IMPLAB/EVENTS.CSV";
		history.req.line = history_line;
		history.req.user = NULL;
		bool newest = history.req.pos < 0;
		int err = implab_storage_job(history_job, NULL);

		if (err == 0) {
			err = history.req.result == -ENOENT ? 0 : MIN(history.req.result, 0); /* no file yet: nothing */
		}
		if (err != 0) {
			history.node_id = 0; /* the next page starts again */
			if (err == -ENODEV) {
				reply(rsp, HTTP_503_SERVICE_UNAVAILABLE, "{\"error\":\"no_card\"}");
			} else {
				reply(rsp, HTTP_500_INTERNAL_SERVER_ERROR, "{\"error\":\"card\"}");
			}
			return 0;
		}
		bool has_older = history.req.result >= 0 && history.req.pos > 0 && history.n == HISTORY_ROWS;

		out_fmt(&len, "{\"node_id\":%u,\"kind\":\"%s\",\"newest\":%s,\"older\":%s,\"periods\":[", n,
			history_kinds[k], newest ? "true" : "false", has_older ? "true" : "false");
		next = 0;
		started = true;
	}
	if (next < history.n) {
		out_add(&len, next > 0 ? "," : "");
		out_period(&len, &history.page[next]);
		next++;
	}
	bool done = next >= history.n;

	if (done) {
		out_add(&len, "]}");
	}
	rsp->status = HTTP_200_OK;
	rsp->body = chunk;
	rsp->body_len = len;
	rsp->final_chunk = done;
#else
	if (status == HTTP_SERVER_REQUEST_DATA_FINAL && !files_refused(client, rq, rsp)) {
		reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
	}
#endif
	return 0;
}

#if defined(CONFIG_IMPLAB_NODES)
#define CHART_PART 20 /* points per part of the answer: at most about 38 B each */

static const char *const chart_ranges[] = {"1h", "24h", "7d"};

/* The chart of GET /local/v1/node/chart, filled in the SD card thread (one answer at a time): about 4.1 KB. */
static struct implab_chart chart;

/* In the SD card thread (implab_storage_job()): every file of the chart, newest first, as the Chart screen. */
static int chart_job(const char *mount, void *arg)
{
	static struct implab_storage_read req;
	char path[40];

	ARG_UNUSED(arg);
	while (!chart.done && implab_chart_next_file(&chart, path, sizeof(path))) {
		req.path = path;
		req.line = implab_chart_line;
		req.user = &chart;
		req.pos = -1;
		implab_storage_read_run(&req, mount);
		if (req.result == -ENOENT) {
			implab_chart_missing(&chart); /* no data that day, or a day without summaries */
		} else if (req.result < 0) {
			return req.result;
		}
	}
	return 0;
}

/* ,"name":2481 or ,"name":null */
static void out_value(size_t *len, const char *name, bool on, int32_t value)
{
	if (on) {
		out_fmt(len, ",\"%s\":%d", name, (int)value);
	} else {
		out_fmt(len, ",\"%s\":null", name);
	}
}

/* The first part: what the chart is, its time, the thresholds and min, avg and max of the whole time. */
static void chart_head(size_t *len, uint8_t q)
{
	const struct implab_node_quantity *nq = &shown.quantities[q];
	struct implab_node_warnings cfg = {0};
	struct implab_chart_stats st;
	struct implab_datetime t;
	char name[IMPLAB_RECORD_NAME_MAX + 1];

	implab_nodes_warnings_get(shown.id, &cfg);
	implab_chart_stats(&chart, &st);
	implab_quantity_name(nq->name, name, sizeof(name));
	implab_datetime_from_seconds(chart.local_s, &t);
	out_fmt(len, "{\"node_id\":%u,\"quantity\":", shown.id);
	out_text(len, nq->name);
	out_add(len, ",\"name\":");
	out_text(len, name);
	out_add(len, ",\"unit\":");
	out_text(len, implab_quantity_unit(nq->name));
	out_fmt(len, ",\"decimals\":%u,\"range\":\"%s\",\"start\":\"%04u-%02u-%02uT%02u:%02u:%02u\",\"step_s\":%u,"
		"\"points\":%u", chart.any ? chart.decimals : nq->decimals, chart_ranges[chart.range], t.year, t.month,
		t.day, t.hour, t.minute, t.second, (unsigned int)chart.step_s, chart.points);
	out_value(len, "above", cfg.rules[q].above_on, cfg.rules[q].above);
	out_value(len, "below", cfg.rules[q].below_on, cfg.rules[q].below);
	out_value(len, "min", st.count > 0, st.min);
	out_value(len, "avg", st.count > 0, st.avg);
	out_value(len, "max", st.count > 0, st.max);
	out_add(len, ",\"values\":[");
}
#endif

/*
 * GET /local/v1/node/chart?id=N&q=I[&range=1h|24h|7d]: the chart of the node's quantity I (its place in the node's
 * list) from the card, as its Chart screen (include/implab/storage.h: 1 h of 1 min points, 24 h of 15 min, 7 d of
 * 1 h): {"node_id","quantity","name","unit","decimals","range","start","step_s","points","above","below","min","avg",
 * "max","values":[[avg,min,max]|null,...]}. The numbers are whole, with the decimals, as in the files (2481 with 2:
 * 24.81); start: the local time where point 0 begins; null: no data, a gap. The browser draws it. 400 for a quantity
 * without a chart (the uptime), 409 time_not_set, 503 no_card. CHART_PART points per part of the answer.
 */
static int chart_handler(struct http_client_ctx *client, enum http_transaction_status status,
			 const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
#if defined(CONFIG_IMPLAB_NODES)
	static uint16_t next;
	static uint8_t q;
	static bool started;
	size_t len = 0;

	if (status == HTTP_SERVER_TRANSACTION_COMPLETE || status == HTTP_SERVER_TRANSACTION_ABORTED) {
		started = false;
		return 0;
	}
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
		return 0;
	}
	if (!started) {
		char id[8];
		char qt[4];
		char range[6];
		struct implab_datetime now;
		uint16_t n;
		uint8_t r = 0;

		if (files_refused(client, rq, rsp)) {
			return 0;
		}
		param(rq->data, rq->data_len, "id", id, sizeof(id));
		param(rq->data, rq->data_len, "q", qt, sizeof(qt));
		param(rq->data, rq->data_len, "range", range, sizeof(range));
		if (!node_id_parse(id, &n)) {
			not_valid(rsp, "id");
			return 0;
		}
		while (range[0] != '\0' && r < ARRAY_SIZE(chart_ranges) && strcmp(range, chart_ranges[r]) != 0) {
			r++;
		}
		if (r == ARRAY_SIZE(chart_ranges)) {
			not_valid(rsp, "range");
			return 0;
		}
		if (implab_nodes_get(n, &shown) != 0) {
			reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
			return 0;
		}
		memset(shown.key, 0, sizeof(shown.key)); /* never needed here */
		char *end;
		unsigned long i = strtoul(qt, &end, 10);

		if (qt[0] < '0' || qt[0] > '9' || *end != '\0' || i >= shown.count ||
		    !implab_quantity_has_chart(shown.quantities[i].name)) {
			not_valid(rsp, "q");
			return 0;
		}
		if (!implab_clock_is_set() || implab_clock_get(&now) != 0 || !now.zoned) {
			reply(rsp, HTTP_409_CONFLICT, "{\"error\":\"time_not_set\"}"); /* the screen: Set the time first */
			return 0;
		}
		q = (uint8_t)i;
		implab_chart_begin(&chart, n, shown.quantities[q].sensor_name, shown.quantities[q].name, r, &now);
		int err = implab_storage_job(chart_job, NULL);

		if (err == -ENODEV) {
			reply(rsp, HTTP_503_SERVICE_UNAVAILABLE, "{\"error\":\"no_card\"}");
			return 0;
		}
		if (err != 0) {
			reply(rsp, HTTP_500_INTERNAL_SERVER_ERROR, "{\"error\":\"card\"}");
			return 0;
		}
		chart_head(&len, q);
		next = 0;
		started = true;
	} else {
		uint16_t last = MIN((uint16_t)(next + CHART_PART), chart.points);

		for (; next < last; next++) {
			const struct implab_chart_point *p = &chart.p[next];

			out_add(&len, next > 0 ? "," : "");
			if (p->count == 0) {
				out_add(&len, "null");
			} else {
				out_fmt(&len, "[%d,%d,%d]", (int)implab_chart_point_avg(p), (int)p->min, (int)p->max);
			}
		}
	}
	bool done = next >= chart.points;

	if (done) {
		out_add(&len, "]}");
	}
	rsp->status = HTTP_200_OK;
	rsp->body = chunk;
	rsp->body_len = len;
	rsp->final_chunk = done;
#else
	if (status == HTTP_SERVER_REQUEST_DATA_FINAL && !files_refused(client, rq, rsp)) {
		reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_found\"}");
	}
#endif
	return 0;
}

static int setup_end_handler(struct http_client_ctx *client, enum http_transaction_status status,
			     const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	form_clear();
	if (implab_setup_end() == 0) {
		reply(rsp, HTTP_200_OK, "{\"saved\":true}"); /* the saved Wi-Fi starts now: the open network goes */
	} else {
		reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_setup\"}");
	}
	return 0;
}

#define API_DATA(_name, _path, _methods, _type, _cb, _data)                                                  \
	static struct http_resource_detail_dynamic _name##_detail = {                                       \
		.common = {.type = HTTP_RESOURCE_TYPE_DYNAMIC,                                              \
			   .bitmask_of_supported_http_methods = (_methods),                                 \
			   .content_type = (_type)},                                                        \
		.cb = (_cb),                                                                                \
		.user_data = (_data),                                                                       \
	};                                                                                                  \
	HTTP_RESOURCE_DEFINE(implab_web_res_##_name, implab_web_service, _path, &_name##_detail)
#define API(_name, _path, _methods, _type, _cb) API_DATA(_name, _path, _methods, _type, _cb, NULL)

API(session, "/local/v1/session", BIT(HTTP_GET), "application/json", session_handler);
API(login, "/local/v1/login", BIT(HTTP_POST), "application/json", login_handler);
API(logout, "/local/v1/logout", BIT(HTTP_POST), "application/json", logout_handler);
API(files, "/local/v1/files", BIT(HTTP_GET), "application/json", files_handler);
API(file, "/local/v1/file", BIT(HTTP_GET), NULL, file_handler);
API(settings, "/local/v1/settings", BIT(HTTP_GET) | BIT(HTTP_POST), "application/json", settings_handler);
API(setup_end, "/local/v1/setup/end", BIT(HTTP_POST), "application/json", setup_end_handler);
API(info, "/local/v1/info", BIT(HTTP_GET), "application/json", info_handler);
API(seclog, "/local/v1/seclog", BIT(HTTP_GET), "application/json", seclog_handler);
API(nodes, "/local/v1/nodes", BIT(HTTP_GET), "application/json", nodes_handler);
API(node, "/local/v1/node", BIT(HTTP_GET), "application/json", node_handler);
API_DATA(node_name, "/local/v1/node/name", BIT(HTTP_POST), "application/json", node_action_handler,
	 (void *)(uintptr_t)NODE_NAME);
API_DATA(node_forget, "/local/v1/node/forget", BIT(HTTP_POST), "application/json", node_action_handler,
	 (void *)(uintptr_t)NODE_FORGET);
API_DATA(node_command, "/local/v1/node/command", BIT(HTTP_POST), "application/json", node_action_handler,
	 (void *)(uintptr_t)NODE_COMMAND);
API_DATA(node_warnings, "/local/v1/node/warnings", BIT(HTTP_POST), "application/json", node_action_handler,
	 (void *)(uintptr_t)NODE_WARNINGS);
API_DATA(node_move, "/local/v1/node/move", BIT(HTTP_POST), "application/json", node_action_handler,
	 (void *)(uintptr_t)NODE_MOVE);
API(node_history, "/local/v1/node/history", BIT(HTTP_GET), "application/json", history_handler);
API(node_chart, "/local/v1/node/chart", BIT(HTTP_GET), "application/json", chart_handler);
API(warnings, "/local/v1/warnings", BIT(HTTP_GET), "application/json", warnings_handler);
API(join, "/local/v1/join", BIT(HTTP_GET), "application/json", join_handler);
API_DATA(join_open, "/local/v1/join/open", BIT(HTTP_POST), "application/json", join_action_handler,
	 (void *)(uintptr_t)JOIN_OPEN);
API_DATA(join_close, "/local/v1/join/close", BIT(HTTP_POST), "application/json", join_action_handler,
	 (void *)(uintptr_t)JOIN_CLOSE);
API_DATA(join_accept, "/local/v1/join/accept", BIT(HTTP_POST), "application/json", join_action_handler,
	 (void *)(uintptr_t)JOIN_ACCEPT);
API_DATA(recent_events, "/local/v1/recent/events", BIT(HTTP_GET), "text/plain; charset=utf-8", recent_handler, NULL);
API_DATA(recent_log, "/local/v1/recent/log", BIT(HTTP_GET), "text/plain; charset=utf-8", recent_handler, (void *)1);
