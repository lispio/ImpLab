/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Warnings of a quantity (doc/devices.en.md, "Warnings"): the value above or below a threshold set by the
 * user. Logic only: the rules are kept with the node (include/implab/nodes.h), the nexus checks every new
 * value with implab_warning_check().
 *
 * - Above: begins when the value is above the threshold (strictly), ends when it is below the threshold
 *   minus the hysteresis (e.g. above 25.0 with hysteresis 0.5: ends below 24.5), so a value moving around
 *   the threshold does not switch the warning on and off.
 * - Below: the same the other way round (begins below the threshold, ends above it plus the hysteresis).
 * - Delay: the condition must last that long (seen in every value meanwhile) before the warning begins,
 *   so a short spike does not warn. Checked at each new value, so in steps of the report interval.
 * - Values, thresholds and hysteresis are scaled integers with the decimals of the quantity (lib/value).
 * - Warnings only inform; they never start anything.
 */

#ifndef IMPLAB_WARNINGS_H_
#define IMPLAB_WARNINGS_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The rule of one quantity. All off by default (zeroed). */
struct implab_warning_rule {
	bool above_on;
	bool below_on;
	uint16_t delay_s;   /**< the condition must last this long, 0 = at once */
	int32_t above;      /**< scaled integer */
	int32_t below;      /**< scaled integer */
	int32_t hysteresis; /**< scaled integer, >= 0 */
};

/** The longest delay the user may set, seconds: the same on the screen and the page. */
#define IMPLAB_WARNING_DELAY_MAX 3600

enum implab_warning_kind {
	IMPLAB_WARNING_ABOVE,
	IMPLAB_WARNING_BELOW,
};

/** Where one warning (one quantity, one kind) is; zeroed = idle. */
struct implab_warning_track {
	uint8_t phase;    /**< idle, pending (the delay runs) or active */
	int64_t since_ms; /**< when the phase began */
};

enum implab_warning_change {
	IMPLAB_WARNING_NONE,
	IMPLAB_WARNING_BEGAN,
	IMPLAB_WARNING_ENDED,
};

/**
 * Check a new @p value of a quantity at @p now_ms against @p kind of its @p rule and move @p track on. A
 * rule switched off while its warning is active ends it.
 * @return whether the warning began or ended now.
 */
enum implab_warning_change implab_warning_check(const struct implab_warning_rule *rule,
						 enum implab_warning_kind kind, int32_t value, int64_t now_ms,
						 struct implab_warning_track *track);

/** @return true if the warning of @p track is active. */
bool implab_warning_active(const struct implab_warning_track *track);

/** @return true if @p rule can be used: hysteresis >= 0 and, with both on, below < above. */
bool implab_warning_rule_is_valid(const struct implab_warning_rule *rule);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_WARNINGS_H_ */
