/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Warnings of a quantity (see include/implab/warnings.h).
 */

#include <stddef.h>

#include <implab/warnings.h>

enum phase {
	IDLE,
	PENDING, /* the condition holds, the delay runs */
	ACTIVE,
};

bool implab_warning_active(const struct implab_warning_track *track)
{
	return track->phase == ACTIVE;
}

bool implab_warning_rule_is_valid(const struct implab_warning_rule *rule)
{
	return rule != NULL && rule->hysteresis >= 0 && !(rule->above_on && rule->below_on && rule->below >= rule->above);
}

enum implab_warning_change implab_warning_check(const struct implab_warning_rule *rule,
						 enum implab_warning_kind kind, int32_t value, int64_t now_ms,
						 struct implab_warning_track *track)
{
	bool above = kind == IMPLAB_WARNING_ABOVE;
	bool on = above ? rule->above_on : rule->below_on;
	int64_t threshold = above ? rule->above : rule->below;
	/* 64 bits: a threshold near the int32 limits with a hysteresis does not overflow. */
	bool beyond = above ? value > threshold : value < threshold;
	bool back = above ? value < threshold - rule->hysteresis : value > threshold + rule->hysteresis;

	if (!on) {
		bool was = track->phase == ACTIVE;

		*track = (struct implab_warning_track){0};
		return was ? IMPLAB_WARNING_ENDED : IMPLAB_WARNING_NONE;
	}
	switch (track->phase) {
	case IDLE:
		if (beyond) {
			track->since_ms = now_ms;
			track->phase = rule->delay_s == 0 ? ACTIVE : PENDING;
			return track->phase == ACTIVE ? IMPLAB_WARNING_BEGAN : IMPLAB_WARNING_NONE;
		}
		return IMPLAB_WARNING_NONE;
	case PENDING:
		if (!beyond) {
			track->phase = IDLE; /* a short spike: no warning */
		} else if (now_ms - track->since_ms >= (int64_t)rule->delay_s * 1000) {
			track->phase = ACTIVE;
			track->since_ms = now_ms;
			return IMPLAB_WARNING_BEGAN;
		}
		return IMPLAB_WARNING_NONE;
	default:
		if (back) {
			*track = (struct implab_warning_track){.since_ms = now_ms};
			return IMPLAB_WARNING_ENDED;
		}
		return IMPLAB_WARNING_NONE;
	}
}
