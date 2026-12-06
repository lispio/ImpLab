/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The security log in flash (include/implab/seclog.h): audit events go there as well as to the events
 * for the card, other events do not; numbers in order, never repeated; a small ring (8 entries here)
 * overwrites the oldest; the entries stay when the settings are loaded again (as after a restart); a log of
 * a newer format is kept and not written to.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/seclog.h>

static void *setup(void)
{
	const struct flash_area *fa;

	zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &fa));
	zassert_ok(flash_area_erase(fa, 0, fa->fa_size));
	flash_area_close(fa);
	zassert_ok(implab_config_init());
	return NULL;
}

/* The entry @p seq is the event @p code with @p detail. */
static void assert_entry(uint32_t seq, enum implab_event_code code, const char *detail)
{
	struct implab_seclog_entry e;

	zassert_ok(implab_seclog_get(seq, &e), "entry %u", seq);
	zassert_equal(e.seq, seq);
	zassert_equal(e.ev.code, code, "entry %u: %s", seq, implab_event_name(e.ev.code));
	zassert_str_equal(e.ev.detail, detail, "entry %u", seq);
}

ZTEST(implab_seclog, test_1_audit_events_only)
{
	zassert_equal(implab_seclog_next_seq(), 1, "empty after a flash erase");
	zassert_true(implab_event_is_audit(IMPLAB_EVENT_PIN_WRONG));
	zassert_true(implab_event_is_audit(IMPLAB_EVENT_BOOT), "starts with the firmware version");
	zassert_false(implab_event_is_audit(IMPLAB_EVENT_NODE_SILENT), "an ordinary event of the work");
	zassert_false(implab_event_is_audit(IMPLAB_EVENT_COUNT));

	implab_event(IMPLAB_EVENT_PIN_WRONG, "code=E6901 attempt=1");
	zassert_equal(implab_seclog_next_seq(), 2);
	assert_entry(1, IMPLAB_EVENT_PIN_WRONG, "code=E6901 attempt=1");

	implab_event(IMPLAB_EVENT_NODE_SILENT, "node=1 quiet_s=21");
	implab_event(IMPLAB_EVENT_WARNING, "node=1 q=temperature limit=max value=25.31");
	zassert_equal(implab_seclog_next_seq(), 2, "ordinary events only on the card");

	/* Also on the card: the event itself is there as always. */
	struct implab_event_rec ev;
	int found = 0;

	while (implab_events_peek(&ev)) {
		found += ev.code == IMPLAB_EVENT_PIN_WRONG;
		implab_events_commit();
	}
	zassert_equal(found, 1, "the audit event goes to the card too");
}

ZTEST(implab_seclog, test_2_ring_keeps_the_newest)
{
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
	struct implab_seclog_entry e;
	uint32_t first = implab_seclog_next_seq();

	for (int i = 0; i < 10; i++) {
		snprintf(detail, sizeof(detail), "setting=name n=%d", i);
		implab_event(IMPLAB_EVENT_SETTING_CHANGED, "%s", detail);
	}
	uint32_t next = implab_seclog_next_seq();

	zassert_equal(next, first + 10, "one number per entry, in order");
	/* The newest CONFIG_IMPLAB_SECLOG_ENTRIES are there; older ones are overwritten. */
	for (uint32_t seq = 1; seq < next; seq++) {
		int err = implab_seclog_get(seq, &e);

		if (next - seq > CONFIG_IMPLAB_SECLOG_ENTRIES) {
			zassert_equal(err, -ENOENT, "entry %u overwritten", seq);
		} else {
			zassert_ok(err, "entry %u kept", seq);
			snprintf(detail, sizeof(detail), "setting=name n=%d", (int)(seq - first));
			zassert_str_equal(e.ev.detail, detail, "entry %u", seq);
		}
	}
	zassert_equal(implab_seclog_get(next, &e), -ENOENT, "not written yet");
	zassert_equal(implab_seclog_get(0, &e), -ENOENT, "numbers start at 1");
}

