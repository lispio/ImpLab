/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The security log in the nexus's flash (doc/security.en.md, "Security log"): the security codes (Ex9xx)
 * and the audit events (logins, PIN and settings changes, the card taken out, downloads, starts with the
 * firmware version, ...), kept also when the card is taken away. lib/events writes each such event here
 * at the moment it happens, as well as to the card (EVENTS.CSV); which events are audit events is a fixed
 * table there. Never anything sensitive: the entries are the events themselves.
 *
 * - A ring of CONFIG_IMPLAB_SECLOG_ENTRIES entries in the settings ("implab/seclog/<slot>"): the newest
 *   overwrites the oldest.
 * - Every entry has a sequence number (from 1) that never repeats, also across restarts, so a reader (the
 *   server, 0.2.0) sees missing entries.
 * - The layout has a format number ("implab/seclog/format", IMPLAB_SECLOG_FORMAT). Firmware never deletes
 *   the log; a log of a newer format is kept as it is and not written to (the events still go to the card).
 * - It survives flashing firmware and updates (the settings partition); only a full flash erase clears it.
 */

#ifndef IMPLAB_SECLOG_H_
#define IMPLAB_SECLOG_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/events.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Layout of the entries written by this firmware. */
#define IMPLAB_SECLOG_FORMAT 1

struct implab_seclog_entry {
	uint32_t seq; /**< 1, 2, ...: never repeats */
	struct implab_event_rec ev;
};

/** Add @p ev as the next entry (lib/events does it for the audit events). @return 0 or a negative error. */
int implab_seclog_add(const struct implab_event_rec *ev);

/** @return the sequence number the next entry gets (1 while the log is empty). */
uint32_t implab_seclog_next_seq(void);

/** The entry with @p seq. @return 0, or -ENOENT (not written yet, or overwritten by newer ones). */
int implab_seclog_get(uint32_t seq, struct implab_seclog_entry *e);

/** @return true if the log in flash is of a newer format (older firmware back on the nexus). */
bool implab_seclog_format_newer(void);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_SECLOG_H_ */
