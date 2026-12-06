/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Login and the one session of the local page (see include/implab/websession.h). The token is compared in
 * constant time and never logged. The PIN check (slow on purpose) runs outside this module's lock.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <psa/crypto.h>

#include <implab/errors.h>
#include <implab/events.h>
#include <implab/pin.h>
#include <implab/websession.h>

#define TOKEN_LEN     32
#define BUSY_EVENT_MS (60 * 1000) /* one web_busy event a minute per address */
#define BUSY_SLOTS    4           /* addresses remembered for that */

static struct {
	bool active;
	uint8_t token[TOKEN_LEN];
	char ip[IMPLAB_WEB_IP_TEXT];
	int64_t since_ms;
	int64_t last_ms;
	uint32_t pin_generation; /* of the PIN it logged in with */
} session;

static struct {
	char ip[IMPLAB_WEB_IP_TEXT];
	int64_t at_ms;
} busy[BUSY_SLOTS];

static K_MUTEX_DEFINE(lock);

static void end_locked(const char *by)
{
	if (session.active) {
		implab_event(IMPLAB_EVENT_WEB_LOGOUT, "by=%s", by);
	}
	memset(&session, 0, sizeof(session));
}

/* The session ends when it was idle too long or the PIN changed since the login. */
static void check_locked(int64_t now)
{
	if (!session.active) {
		return;
	}
	if (session.pin_generation != implab_pin_generation()) {
		end_locked("pin");
	} else if (now - session.last_ms >= CONFIG_IMPLAB_WEB_SESSION_IDLE_S * 1000LL) {
		end_locked("timeout");
	}
}

static int hex_digit(char c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	return -1;
}

/* Is @p text the session's token? In constant time once it has the right form. */
static bool is_session_token_locked(const char *text)
{
	uint8_t diff = 0;

	if (!session.active || text == NULL || strlen(text) != 2 * TOKEN_LEN) {
		return false;
	}
	for (size_t i = 0; i < TOKEN_LEN; i++) {
		int hi = hex_digit(text[2 * i]);
		int lo = hex_digit(text[2 * i + 1]);

		if (hi < 0 || lo < 0) {
			return false;
		}
		diff |= (uint8_t)((hi << 4) | lo) ^ session.token[i];
	}
	return diff == 0;
}

static bool same_ip(const char *a, const char *b)
{
	return a != NULL && b != NULL && strcmp(a, b) == 0;
}

/* A refusal as an event, at most once a minute for each address. */
static void busy_event_locked(const char *ip, int64_t now)
{
	size_t slot = 0;

	for (size_t i = 0; i < BUSY_SLOTS; i++) {
		if (same_ip(busy[i].ip, ip)) {
			if (now - busy[i].at_ms < BUSY_EVENT_MS) {
				return;
			}
			slot = i;
			break;
		}
		if (busy[i].at_ms < busy[slot].at_ms) {
			slot = i; /* the oldest, if this address is not there */
		}
	}
	snprintf(busy[slot].ip, sizeof(busy[slot].ip), "%s", ip);
	busy[slot].at_ms = now;
	implab_event_code(IMPLAB_EVENT_WEB_BUSY, IMPLAB_ERROR_WEB_BUSY, "ip=%s", ip);
}

enum implab_web_access implab_web_access(const char *token, const char *ip)
{
	enum implab_web_access access;

	if (!implab_pin_is_set()) {
		return IMPLAB_WEB_ALLOWED; /* open page */
	}
	if (ip == NULL) {
		ip = "";
	}
	k_mutex_lock(&lock, K_FOREVER);
	int64_t now = k_uptime_get();

	check_locked(now);
	if (is_session_token_locked(token)) {
		session.last_ms = now;
		access = IMPLAB_WEB_ALLOWED;
	} else if (!session.active || same_ip(ip, session.ip)) {
		access = IMPLAB_WEB_LOGIN;
	} else {
		busy_event_locked(ip, now);
		access = IMPLAB_WEB_BUSY;
	}
	k_mutex_unlock(&lock);
	return access;
}

/* Another device has the session? (Then it is refused, with the event.) */
static bool taken_by_other(const char *ip)
{
	k_mutex_lock(&lock, K_FOREVER);
	int64_t now = k_uptime_get();

	check_locked(now);
	bool taken = session.active && !same_ip(ip, session.ip);

	if (taken) {
		busy_event_locked(ip, now);
	}
	k_mutex_unlock(&lock);
	return taken;
}

int implab_web_login(const char *pin, const char *ip, char token[IMPLAB_WEB_TOKEN_TEXT])
{
	uint8_t raw[TOKEN_LEN];
	char by[8 + IMPLAB_WEB_IP_TEXT + 4];
	int ret;

	if (!implab_pin_is_set()) {
		return -ENOENT;
	}
	if (ip == NULL || strlen(ip) >= IMPLAB_WEB_IP_TEXT) {
		ip = "";
	}
	if (taken_by_other(ip)) {
		return -EBUSY; /* no PIN attempt while someone else uses the page */
	}
	snprintf(by, sizeof(by), "by=web ip=%s", ip);
	ret = implab_pin_check_by(pin, by);
	if (ret == -EBUSY) {
		return -EAGAIN;
	}
	if (ret != 0) {
		return ret;
	}
	if (psa_crypto_init() != PSA_SUCCESS || psa_generate_random(raw, sizeof(raw)) != PSA_SUCCESS) {
		return -EIO;
	}
	k_mutex_lock(&lock, K_FOREVER);
	if (session.active && !same_ip(ip, session.ip)) {
		/* another device logged in during the PIN check */
		k_mutex_unlock(&lock);
		memset(raw, 0, sizeof(raw));
		return -EBUSY;
	}
	end_locked("replaced"); /* the same device logged in again: its old session is gone */
	session.active = true;
	memcpy(session.token, raw, sizeof(raw));
	snprintf(session.ip, sizeof(session.ip), "%s", ip);
	session.since_ms = k_uptime_get();
	session.last_ms = session.since_ms;
	session.pin_generation = implab_pin_generation();
	implab_event_code(IMPLAB_EVENT_WEB_LOGIN, IMPLAB_SUCCESS_LOGIN, "ip=%s", ip);
	k_mutex_unlock(&lock);

	for (size_t i = 0; i < TOKEN_LEN; i++) {
		snprintf(&token[2 * i], 3, "%02x", raw[i]);
	}
	memset(raw, 0, sizeof(raw));
	return 0;
}

void implab_web_logout(const char *token)
{
	k_mutex_lock(&lock, K_FOREVER);
	if (is_session_token_locked(token)) {
		end_locked("user");
	}
	k_mutex_unlock(&lock);
}

void implab_web_end_session(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	end_locked("screen");
	k_mutex_unlock(&lock);
}

bool implab_web_session(char ip[IMPLAB_WEB_IP_TEXT], uint32_t *age_s, uint32_t *idle_s)
{
	k_mutex_lock(&lock, K_FOREVER);
	int64_t now = k_uptime_get();

	check_locked(now);
	bool active = session.active;

	if (active) {
		snprintf(ip, IMPLAB_WEB_IP_TEXT, "%s", session.ip);
		*age_s = (uint32_t)((now - session.since_ms) / 1000);
		*idle_s = (uint32_t)((now - session.last_ms) / 1000);
	}
	k_mutex_unlock(&lock);
	return active;
}
