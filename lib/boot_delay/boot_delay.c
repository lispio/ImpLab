/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Optional delay before the application starts (CONFIG_IMPLAB_BOOT_DELAY_MS), see Kconfig.
 */

#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

static int implab_boot_delay(void)
{
	printk("Imp Lab: boot delay %d ms\n", CONFIG_IMPLAB_BOOT_DELAY_MS);
	k_busy_wait(CONFIG_IMPLAB_BOOT_DELAY_MS * USEC_PER_MSEC);
	return 0;
}

SYS_INIT(implab_boot_delay, APPLICATION, 0);
