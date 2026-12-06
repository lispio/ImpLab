/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Antenna switch of the Seeed XIAO ESP32-C6 (devicetree node rf_switch, "seeed,xiao-gpio-rf-switch"):
 * powers the switch and selects the built-in antenna at start.
 *
 * Zephyr's board code sets the switch only when the external antenna is chosen
 * (CONFIG_XIAO_ESP32C6_EXT_ANTENNA). Otherwise the two pins are not set at all and the radio barely
 * reaches the antenna: node stage board test, two boards side by side, RSSI -91 dBm and 12 % lost
 * messages. The Arduino core for this board sets the same pins at start.
 */

#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>

#define RF_SWITCH DT_NODELABEL(rf_switch)

static int rf_switch_init(void)
{
	const struct gpio_dt_spec enable = GPIO_DT_SPEC_GET(RF_SWITCH, enable_gpios);
	const struct gpio_dt_spec select = GPIO_DT_SPEC_GET(RF_SWITCH, select_gpios);

	if (!gpio_is_ready_dt(&enable) || !gpio_is_ready_dt(&select)) {
		return -ENODEV;
	}
	gpio_pin_configure_dt(&enable, GPIO_OUTPUT_ACTIVE);
	/* Inactive: the built-in antenna. */
	return gpio_pin_configure_dt(&select, GPIO_OUTPUT_INACTIVE);
}

/* Before Wi-Fi and Bluetooth start (they are initialised later, at POST_KERNEL with higher numbers). */
SYS_INIT(rf_switch_init, POST_KERNEL, 0);
