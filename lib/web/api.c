/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The API of the local page (doc/communication.md, /local/v1/...), on the service of web.c:
 *
 *   GET  /local/v1/session            {"access":"open"|"ok"|"login"|"busy"}, the firmware once allowed
 *   POST /local/v1/login   pin=1234   200 + cookie, 401 wrong PIN, 429 wait, 409 busy
 *   POST /local/v1/logout
 *   GET  /local/v1/files[?dir=DATA/2026]   the list (include/implab/webfiles.h)
 *   GET  /local/v1/file?path=EVENTS.CSV    a file, as a download
 *   GET  /local/v1/settings                Wi-Fi, the own network, whether a PIN and a screen exist; no password
 *   POST /local/v1/wifi           mode=off|client|ap      (ap: only once its password is set)
 *   POST /local/v1/wifi/network   ssid=...&password=...   (no password: an open network)
 *   POST /local/v1/wifi/forget
 *   POST /local/v1/wifi/ap-password  password=...         the own network's password, typed by the user
 *   POST /local/v1/pin            pin=1234                 set or change; the session ends
 *   POST /local/v1/pin/remove     confirm=yes
 *
 * Files and settings need the session (include/implab/websession.h): 401 without one, 409 while another device
 * has it. A request that changes a setting must also carry the header "X-Implab: 1" (403 without it): a page of
 * another site cannot add it without asking the nexus first (CORS), which it never allows, so such a page cannot
 * change the settings of an open nexus (no PIN) through the browser. The settings are saved with the same functions
 * as on the screen, so the events are the same. The page does not give out the device's secrets: the passwords are
 * only written, never sent back (the own network's password too: the user types it, there is no random one here,
 * which only a screen could show). One connection at a time, so the state of a request or a reply in
 * parts is static. The PIN, the passwords and the token are never logged, and their buffers are cleared after use.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <zephyr/logging/log.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/wifi.h>
#include <zephyr/sys/util.h>

#include <implab/config.h>
#include <implab/events.h>
#include <implab/pin.h>
#include <implab/web.h>
#include <implab/webfiles.h>
#include <implab/websession.h>
#include <implab/wifi.h>

LOG_MODULE_REGISTER(implab_web_api, LOG_LEVEL_INF);

#define CHUNK       1024
#define COOKIE_NAME "implab"
#define BODY_MAX    32 /* "pin=12345678" */
/* A settings form: the longest is "ssid=...&password=...", every byte of both may come as %XX. */
#define FORM_MAX    (sizeof("ssid=&password=") + 3 * (IMPLAB_WIFI_SSID_MAX + IMPLAB_WIFI_PASSWORD_MAX))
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
	static char text[64];

	ARG_UNUSED(user_data);
	if (status == HTTP_SERVER_REQUEST_DATA_FINAL) {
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
		if (refused(access_of(client, rq), rsp)) {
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
		if (refused(access_of(client, rq), rsp)) {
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
		form.access = access_of(client, rq);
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

static int settings_handler(struct http_client_ctx *client, enum http_transaction_status status,
			    const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	static char text[128 + 6 * IMPLAB_WIFI_SSID_MAX + IMPLAB_CONFIG_DEVICE_NAME_MAX];
	char ssid[IMPLAB_WIFI_SSID_MAX + 1];
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];
	size_t len = 0;

	ARG_UNUSED(user_data);
	if (status != HTTP_SERVER_REQUEST_DATA_FINAL || refused(access_of(client, rq), rsp)) {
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
	json_add(text, sizeof(text), &len, IS_ENABLED(CONFIG_IMPLAB_UI) ? ",\"screen\":true}" : ",\"screen\":false}");
	reply(rsp, HTTP_200_OK, text);
	return 0;
}

static int wifi_handler(struct http_client_ctx *client, enum http_transaction_status status,
			const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	char mode[8];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];

	ARG_UNUSED(user_data);
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	field("mode", mode, sizeof(mode));
	bool ap_password = implab_config_ap_password(pw, sizeof(pw));

	memset(pw, 0, sizeof(pw));
	if (strcmp(mode, "ap") == 0 && IS_ENABLED(CONFIG_IMPLAB_WIFI_AP) && !ap_password) {
		/* Without one the nexus would make a random password, which only a screen could show. */
		form_clear();
		reply(rsp, HTTP_400_BAD_REQUEST, "{\"error\":\"ap_password\"}");
		return 0;
	}
	int err = -EINVAL;

	if (strcmp(mode, "off") == 0) {
		err = implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF);
	} else if (strcmp(mode, "client") == 0) {
		err = implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_CLIENT);
	} else if (strcmp(mode, "ap") == 0 && IS_ENABLED(CONFIG_IMPLAB_WIFI_AP)) {
		err = implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_AP);
	}
	if (err != -EINVAL) {
		implab_wifi_apply(); /* in the Wi-Fi thread: the answer goes out first */
	}
	saved(rsp, err);
	return 0;
}

