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
 *
 * Files need the session (include/implab/websession.h): 401 without one, 409 while another device has it.
 * One connection at a time, so the state of a reply in parts is static. The PIN and the token are never
 * logged.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <zephyr/logging/log.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/util.h>

#include <implab/events.h>
#include <implab/pin.h>
#include <implab/web.h>
#include <implab/webfiles.h>
#include <implab/websession.h>

LOG_MODULE_REGISTER(implab_web_api, LOG_LEVEL_INF);

#define CHUNK       1024
#define COOKIE_NAME "implab"
#define BODY_MAX    32 /* "pin=12345678" */

HTTP_SERVER_REGISTER_HEADER_CAPTURE(implab_web_cookie, "Cookie");
/* The server drops a header value longer than its buffer: the cookie must fit (with a little room). */
BUILD_ASSERT(CONFIG_HTTP_SERVER_MAX_HEADER_LEN >= sizeof(COOKIE_NAME "=") + IMPLAB_WEB_TOKEN_TEXT + 16,
	     "CONFIG_HTTP_SERVER_MAX_HEADER_LEN too small for the session cookie");
BUILD_ASSERT(CONFIG_HTTP_SERVER_CAPTURE_HEADER_BUFFER_SIZE >= sizeof("Cookie" COOKIE_NAME "=") + IMPLAB_WEB_TOKEN_TEXT,
	     "CONFIG_HTTP_SERVER_CAPTURE_HEADER_BUFFER_SIZE too small for the session cookie");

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
