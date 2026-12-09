/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The setup mode of Imp Nexus without a screen (lib/setup), and its status LED and button.
 *
 * BOOT (devicetree alias implab-setup-button) held for IMPLAB_SETUP_HOLD_MS at any time after the start starts the
 * setup mode: the own network implab-xxxx without a password (implab_wifi_setup()) and the settings of the local
 * page without a login (Wi-Fi and the PIN, not the card's files), for CONFIG_IMPLAB_SETUP_MINUTES. Physical access
 * counts as the owner's: this is also how access comes back after a forgotten PIN. The saved Wi-Fi settings stay as
 * they are until something is saved. It ends with Finish on the page (implab_setup_end()), after its time, or with a
 * restart (it is not kept). (On the ESP32, BOOT held during a reset starts the download mode instead.)
 *
 * Events, also in the security log: setup_started by=boot, setup_ended reason=saved|timeout.
 *
 * The status LED (alias implab-status-led): normal work 1 s on, 1 s off; on while BOOT is held; in the setup mode
 * two short flashes and a pause every second.
 *
 * implab_setup_tick() and implab_setup_led() are the logic, with the time given: tested on native_sim. The
 * thread started by implab_setup_start() calls them every IMPLAB_SETUP_TICK_MS with the button and sets the LED.
 */

#ifndef IMPLAB_SETUP_H_
#define IMPLAB_SETUP_H_

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

/** How long BOOT is held to start the setup mode (ms). */
#define IMPLAB_SETUP_HOLD_MS 5000

/** How often the thread reads the button and sets the LED (ms). */
#define IMPLAB_SETUP_TICK_MS 100

#if defined(CONFIG_IMPLAB_SETUP)

/** Start the thread of the button and the LED (after implab_config_init(), before Wi-Fi starts). @return 0. */
int implab_setup_start(void);

/** One step: @p pressed is the button now, @p now_ms the uptime. Starts or ends the setup mode. */
void implab_setup_tick(bool pressed, int64_t now_ms);

/** @return whether the LED is on at @p now_ms. */
bool implab_setup_led(int64_t now_ms);

/** @return true while the setup mode is on. */
bool implab_setup_active(void);

/** @return seconds left of the setup mode at @p now_ms (rounded up), 0 when it is off. */
uint32_t implab_setup_left_s(int64_t now_ms);

/** Finish (the page): the setup mode ends, setup_ended reason=saved. @return 0, or -EALREADY when it is off. */
int implab_setup_end(void);

#else

static inline int implab_setup_start(void)
{
	return -ENOTSUP;
}

static inline bool implab_setup_active(void)
{
	return false;
}

static inline uint32_t implab_setup_left_s(int64_t now_ms)
{
	(void)now_ms;
	return 0;
}

static inline int implab_setup_end(void)
{
	return -ENOTSUP;
}

#endif

#endif /* IMPLAB_SETUP_H_ */
