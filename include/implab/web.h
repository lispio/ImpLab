/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The nexus's local page: the Zephyr HTTPS server on port CONFIG_IMPLAB_WEB_PORT (443), HTTP/1.1, one
 * connection at a time, with the nexus's own certificate (include/implab/webcert.h). It runs while the
 * setting is on (implab_config_web()), always with CONFIG_IMPLAB_WEB_ALWAYS_ON (no screen); with Wi-Fi off it
 * simply cannot be reached. The page itself
 * (lib/web/page.html) only calls the API (lib/web/api.c): the login with the PIN and the card's files.
 */

#ifndef IMPLAB_WEB_H_
#define IMPLAB_WEB_H_

#include <errno.h>
#include <stdbool.h>

#include <implab/config.h>

#if defined(CONFIG_IMPLAB_WEB)
/**
 * Start using the local page: @p firmware (e.g. "0.0.1-dev") is shown on it and must stay valid. Starts
 * the server if the setting is on. Call after implab_config_init().
 * @return 0, or a negative error (e.g. no certificate).
 */
int implab_web_init(const char *firmware);

/**
 * Start or stop the server as the setting says (after implab_config_set_web()). The first start makes the
 * certificate (takes a moment). @return 0 or a negative error.
 */
int implab_web_apply(void);

/** A new certificate (implab_webcert_renew()); the server restarts with it. @return 0 or a negative error. */
int implab_web_renew(void);

/** @return true while the server runs. */
bool implab_web_running(void);

/**
 * Switch the page on or off (the setting, then implab_web_apply()), with the event web_enabled
 * auth=pin|none or web_disabled. @return 0 or a negative error.
 */
int implab_web_set(bool on);

/** The firmware version given to implab_web_init() (shown on the page after the login). */
const char *implab_web_firmware(void);
#else
/* No local page on this build (e.g. the screens on a PC). */
static inline int implab_web_init(const char *firmware)
{
	(void)firmware;
	return -ENOTSUP;
}
static inline int implab_web_apply(void)
{
	return -ENOTSUP;
}
static inline int implab_web_renew(void)
{
	return -ENOTSUP;
}
static inline bool implab_web_running(void)
{
	return false;
}
static inline int implab_web_set(bool on)
{
	return implab_config_set_web(on);
}
#endif

#endif /* IMPLAB_WEB_H_ */
