/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The node's queue of events (include/implab/node_events.h): the highest priority first, at most 4 of one priority
 * in a message, the oldest first; with a full queue the oldest of the lowest priority makes room, critical ones
 * stay. And the reason of a start (include/implab/reset.h), the argument of a node's start event.
 */

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/ztest.h>

#include <implab/errors.h>
#include <implab/node_events.h>
#include <implab/reset.h>

static void before(void *f)
{
	ARG_UNUSED(f);
	implab_node_events_clear();
}

ZTEST(implab_node_events, test_1_highest_priority_first)
{
	struct implab_imptalk_events e;

	zassert_equal(implab_node_events_peek(&e, 0), 0, "empty");
	zassert_true(implab_node_events_add(IMPLAB_SUCCESS_LINK_REPORT, 0, 1, IMPLAB_IMPTALK_PRIORITY_NORMAL, 1000));
	zassert_true(implab_node_events_add(IMPLAB_SUCCESS_NODE_STARTED, 0, 1, IMPLAB_IMPTALK_PRIORITY_HIGH, 2000));
	zassert_true(implab_node_events_add(IMPLAB_ERROR_NODE_TOO_HOT, 0, 760, IMPLAB_IMPTALK_PRIORITY_CRITICAL, 5000));

	zassert_equal(implab_node_events_peek(&e, 7000), 1);
	zassert_equal(e.priority, IMPLAB_IMPTALK_PRIORITY_CRITICAL);
	zassert_equal(e.events[0].code, IMPLAB_ERROR_NODE_TOO_HOT);
	zassert_equal(e.age_s, 2, "seconds since it happened");
	zassert_equal(implab_node_events_peek(&e, 7000), 1, "not taken out before the acknowledgement");
	implab_node_events_commit();
	zassert_equal(implab_node_events_peek(&e, 7000), 1);
	zassert_equal(e.events[0].code, IMPLAB_SUCCESS_NODE_STARTED, "then the high one");
	implab_node_events_commit();
	zassert_equal(implab_node_events_peek(&e, 7000), 1);
	zassert_equal(e.events[0].code, IMPLAB_SUCCESS_LINK_REPORT, "the normal one last");
	implab_node_events_commit();
	zassert_equal(implab_node_events_count(), 0);
}

ZTEST(implab_node_events, test_2_four_of_one_priority_oldest_first)
{
	struct implab_imptalk_events e;

	for (int i = 0; i < 6; i++) {
		zassert_true(implab_node_events_add(2800 + i, 0, i, IMPLAB_IMPTALK_PRIORITY_HIGH, 1000 * i));
	}
	zassert_equal(implab_node_events_peek(&e, 10000), IMPLAB_IMPTALK_MAX_EVENTS);
	for (int i = 0; i < IMPLAB_IMPTALK_MAX_EVENTS; i++) {
		zassert_equal(e.events[i].code, 2800 + i, "in the order they happened");
	}
	zassert_equal(e.age_s, 10, "the age of the oldest");
	implab_node_events_commit();
	zassert_equal(implab_node_events_peek(&e, 10000), 2, "the rest");
	zassert_equal(e.events[0].code, 2804);
}

