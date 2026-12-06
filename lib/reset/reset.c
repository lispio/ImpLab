/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Why the device started (see include/implab/reset.h).
 */

#include <stdbool.h>

#include <zephyr/drivers/hwinfo.h>

#include <implab/reset.h>

enum implab_reset implab_reset_from_cause(uint32_t cause)
{
	if (cause & RESET_WATCHDOG) {
		return IMPLAB_RESET_WATCHDOG;
	}
	if (cause & RESET_BROWNOUT) {
		return IMPLAB_RESET_BROWNOUT;
	}
	if (cause & (RESET_CPU_LOCKUP | RESET_HARDWARE)) {
		return IMPLAB_RESET_FAULT;
	}
	if (cause & RESET_SOFTWARE) {
		return IMPLAB_RESET_SOFTWARE;
	}
	if (cause & RESET_POR) {
		return IMPLAB_RESET_POWER_ON;
	}
	if (cause & RESET_PIN) {
		return IMPLAB_RESET_PIN;
	}
	return cause != 0 ? IMPLAB_RESET_OTHER : IMPLAB_RESET_UNKNOWN;
}

enum implab_reset implab_reset_reason(void)
{
	static bool read;
	static enum implab_reset reason;
	uint32_t cause = 0;

	if (!read) {
		read = true;
		reason = hwinfo_get_reset_cause(&cause) == 0 ? implab_reset_from_cause(cause) : IMPLAB_RESET_UNKNOWN;
		(void)hwinfo_clear_reset_cause();
	}
	return reason;
}

const char *implab_reset_name(enum implab_reset reason)
{
	static const char *const names[] = {
		[IMPLAB_RESET_UNKNOWN] = "unknown",   [IMPLAB_RESET_POWER_ON] = "power_on",
		[IMPLAB_RESET_PIN] = "reset_pin",     [IMPLAB_RESET_SOFTWARE] = "software",
		[IMPLAB_RESET_WATCHDOG] = "watchdog", [IMPLAB_RESET_FAULT] = "fault",
		[IMPLAB_RESET_BROWNOUT] = "brownout", [IMPLAB_RESET_OTHER] = "other",
	};

	return (unsigned int)reason < sizeof(names) / sizeof(names[0]) ? names[reason] : "unknown";
}
