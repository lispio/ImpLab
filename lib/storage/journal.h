/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Events and log text to the card (internal to lib/storage, see journal.c).
 */

#ifndef IMPLAB_STORAGE_JOURNAL_H_
#define IMPLAB_STORAGE_JOURNAL_H_

/** Write pending events, log text and node history below @p mount. @retval <0 the card failed. */
int journal_write(const char *mount);

#endif /* IMPLAB_STORAGE_JOURNAL_H_ */