static int network_handler(struct http_client_ctx *client, enum http_transaction_status status,
			   const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	char ssid[IMPLAB_WIFI_SSID_MAX + 2];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 2];

	ARG_UNUSED(user_data);
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	int err = -EINVAL;

	if (field("ssid", ssid, sizeof(ssid)) && field("password", pw, sizeof(pw))) {
		/* Typed by hand, so its kind is not known: with a password WPA2 (mixed WPA2/WPA3 networks too). */
		err = implab_config_set_wifi_network(ssid, pw[0] == '\0' ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK,
						     pw);
	}
	memset(pw, 0, sizeof(pw));
	if (err != -EINVAL) {
		implab_wifi_apply();
	}
	saved(rsp, err);
	return 0;
}

static int forget_handler(struct http_client_ctx *client, enum http_transaction_status status,
			  const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	ARG_UNUSED(user_data);
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	int err = implab_config_forget_wifi_network();

	implab_wifi_apply(); /* disconnects: no network to connect to */
	saved(rsp, err);
	return 0;
}

static int ap_password_handler(struct http_client_ctx *client, enum http_transaction_status status,
			       const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 2];

	ARG_UNUSED(user_data);
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	if (!IS_ENABLED(CONFIG_IMPLAB_WIFI_AP)) {
		form_clear();
		reply(rsp, HTTP_404_NOT_FOUND, "{\"error\":\"not_supported\"}");
		return 0;
	}
	int err = -EINVAL;

	if (field("password", pw, sizeof(pw))) {
		err = implab_config_set_ap_password(pw); /* 8 to 63 characters, else -EINVAL */
	}
	memset(pw, 0, sizeof(pw));
	if (err == 0 && implab_config_wifi_mode() == IMPLAB_WIFI_MODE_AP) {
		implab_wifi_apply(); /* the network starts again with it: the devices joined have to join again */
	}
	saved(rsp, err);
	return 0;
}

static int pin_handler(struct http_client_ctx *client, enum http_transaction_status status,
		       const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	char pin[IMPLAB_PIN_MAX + 2];

	ARG_UNUSED(user_data);
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	int err = -EINVAL;

	if (field("pin", pin, sizeof(pin)) && implab_pin_is_valid(pin)) {
		err = implab_pin_set(pin); /* the session ends: the page logs in again with the new PIN */
	}
	memset(pin, 0, sizeof(pin));
	saved(rsp, err);
	return 0;
}

static int pin_remove_handler(struct http_client_ctx *client, enum http_transaction_status status,
			      const struct http_request_ctx *rq, struct http_response_ctx *rsp, void *user_data)
{
	char confirm[8];

	ARG_UNUSED(user_data);
	if (!form_ready(client, status, rq, rsp)) {
		return 0;
	}
	field("confirm", confirm, sizeof(confirm));
	if (strcmp(confirm, "yes") != 0) {
		/* Without a PIN anyone in the network may use the page: only on a clear yes. */
		form_clear();
		reply(rsp, HTTP_400_BAD_REQUEST, "{\"error\":\"confirm\"}");
		return 0;
	}
	saved(rsp, implab_pin_remove());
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
API(settings, "/local/v1/settings", BIT(HTTP_GET), "application/json", settings_handler);
API(wifi, "/local/v1/wifi", BIT(HTTP_POST), "application/json", wifi_handler);
API(network, "/local/v1/wifi/network", BIT(HTTP_POST), "application/json", network_handler);
API(forget, "/local/v1/wifi/forget", BIT(HTTP_POST), "application/json", forget_handler);
API(ap_password, "/local/v1/wifi/ap-password", BIT(HTTP_POST), "application/json", ap_password_handler);
API(pin, "/local/v1/pin", BIT(HTTP_POST), "application/json", pin_handler);
API(pin_remove, "/local/v1/pin/remove", BIT(HTTP_POST), "application/json", pin_remove_handler);