ZTEST(implab_node_events, test_3_full_queue)
{
	struct implab_imptalk_events e;

	for (int i = 0; i < IMPLAB_NODE_EVENTS_MAX - 1; i++) {
		zassert_true(implab_node_events_add(2800 + i, 0, 0, IMPLAB_IMPTALK_PRIORITY_HIGH, i));
	}
	zassert_true(implab_node_events_add(IMPLAB_SUCCESS_LINK_REPORT, 0, 0, IMPLAB_IMPTALK_PRIORITY_NORMAL, 100));
	zassert_equal(implab_node_events_count(), IMPLAB_NODE_EVENTS_MAX);

	/* A high one pushes out the normal one; then another normal one has no room. */
	zassert_true(implab_node_events_add(2899, 0, 0, IMPLAB_IMPTALK_PRIORITY_HIGH, 200));
	zassert_false(implab_node_events_add(IMPLAB_SUCCESS_LINK_REPORT, 0, 0, IMPLAB_IMPTALK_PRIORITY_NORMAL, 300),
		      "only higher ones are kept");
	/* A critical one pushes out the oldest high one. */
	zassert_true(implab_node_events_add(IMPLAB_ERROR_NODE_TOO_HOT, 0, 0, IMPLAB_IMPTALK_PRIORITY_CRITICAL, 400));
	zassert_equal(implab_node_events_peek(&e, 400), 1);
	zassert_equal(e.events[0].code, IMPLAB_ERROR_NODE_TOO_HOT);
	implab_node_events_commit();
	zassert_equal(implab_node_events_peek(&e, 400), IMPLAB_IMPTALK_MAX_EVENTS);
	zassert_equal(e.events[0].code, 2801, "2800, the oldest high one, made room");

	/* Full of critical ones: they stay, a new one has no room. */
	implab_node_events_clear();
	for (int i = 0; i < IMPLAB_NODE_EVENTS_MAX; i++) {
		zassert_true(implab_node_events_add(2900 + i, 0, 0, IMPLAB_IMPTALK_PRIORITY_CRITICAL, i));
	}
	zassert_false(implab_node_events_add(2999, 0, 0, IMPLAB_IMPTALK_PRIORITY_CRITICAL, 100));
	zassert_equal(implab_node_events_peek(&e, 100), IMPLAB_IMPTALK_MAX_EVENTS);
	zassert_equal(e.events[0].code, 2900);
}

/* An event added between peek and commit: the commit takes out nothing (the places moved), nothing gets lost. */
ZTEST(implab_node_events, test_4_added_meanwhile)
{
	struct implab_imptalk_events e;

	zassert_true(implab_node_events_add(2801, 0, 0, IMPLAB_IMPTALK_PRIORITY_HIGH, 0));
	zassert_equal(implab_node_events_peek(&e, 0), 1);
	zassert_true(implab_node_events_add(2802, 0, 0, IMPLAB_IMPTALK_PRIORITY_HIGH, 0));
	implab_node_events_commit();
	zassert_equal(implab_node_events_count(), 2, "both still there, sent at the next chance");
}

ZTEST_SUITE(implab_node_events, NULL, NULL, before, NULL, NULL);

/* The reason of a start from the hwinfo cause bits: the problems first. */
ZTEST(implab_reset, test_reasons)
{
	zassert_equal(implab_reset_from_cause(0), IMPLAB_RESET_UNKNOWN);
	zassert_equal(implab_reset_from_cause(RESET_POR), IMPLAB_RESET_POWER_ON);
	zassert_equal(implab_reset_from_cause(RESET_PIN), IMPLAB_RESET_PIN);
	zassert_equal(implab_reset_from_cause(RESET_SOFTWARE), IMPLAB_RESET_SOFTWARE);
	zassert_equal(implab_reset_from_cause(RESET_WATCHDOG | RESET_POR), IMPLAB_RESET_WATCHDOG, "the problem first");
	zassert_equal(implab_reset_from_cause(RESET_BROWNOUT), IMPLAB_RESET_BROWNOUT);
	zassert_equal(implab_reset_from_cause(RESET_CPU_LOCKUP), IMPLAB_RESET_FAULT);
	zassert_equal(implab_reset_from_cause(RESET_DEBUG), IMPLAB_RESET_OTHER);
	zassert_str_equal(implab_reset_name(IMPLAB_RESET_WATCHDOG), "watchdog");
	zassert_str_equal(implab_reset_name(IMPLAB_RESET_PIN), "reset_pin", "as in the nexus's boot event");
	zassert_str_equal(implab_reset_name(99), "unknown");
	zassert_true(implab_reset_is_problem(IMPLAB_RESET_FAULT));
	zassert_false(implab_reset_is_problem(IMPLAB_RESET_SOFTWARE));
}

ZTEST_SUITE(implab_reset, NULL, NULL, NULL, NULL, NULL);
