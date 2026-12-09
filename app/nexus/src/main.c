/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Imp Lab nexus: assembles the parts (doc/firmware.en.md, "Code structure").
 *
 * Logs the firmware version and hw_id, starts the clock (optional RTC), the SD card thread (lib/storage)
 * and the device state readings (lib/sysmon), shows the screens (ui/; not in the build without a screen,
 * headless.conf) and blinks the status LED (without a screen lib/setup does, with the setup mode). Board features
 * come from devicetree, not from board names in the code (doc/firmware.en.md, "Portability across boards").
 */

#include <stdint.h>
#include <stdio.h>

#include <zephyr/app_version.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "budget_probe.h"
#include "implab_build_id.h"

#include <implab/clock.h>
#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/reset.h>
#include <implab/setup.h>
#include <implab/nodes_ble.h>
#include <implab/storage.h>
#include <implab/sysmon.h>
#include <implab/ui.h>
#include <implab/web.h>
#include <implab/wifi.h>

LOG_MODULE_REGISTER(implab_nexus, LOG_LEVEL_INF);

#define TICK_MS             250 /* screen refresh; the seconds on the clock change on time */
#define TICKS_PER_SECOND    (1000 / TICK_MS)
#define MEMORY_REPORT_AFTER 5 /* seconds after start */

#if DT_HAS_ALIAS(implab_status_led)
static const struct gpio_dt_spec status_led = GPIO_DT_SPEC_GET(DT_ALIAS(implab_status_led), gpios);
#endif

/* hw_id as a hex string; "unknown" if the board does not provide it. */
static void get_hw_id(char *hex, size_t len)
{
	uint8_t id[16];
	ssize_t n = hwinfo_get_device_id(id, sizeof(id));

	if (n <= 0) {
		/* Fallback to the network MAC address is planned (doc/firmware.en.md). */
		snprintf(hex, len, "unknown");
		return;
	}
	bin2hex(id, n, hex, len);
}

/*
 * The code of the boot event for the reason of this start (lib/reset): a restart by the watchdog, after a fault or on
 * low voltage points to a problem (E4501, E4502, E4503); the others are S0000.
 */
static uint16_t reset_code(enum implab_reset reason)
{
	switch (reason) {
	case IMPLAB_RESET_WATCHDOG:
		return IMPLAB_ERROR_RESET_WATCHDOG;
	case IMPLAB_RESET_FAULT:
		return IMPLAB_ERROR_RESET_FAULT;
	case IMPLAB_RESET_BROWNOUT:
		return IMPLAB_ERROR_RESET_BROWNOUT;
	default:
		return IMPLAB_SUCCESS;
	}
}

static int status_led_init(void)
{
#if DT_HAS_ALIAS(implab_status_led)
	if (!gpio_is_ready_dt(&status_led)) {
		LOG_ERR("status LED not ready");
		return -ENODEV;
	}
	return gpio_pin_configure_dt(&status_led, GPIO_OUTPUT_INACTIVE);
#else
	LOG_INF("no status LED on this board");
	return -ENOTSUP;
#endif
}

static void status_led_toggle(void)
{
#if DT_HAS_ALIAS(implab_status_led)
	gpio_pin_toggle_dt(&status_led);
#endif
}

int main(void)
{
	/* static: the UI keeps a pointer to it (Info screen) */
	static char hw_id[2 * 16 + 1];
#if defined(CONFIG_IMPLAB_UI)
	static const struct implab_ui_info info = {APP_VERSION_STRING, IMPLAB_BUILD_ID, hw_id};
#endif

	get_hw_id(hw_id, sizeof(hw_id));
	LOG_INF("Imp Nexus %s (build %s)", APP_VERSION_STRING, IMPLAB_BUILD_ID);
	LOG_INF("hw_id: %s", hw_id);

	/* With the setup mode the LED belongs to its thread (its patterns, include/implab/setup.h). */
	bool led = !IS_ENABLED(CONFIG_IMPLAB_SETUP) && status_led_init() == 0;

	/* Memory budget probe: only in the build-only scenario, never runs (budget_probe.c). */
	budget_probe();

	implab_clock_init();
	/* Every start is an event, so the log shows where an uptime (and readings with flag U) begins. */
	enum implab_reset reason = implab_reset_reason();

	implab_event_code(IMPLAB_EVENT_BOOT, reset_code(reason), "reset=%s fw=%s build=%s", implab_reset_name(reason),
			  APP_VERSION_STRING, IMPLAB_BUILD_ID);
	/* Settings before the card and the screen: the nexus name goes into the readings. */
	implab_config_init();

#if defined(CONFIG_IMPLAB_STORAGE_CARD) && defined(CONFIG_IMPLAB_UI)
	/*
	 * The SD card shares the SPI bus with the display: drawing is paused only while a card is started
	 * (lib/storage/card.c).
	 */
	implab_storage_start(implab_ui_pause, implab_ui_resume);
#elif defined(CONFIG_IMPLAB_STORAGE_CARD)
	/* Without a screen the card reader is alone on its SPI bus: nothing to pause. */
	implab_storage_start(NULL, NULL);
#endif
#if defined(CONFIG_IMPLAB_SYSMON)
	implab_sysmon_start();
#endif

#if defined(CONFIG_IMPLAB_UI)
	implab_ui_init(&info);
#endif
#if defined(CONFIG_IMPLAB_NODES_BLE)
	/* Listening for nodes (needs the settings: the known nodes and their keys). */
	implab_nodes_ble_start();
#endif
#if defined(CONFIG_IMPLAB_SETUP)
	/* Without a screen: BOOT held 5 s opens the setup mode; the LED. Before Wi-Fi, which it may override. */
	implab_setup_start();
#endif
#if defined(CONFIG_IMPLAB_WIFI)
	/* After the screen: connecting takes seconds and is shown in the status bar. */
	implab_wifi_start();
#endif
#if defined(CONFIG_IMPLAB_WEB)
	/* The local page, if switched on (reachable once Wi-Fi is connected). */
	implab_web_init(APP_VERSION_STRING);
#endif

	for (uint32_t tick = 1;; tick++) {
		k_msleep(TICK_MS);
#if defined(CONFIG_IMPLAB_UI)
		implab_ui_tick();
#endif
		if (tick % TICKS_PER_SECOND != 0) {
			continue;
		}
		uint32_t seconds = tick / TICKS_PER_SECOND;

		if (led) {
			status_led_toggle();
		}

#if defined(CONFIG_IMPLAB_UI)
		if (seconds == MEMORY_REPORT_AFTER) {
			implab_ui_log_memory();
		}
#else
		ARG_UNUSED(seconds);
#endif
	}

	return 0;
}
