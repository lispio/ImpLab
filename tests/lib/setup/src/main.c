/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The setup mode (include/implab/setup.h): BOOT held 5 s starts it, released earlier nothing; it ends with Finish
 * or after CONFIG_IMPLAB_SETUP_MINUTES, with its events; the button does nothing while it is on; the LED patterns.
 * The time is given to the logic, so the test does not wait.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <implab/events.h>
#include <implab/setup.h>

#define SETUP_MS ((int64_t)CONFIG_IMPLAB_SETUP_MINUTES * 60 * 1000)
#define T0       1000000 /* a whole second: the LED patterns start with it */

/* The events since the last call: their number; the last one in @p last. */
static int events(struct implab_event_rec *last)
{
	int n = 0;

	while (implab_events_peek(last)) {
		implab_events_commit();
		n++;
	}
	return n;
}

static void hold(int64_t from, int64_t to)
{
	for (int64_t t = from; t <= to; t += IMPLAB_SETUP_TICK_MS) {
		implab_setup_tick(true, t);
	}
}

/* Each test starts with the setup mode off and no events waiting. */
static void before(void *f)
{
	struct implab_event_rec ev;

	ARG_UNUSED(f);
	implab_setup_tick(false, 0);
	(void)implab_setup_end();
	events(&ev);
}

ZTEST(implab_setup, test_hold_5_s_starts)
{
	struct implab_event_rec ev;

	hold(T0, T0 + IMPLAB_SETUP_HOLD_MS - IMPLAB_SETUP_TICK_MS);
	zassert_false(implab_setup_active(), "not before 5 s");
	zassert_equal(events(&ev), 0);
	implab_setup_tick(true, T0 + IMPLAB_SETUP_HOLD_MS);
	zassert_true(implab_setup_active());
	zassert_equal(events(&ev), 1);
	zassert_equal(ev.code, IMPLAB_EVENT_SETUP_STARTED);
	zassert_str_equal(ev.detail, "by=boot");
	zassert_true(implab_event_is_audit(IMPLAB_EVENT_SETUP_STARTED), "in the security log");
	zassert_equal(implab_setup_left_s(T0 + IMPLAB_SETUP_HOLD_MS), CONFIG_IMPLAB_SETUP_MINUTES * 60);
	zassert_equal(implab_setup_left_s(T0 + IMPLAB_SETUP_HOLD_MS + 1), CONFIG_IMPLAB_SETUP_MINUTES * 60,
		      "rounded up");
}

ZTEST(implab_setup, test_released_early_nothing)
{
	struct implab_event_rec ev;

	hold(T0, T0 + 3000);
	implab_setup_tick(false, T0 + 3100);
	implab_setup_tick(true, T0 + 3200); /* pressed again: the 5 s count from here */
	implab_setup_tick(true, T0 + 3200 + IMPLAB_SETUP_HOLD_MS - IMPLAB_SETUP_TICK_MS);
	zassert_false(implab_setup_active());
	zassert_equal(events(&ev), 0);
	zassert_equal(implab_setup_left_s(T0 + 4000), 0);
	zassert_equal(implab_setup_end(), -EALREADY, "Finish without the setup mode");
}

ZTEST(implab_setup, test_ends_after_its_time)
{
	struct implab_event_rec ev;
	const int64_t start = T0 + IMPLAB_SETUP_HOLD_MS;

	hold(T0, start);
	events(&ev);
	implab_setup_tick(false, start + SETUP_MS - 1);
	zassert_true(implab_setup_active());
	zassert_equal(implab_setup_left_s(start + SETUP_MS - 1), 1);
	implab_setup_tick(false, start + SETUP_MS);
	zassert_false(implab_setup_active());
	zassert_equal(events(&ev), 1);
	zassert_equal(ev.code, IMPLAB_EVENT_SETUP_ENDED);
	zassert_str_equal(ev.detail, "reason=timeout");
	zassert_true(implab_event_is_audit(IMPLAB_EVENT_SETUP_ENDED));
	zassert_equal(implab_setup_left_s(start + SETUP_MS), 0);
}

ZTEST(implab_setup, test_finish)
{
	struct implab_event_rec ev;

	hold(T0, T0 + IMPLAB_SETUP_HOLD_MS);
	events(&ev);
	zassert_ok(implab_setup_end());
	zassert_false(implab_setup_active());
	zassert_equal(events(&ev), 1);
	zassert_equal(ev.code, IMPLAB_EVENT_SETUP_ENDED);
	zassert_str_equal(ev.detail, "reason=saved");
	zassert_equal(implab_setup_end(), -EALREADY, "once");
	zassert_equal(events(&ev), 0);
}

ZTEST(implab_setup, test_button_does_nothing_while_on)
{
	struct implab_event_rec ev;
	const int64_t start = T0 + IMPLAB_SETUP_HOLD_MS;

	hold(T0, start);
	events(&ev);
	/* Held on and on: no second start, the end stays where it was. */
	hold(start + IMPLAB_SETUP_TICK_MS, start + 2 * IMPLAB_SETUP_HOLD_MS);
	implab_setup_tick(false, start + 2 * IMPLAB_SETUP_HOLD_MS + IMPLAB_SETUP_TICK_MS);
	zassert_true(implab_setup_active());
	zassert_equal(events(&ev), 0);
	zassert_equal(implab_setup_left_s(start), CONFIG_IMPLAB_SETUP_MINUTES * 60);
	zassert_false(implab_setup_led(start + 2 * IMPLAB_SETUP_HOLD_MS + 500), "the setup pattern, not on");
}

ZTEST(implab_setup, test_led_patterns)
{
	/* Normal work: 1 s off, 1 s on. */
	zassert_false(implab_setup_led(T0));
	zassert_false(implab_setup_led(T0 + 999));
	zassert_true(implab_setup_led(T0 + 1000));
	zassert_true(implab_setup_led(T0 + 1999));
	zassert_false(implab_setup_led(T0 + 2000));

	/* BOOT held: on. */
	implab_setup_tick(true, T0);
	zassert_true(implab_setup_led(T0));
	zassert_true(implab_setup_led(T0 + 500));

	/* The setup mode: two short flashes and a pause every second. */
	hold(T0, T0 + IMPLAB_SETUP_HOLD_MS);
	zassert_true(implab_setup_active());
	const int64_t s = T0 + 10000;
	const bool want[10] = {true, false, true, false, false, false, false, false, false, false};

	for (int i = 0; i < 10; i++) {
		zassert_equal(implab_setup_led(s + i * 100), want[i], "at %d ms", i * 100);
		zassert_equal(implab_setup_led(s + i * 100 + 99), want[i], "at %d ms", i * 100 + 99);
	}
}

ZTEST_SUITE(implab_setup, NULL, NULL, before, NULL, NULL);
