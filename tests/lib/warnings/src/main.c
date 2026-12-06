/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Warnings of a quantity (include/implab/warnings.h): above and below a threshold, the hysteresis, the
 * delay, a short spike, a rule switched off, and the check of a rule. Values with 1 decimal (251 = 25.1).
 */

#include <stdint.h>

#include <zephyr/ztest.h>

#include <implab/warnings.h>

#define S(seconds) ((int64_t)(seconds) * 1000)

ZTEST(implab_warnings, test_above_with_hysteresis)
{
	const struct implab_warning_rule r = {.above_on = true, .above = 250, .hysteresis = 5};
	struct implab_warning_track t = {0};

	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 250, S(0), &t), IMPLAB_WARNING_NONE,
		      "at the threshold: not above");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 251, S(10), &t), IMPLAB_WARNING_BEGAN);
	zassert_true(implab_warning_active(&t));
	zassert_equal(t.since_ms, S(10), "since it began");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 252, S(20), &t), IMPLAB_WARNING_NONE,
		      "goes on");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 246, S(30), &t), IMPLAB_WARNING_NONE,
		      "below the threshold but within the hysteresis: still on");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 245, S(40), &t), IMPLAB_WARNING_NONE,
		      "exactly threshold - hysteresis: still on");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 244, S(50), &t), IMPLAB_WARNING_ENDED);
	zassert_false(implab_warning_active(&t));
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 249, S(60), &t), IMPLAB_WARNING_NONE,
		      "below again: nothing new");
}

ZTEST(implab_warnings, test_below_with_hysteresis)
{
	const struct implab_warning_rule r = {.below_on = true, .below = -50, .hysteresis = 10};
	struct implab_warning_track t = {0};

	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_BELOW, -51, S(0), &t), IMPLAB_WARNING_BEGAN,
		      "negative thresholds too");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_BELOW, -45, S(10), &t), IMPLAB_WARNING_NONE,
		      "within the hysteresis");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_BELOW, -39, S(20), &t), IMPLAB_WARNING_ENDED);
	/* The other kind of the same rule is off: never a warning. */
	struct implab_warning_track other = {0};

	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 1000, S(30), &other), IMPLAB_WARNING_NONE);
}

ZTEST(implab_warnings, test_delay_and_short_spike)
{
	const struct implab_warning_rule r = {.above_on = true, .above = 250, .delay_s = 60};
	struct implab_warning_track t = {0};

	/* A spike shorter than the delay: no warning. */
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 260, S(0), &t), IMPLAB_WARNING_NONE);
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 260, S(30), &t), IMPLAB_WARNING_NONE);
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 240, S(50), &t), IMPLAB_WARNING_NONE);
	zassert_false(implab_warning_active(&t));
	/* Long enough: begins at the first value after the delay, counted from the first value above. */
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 260, S(100), &t), IMPLAB_WARNING_NONE);
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 260, S(150), &t), IMPLAB_WARNING_NONE);
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 260, S(160), &t), IMPLAB_WARNING_BEGAN);
	zassert_equal(t.since_ms, S(160));
	/* The delay is only for the beginning; it ends at once. */
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 240, S(170), &t), IMPLAB_WARNING_ENDED);
}

ZTEST(implab_warnings, test_rule_switched_off)
{
	struct implab_warning_rule r = {.above_on = true, .above = 250};
	struct implab_warning_track t = {0};

	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 300, S(0), &t), IMPLAB_WARNING_BEGAN);
	r.above_on = false;
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 300, S(10), &t), IMPLAB_WARNING_ENDED,
		      "switched off while on: it ends");
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 300, S(20), &t), IMPLAB_WARNING_NONE);
}

ZTEST(implab_warnings, test_extreme_values)
{
	const struct implab_warning_rule r = {.above_on = true, .above = INT32_MIN + 1, .hysteresis = INT32_MAX};
	struct implab_warning_track t = {0};

	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, 0, S(0), &t), IMPLAB_WARNING_BEGAN);
	zassert_equal(implab_warning_check(&r, IMPLAB_WARNING_ABOVE, INT32_MIN, S(1), &t), IMPLAB_WARNING_NONE,
		      "threshold - hysteresis below INT32_MIN: no overflow, stays on");
}

ZTEST(implab_warnings, test_rule_is_valid)
{
	zassert_true(implab_warning_rule_is_valid(&(struct implab_warning_rule){0}), "all off");
	zassert_true(implab_warning_rule_is_valid(
		&(struct implab_warning_rule){.above_on = true, .below_on = true, .above = 300, .below = 100}));
	zassert_false(implab_warning_rule_is_valid(
		&(struct implab_warning_rule){.above_on = true, .below_on = true, .above = 100, .below = 100}),
		      "below must be under above");
	zassert_false(implab_warning_rule_is_valid(&(struct implab_warning_rule){.hysteresis = -1}));
	zassert_false(implab_warning_rule_is_valid(NULL));
}

ZTEST_SUITE(implab_warnings, NULL, NULL, NULL, NULL, NULL);
