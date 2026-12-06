/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Login and the one session of the local page (lib/web). The login is the nexus's PIN, with the same
 * lock after wrong attempts as on the screen (include/implab/pin.h). After a login the browser keeps a
 * random token (a cookie); the session ends after CONFIG_IMPLAB_WEB_SESSION_IDLE_S without requests, on
 * logout, from the nexus's screen, or when the PIN changes.
 *
 * One session at a time: while it is in use, every other device is refused (event web_busy, at most once a
 * minute per address). The device of the session (same IP address) may log in again, e.g. after losing
 * its cookie, and takes the session over.
 *
 * Without a PIN the page is open (the user chose it on the screen, with a warning): every request is
 * allowed, there is no login and no session.
 *
 * Events: web_login ip=..., web_logout by=..., web_busy ip=..., and for a wrong PIN pin_wrong / pin_locked
 * with "by=web ip=..."; never the PIN or the token. Thread-safe; pure logic (no network), so it is tested
 * on native_sim.
 */

#ifndef IMPLAB_WEBSESSION_H_
#define IMPLAB_WEBSESSION_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** The session token: 32 random bytes as hex, and the end. */
#define IMPLAB_WEB_TOKEN_TEXT 65

/** An IPv4 address as text, and the end. */
#define IMPLAB_WEB_IP_TEXT 16

enum implab_web_access {
	IMPLAB_WEB_ALLOWED, /**< the session's token, or the page is open (no PIN) */
	IMPLAB_WEB_LOGIN,   /**< no session for this request: show the login */
	IMPLAB_WEB_BUSY,    /**< another device has the session: refused */
};

#if defined(CONFIG_IMPLAB_WEB_SESSION)

/**
 * May a request with @p token (from the cookie; NULL or "" if none) from @p ip go on? Keeps the session
 * alive when it is the session's token.
 */
enum implab_web_access implab_web_access(const char *token, const char *ip);

/**
 * Log in from @p ip with @p pin; the new token into @p token.
 * @retval 0       logged in (a session of the same address before is replaced)
 * @retval -EACCES wrong PIN
 * @retval -EAGAIN wrong PINs: wait (implab_pin_wait_s())
 * @retval -EBUSY  another device has the session (the PIN is not even tried)
 * @retval -ENOENT no PIN set: the page is open, there is nothing to log in to
 */
int implab_web_login(const char *pin, const char *ip, char token[IMPLAB_WEB_TOKEN_TEXT]);

/** End the session of @p token (the page's "Log out"); another token changes nothing. */
void implab_web_logout(const char *token);

/** End the session from the nexus's screen ("End session"). */
void implab_web_end_session(void);

/**
 * The session in use, for the screen: its address and seconds since the login and since the last
 * request. @return false if there is none.
 */
bool implab_web_session(char ip[IMPLAB_WEB_IP_TEXT], uint32_t *age_s, uint32_t *idle_s);
#else
/* No local page on this build (e.g. the screens on a PC): never a session. */
static inline void implab_web_end_session(void)
{
}
static inline bool implab_web_session(char ip[IMPLAB_WEB_IP_TEXT], uint32_t *age_s, uint32_t *idle_s)
{
	(void)ip;
	(void)age_s;
	(void)idle_s;
	return false;
}
#endif

#endif /* IMPLAB_WEBSESSION_H_ */
