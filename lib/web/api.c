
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
 * In the setup mode (include/implab/setup.h: BOOT held, an open network) the settings need no session, the files
 * are refused (403 {"error":"setup"}): someone at the device sets Wi-Fi, the PIN and the time, nothing else.
 */

#include <errno.h>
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

#include <implab/clock.h>
#include <implab/config.h>
#include <implab/events.h>
#include <implab/pin.h>
#include <implab/setup.h>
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
		"&utc_offset_min=&dst=none") +                                                                  \
	 3 * (IMPLAB_WIFI_SSID_MAX + 2 * IMPLAB_WIFI_PASSWORD_MAX + IMPLAB_PIN_MAX + UTC_MAX + TIME_LEN +       \
	      OFFSET_MAX))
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
 *
 * Every field is checked first: one not valid and nothing is saved (400 {"error":"invalid","field":"..."}). Then
 * saved in this order with the functions of the screen (the same events): the time zone, the time (event time_set
 * by=web), the network, the own network's password, the PIN, the mode; Wi-Fi starts again once, after the answer,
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
	static char text[192 + 6 * IMPLAB_WIFI_SSID_MAX + IMPLAB_CONFIG_DEVICE_NAME_MAX + IMPLAB_DATETIME_TEXT_MAX];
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
	json_add(text, sizeof(text), &len, "}");
	reply(rsp, HTTP_200_OK, text);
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

#define API(_name, _path, _methods, _type, _cb)                                                              \
	static struct http_resource_detail_dynamic _name##_detail = {                                       \
		.common = {.type = HTTP_RESOURCE_TYPE_DYNAMIC,                                              \
			   .bitmask_of_supported_http_methods = (_methods),                                 \
			   .content_type = (_type)},                                                        \
		.cb = (_cb),                                                                                \
	};                                                                                                  \
	HTTP_RESOURCE_DEFINE(implab_web_res_##_name, implab_web_service, _path, &_name##_detail)

API(session, "/local/v1/session", BIT(HTTP_GET), "application/json", session_handler);
API(login, "/local/v1/login", BIT(HTTP_POST), "application/json", login_handler);
API(logout, "/local/v1/logout", BIT(HTTP_POST), "application/json", logout_handler);
API(files, "/local/v1/files", BIT(HTTP_GET), "application/json", files_handler);
API(file, "/local/v1/file", BIT(HTTP_GET), NULL, file_handler);
API(settings, "/local/v1/settings", BIT(HTTP_GET) | BIT(HTTP_POST), "application/json", settings_handler);
API(setup_end, "/local/v1/setup/end", BIT(HTTP_POST), "application/json", setup_end_handler);
