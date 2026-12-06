/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Why the device started (the nexus's boot event, a node's start event): the reset cause of Zephyr's hwinfo as one
 * of a few reasons, the same on every board. A restart by the watchdog, after a fault or on low voltage points to a
 * problem: the nexus gives E4501-E4503, a node E2501-E2503 (include/implab/errors.h); the others are ordinary.
 */

#ifndef IMPLAB_RESET_H_
#define IMPLAB_RESET_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The reasons, also the argument of a node's start event (keep the numbers: they go over the air). */
enum implab_reset {
	IMPLAB_RESET_UNKNOWN = 0, /**< not known (e.g. a reset over USB on the ESP32: hwinfo has no cause for it) */
	IMPLAB_RESET_POWER_ON = 1,
	IMPLAB_RESET_PIN = 2,      /**< the reset button or line */
	IMPLAB_RESET_SOFTWARE = 3, /**< sys_reboot(), e.g. after "forget" */
	IMPLAB_RESET_WATCHDOG = 4,
	IMPLAB_RESET_FAULT = 5,    /**< a CPU lockup or a hardware fault */
	IMPLAB_RESET_BROWNOUT = 6, /**< too low supply voltage */
	IMPLAB_RESET_OTHER = 7,
};

/** The reason for the reset cause bits of hwinfo (RESET_*); the problems first when there are several. */
enum implab_reset implab_reset_from_cause(uint32_t cause);

/** The reason of this start (read once and cleared on the first call; then the same again). */
enum implab_reset implab_reset_reason(void);

/** "watchdog", "power_on", ... for logs and events. */
const char *implab_reset_name(enum implab_reset reason);

/** @return true for a reason that points to a problem (watchdog, fault, brownout). */
static inline int implab_reset_is_problem(enum implab_reset reason)
{
	return reason == IMPLAB_RESET_WATCHDOG || reason == IMPLAB_RESET_FAULT || reason == IMPLAB_RESET_BROWNOUT;
}

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_RESET_H_ */