ZTEST(implab_seclog, test_3_kept_when_loaded_again)
{
	uint32_t next = implab_seclog_next_seq();

	zassert_ok(implab_config_init(), "settings loaded again, as at a restart");
	zassert_equal(implab_seclog_next_seq(), next, "the numbers go on, never from 1 again");
	assert_entry(next - 1, IMPLAB_EVENT_SETTING_CHANGED, "setting=name n=9");
	implab_event(IMPLAB_EVENT_CARD_REMOVED, NULL);
	assert_entry(next, IMPLAB_EVENT_CARD_REMOVED, "");
}

ZTEST(implab_seclog, test_4_newer_format_kept)
{
	uint8_t newer = IMPLAB_SECLOG_FORMAT + 1;
	uint8_t ours = IMPLAB_SECLOG_FORMAT;
	uint32_t next = implab_seclog_next_seq();

	/* As after flashing older firmware over a log a newer one wrote. */
	zassert_ok(settings_save_one("implab/seclog/format", &newer, sizeof(newer)));
	zassert_ok(implab_config_init());
	zassert_true(implab_seclog_format_newer());
	implab_event(IMPLAB_EVENT_PIN_WRONG, "code=E6901 attempt=1");
	zassert_equal(implab_seclog_next_seq(), next, "not written by this firmware");
	assert_entry(next - 1, IMPLAB_EVENT_CARD_REMOVED, "");

	zassert_ok(settings_save_one("implab/seclog/format", &ours, sizeof(ours)));
	zassert_ok(implab_config_init());
	zassert_false(implab_seclog_format_newer());
}

/*
 * A stored entry of another length (a layout this firmware does not know, e.g. from before the release): not read,
 * and the next entry of this firmware takes its place.
 */
ZTEST(implab_seclog, test_5_entry_of_another_layout_skipped)
{
	uint8_t other[sizeof(struct implab_seclog_entry) - 1];
	char key[32];
	uint32_t seq = implab_seclog_next_seq();
	struct implab_seclog_entry e;

	memset(other, 0x5a, sizeof(other));
	snprintf(key, sizeof(key), "implab/seclog/%u", (unsigned int)(seq % CONFIG_IMPLAB_SECLOG_ENTRIES));
	zassert_ok(settings_save_one(key, other, sizeof(other)));
	zassert_ok(implab_config_init(), "loaded again, as after a restart");
	zassert_equal(implab_seclog_next_seq(), seq, "not counted");
	zassert_equal(implab_seclog_get(seq, &e), -ENOENT, "not read");

	implab_event_code(IMPLAB_EVENT_PIN_WRONG, IMPLAB_ERROR_PIN_WRONG, "attempt=2");
	zassert_ok(implab_seclog_get(seq, &e), "an entry of this firmware in its place");
	zassert_equal(e.ev.result, IMPLAB_ERROR_PIN_WRONG);
	zassert_str_equal(e.ev.detail, "attempt=2");
}

/* The golden rule: an event with a security code (kind 9) goes to the security log whatever its name. */
ZTEST(implab_seclog, test_6_security_code_of_any_event)
{
	struct implab_seclog_entry e;
	uint32_t seq = implab_seclog_next_seq();

	zassert_false(implab_event_is_audit(IMPLAB_EVENT_NODE_EVENT));
	implab_event_code(IMPLAB_EVENT_NODE_EVENT, IMPLAB_ERROR_NODE_RESET_WATCHDOG, "node=1 reason=watchdog");
	zassert_equal(implab_seclog_next_seq(), seq, "not a security code: only on the card");
	implab_event_code(IMPLAB_EVENT_NODE_EVENT, 2950, "node=1 arg=1");
	zassert_equal(implab_seclog_next_seq(), seq + 1, "kind 9: in the security log");
	zassert_ok(implab_seclog_get(seq, &e));
	zassert_equal(e.ev.result, 2950);
}

ZTEST_SUITE(implab_seclog, NULL, setup, NULL, NULL, NULL);
