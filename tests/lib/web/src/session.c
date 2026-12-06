/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Login and the one session of the local page (include/implab/websession.h): open without a PIN, the PIN
 * as the login with the screen's lock, one session (others refused, once a minute as an event), the same
 * device taking it over, logout, end from the screen, end when idle or when the PIN changes. Never the PIN
 * or the token in an event.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <implab/errors.h>
#include <implab/events.h>
#include <implab/pin.h>
#include <implab/websession.h>

#define PIN   "4829"
#define HERE  "192.168.0.23"
#define OTHER "192.168.0.40"

void *test_web_start(void);

static char token[IMPLAB_WEB_TOKEN_TEXT];

/* Take the waiting events; none may hold the PIN or the token. @return how many of @p code, last detail. */
/* The code of the event whose detail was taken last. */
static uint16_t last_result;

static int events_of(int code, char *detail, size_t size)
{
	struct implab_event_rec ev;
	int n = 0;

	while (implab_events_peek(&ev)) {
		zassert_is_null(strstr(ev.detail, PIN), "PIN in an event: %s", ev.detail);
		zassert_true(token[0] == '\0' || strstr(ev.detail, token) == NULL, "token in an event");
		if (ev.code == code) {
			n++;
			if (detail != NULL) {
				last_result = ev.result;
			strncpy(detail, ev.detail, size - 1);
				detail[size - 1] = '\0';
			}
		}
		implab_events_commit();
	}
	return n;
}

static void before(void *f)
{
	ARG_UNUSED(f);
	implab_web_end_session();
	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	token[0] = '\0';
	events_of(-1, NULL, 0);
}

ZTEST(implab_websession, test_open_without_pin)
{
	char ip[IMPLAB_WEB_IP_TEXT];
	uint32_t age, idle;

	zassert_equal(implab_web_access(NULL, OTHER), IMPLAB_WEB_ALLOWED, "no PIN: the page is open");
	zassert_equal(implab_web_login("1234", HERE, token), -ENOENT);
	zassert_false(implab_web_session(ip, &age, &idle));
}

ZTEST(implab_websession, test_login_and_one_session)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	char old[IMPLAB_WEB_TOKEN_TEXT];
	char ip[IMPLAB_WEB_IP_TEXT];
	uint32_t age, idle;

	zassert_ok(implab_pin_set(PIN));
	zassert_equal(implab_web_access(NULL, HERE), IMPLAB_WEB_LOGIN);

	/* A wrong PIN, with where it came from. */
	zassert_equal(implab_web_login("1111", HERE, token), -EACCES);
	zassert_equal(events_of(IMPLAB_EVENT_PIN_WRONG, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "attempt=1 by=web ip=" HERE);
	zassert_equal(last_result, IMPLAB_ERROR_PIN_WRONG);

	zassert_ok(implab_web_login(PIN, HERE, token));
	zassert_equal(strlen(token), IMPLAB_WEB_TOKEN_TEXT - 1);
	zassert_equal(events_of(IMPLAB_EVENT_WEB_LOGIN, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "ip=" HERE);
	zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_ALLOWED);
	zassert_equal(implab_web_access(NULL, HERE), IMPLAB_WEB_LOGIN, "the same device without its cookie");

	/* Another device: refused, the event once a minute, no PIN attempt. */
	zassert_equal(implab_web_access(NULL, OTHER), IMPLAB_WEB_BUSY);
	zassert_equal(implab_web_access(token, OTHER), IMPLAB_WEB_ALLOWED, "the token is the session");
	zassert_equal(implab_web_login(PIN, OTHER, old), -EBUSY);
	zassert_equal(implab_web_access(NULL, OTHER), IMPLAB_WEB_BUSY);
	zassert_equal(events_of(IMPLAB_EVENT_WEB_BUSY, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "ip=" OTHER);
	zassert_equal(events_of(IMPLAB_EVENT_PIN_WRONG, NULL, 0), 0);

	/* A token with one character changed is not the session. */
	strcpy(old, token);
	old[10] = old[10] == 'a' ? 'b' : 'a';
	zassert_equal(implab_web_access(old, OTHER), IMPLAB_WEB_BUSY);

	zassert_true(implab_web_session(ip, &age, &idle));
	zassert_str_equal(ip, HERE);

	/* The same device logs in again: the new token is the session, the old one not. */
	strcpy(old, token);
	zassert_ok(implab_web_login(PIN, HERE, token));
	zassert_false(strcmp(old, token) == 0);
	zassert_equal(events_of(IMPLAB_EVENT_WEB_LOGOUT, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "by=replaced");
	zassert_equal(implab_web_access(old, HERE), IMPLAB_WEB_LOGIN);
	zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_ALLOWED);

	/* Log out: only with the session's token. */
	implab_web_logout(old);
	zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_ALLOWED);
	implab_web_logout(token);
	zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_LOGIN);
	zassert_equal(events_of(IMPLAB_EVENT_WEB_LOGOUT, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "by=user");
	zassert_equal(implab_web_access(NULL, OTHER), IMPLAB_WEB_LOGIN, "free again");
}

ZTEST(implab_websession, test_session_ends_by_itself)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	zassert_ok(implab_pin_set(PIN));
	zassert_ok(implab_web_login(PIN, HERE, token));

	/* Requests keep it alive (CONFIG_IMPLAB_WEB_SESSION_IDLE_S = 2 in this test). */
	for (int i = 0; i < 3; i++) {
		k_msleep(1200);
		zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_ALLOWED);
	}
	k_msleep(2100);
	zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_LOGIN);
	zassert_equal(events_of(IMPLAB_EVENT_WEB_LOGOUT, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "by=timeout");

	/* A new PIN ends it at once. */
	zassert_ok(implab_web_login(PIN, HERE, token));
	zassert_ok(implab_pin_set("5555"));
	zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_LOGIN);
	zassert_equal(events_of(IMPLAB_EVENT_WEB_LOGOUT, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "by=pin");

	/* From the nexus's screen. */
	zassert_ok(implab_web_login("5555", HERE, token));
	implab_web_end_session();
	zassert_equal(implab_web_access(token, HERE), IMPLAB_WEB_LOGIN);
	zassert_equal(events_of(IMPLAB_EVENT_WEB_LOGOUT, detail, sizeof(detail)), 1);
	zassert_str_equal(detail, "by=screen");
}

ZTEST(implab_websession, test_wrong_pins_lock)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];

	zassert_ok(implab_pin_set(PIN));
	for (int i = 0; i < 3; i++) {
		zassert_equal(implab_web_login("1111", HERE, token), -EACCES);
	}
	zassert_equal(events_of(IMPLAB_EVENT_PIN_LOCKED, detail, sizeof(detail)), 1);
	zassert_not_null(strstr(detail, "by=web ip=" HERE), "%s", detail);
	zassert_equal(implab_web_login(PIN, HERE, token), -EAGAIN, "even the right PIN waits");
	zassert_true(implab_pin_wait_s() > 0);
}

ZTEST_SUITE(implab_websession, NULL, test_web_start, before, NULL, NULL);
