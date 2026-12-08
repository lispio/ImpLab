/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The setup mode, the status LED and the button of Imp Nexus without a screen (see include/implab/setup.h).
 * The logic takes the time as given (tested on native_sim); a small thread reads the button and sets the LED.
 */

#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <implab/config.h>
#include <implab/events.h>
#include <implab/setup.h>
#include <implab/wifi.h>

LOG_MODULE_REGISTER(implab_setup, LOG_LEVEL_INF);

#define NOT_HELD    (-1)
#define SETUP_MS    ((int64_t)CONFIG_IMPLAB_SETUP_MINUTES * 60 * 1000)
/* The setup pattern: on 0-100 ms and 200-300 ms of every second. */
#define FLASH_MS    100
#define STACK_SIZE  2048 /* an audit event writes the security log in flash from this thread */

static K_MUTEX_DEFINE(lock);
static int64_t held_since = NOT_HELD; /* uptime when the button was pressed, or NOT_HELD */
static bool active;
static int64_t until_ms;

/* With the lock held. */
static void end_locked(const char *reason)
{
	active = false;
	implab_event(IMPLAB_EVENT_SETUP_ENDED, "reason=%s", reason);
	implab_wifi_setup(false); /* the saved settings apply again */
}

void implab_setup_tick(bool pressed, int64_t now_ms)
{
	k_mutex_lock(&lock, K_FOREVER);
	if (active) {
		held_since = NOT_HELD; /* the button does nothing while the setup mode is on */
		if (now_ms >= until_ms) {
			end_locked("timeout");
		}
	} else if (pressed && held_since == NOT_HELD) {
		held_since = now_ms;
		LOG_INF("BOOT pressed: hold it %d s for the setup mode", IMPLAB_SETUP_HOLD_MS / 1000);
	} else if (pressed && now_ms - held_since >= IMPLAB_SETUP_HOLD_MS) {
		held_since = NOT_HELD;
		active = true;
		until_ms = now_ms + SETUP_MS;
		implab_event(IMPLAB_EVENT_SETUP_STARTED, "by=boot");
		/* Never the network's name in the log (it is the device's). */
		LOG_INF("setup mode for %d min: an open network, the page at https://" IMPLAB_WIFI_AP_ADDRESS "/",
			CONFIG_IMPLAB_SETUP_MINUTES);
		implab_wifi_setup(true);
	} else if (!pressed && held_since != NOT_HELD) {
		held_since = NOT_HELD;
		LOG_INF("BOOT released, nothing changed");
	}
	k_mutex_unlock(&lock);
}

bool implab_setup_led(int64_t now_ms)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool on;

	if (active) {
		int64_t t = now_ms % 1000;

		on = t < FLASH_MS || (t >= 2 * FLASH_MS && t < 3 * FLASH_MS);
	} else if (held_since != NOT_HELD) {
		on = true;
	} else {
		on = (now_ms / 1000) % 2 == 1; /* 1 s on, 1 s off */
	}
	k_mutex_unlock(&lock);
	return on;
}

bool implab_setup_active(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool on = active;

	k_mutex_unlock(&lock);
	return on;
}

uint32_t implab_setup_left_s(int64_t now_ms)
{
	k_mutex_lock(&lock, K_FOREVER);
	int64_t left = active ? until_ms - now_ms : 0;

	k_mutex_unlock(&lock);
	return left > 0 ? (uint32_t)((left + 999) / 1000) : 0;
}

int implab_setup_end(void)
{
	int err = -EALREADY;

	k_mutex_lock(&lock, K_FOREVER);
	if (active) {
		end_locked("saved");
		err = 0;
	}
	k_mutex_unlock(&lock);
	return err;
}

/* ---- the thread: the button and the LED ---- */

#if DT_HAS_ALIAS(implab_setup_button)
static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(DT_ALIAS(implab_setup_button), gpios);
#endif
#if DT_HAS_ALIAS(implab_status_led)
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(implab_status_led), gpios);
#endif

static void panel_thread(void *a, void *b, void *c)
{
	bool button_ok = false;
	bool led_ok = false;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
#if DT_HAS_ALIAS(implab_setup_button)
	button_ok = gpio_is_ready_dt(&button) && gpio_pin_configure_dt(&button, GPIO_INPUT) == 0;
#endif
#if DT_HAS_ALIAS(implab_status_led)
	led_ok = gpio_is_ready_dt(&led) && gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE) == 0;
#endif
	if (!button_ok) {
		LOG_ERR("no setup button: the setup mode cannot start");
	}
	for (;;) {
		bool pressed = false;
		int64_t now = k_uptime_get();

#if DT_HAS_ALIAS(implab_setup_button)
		pressed = button_ok && gpio_pin_get_dt(&button) == 1;
#endif
		implab_setup_tick(pressed, now);
#if DT_HAS_ALIAS(implab_status_led)
		if (led_ok) {
			gpio_pin_set_dt(&led, implab_setup_led(now) ? 1 : 0);
		}
#else
		ARG_UNUSED(led_ok);
#endif
		k_msleep(IMPLAB_SETUP_TICK_MS);
	}
}

K_THREAD_DEFINE(implab_setup_panel, STACK_SIZE, panel_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(10), 0,
		SYS_FOREVER_MS);

int implab_setup_start(void)
{
	if (implab_config_wifi_mode() == IMPLAB_WIFI_MODE_OFF) {
		LOG_INF("Wi-Fi off: hold BOOT %d s for the setup mode", IMPLAB_SETUP_HOLD_MS / 1000);
	}
	k_thread_start(implab_setup_panel);
	return 0;
}
