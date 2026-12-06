/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Counting the 15 minute summaries in RAM (internal to lib/storage; the file format is in
 * include/implab/storage.h). Used by the code that writes the data files only (not thread safe).
 */

#ifndef IMPLAB_STORAGE_SUMMARY_H_
#define IMPLAB_STORAGE_SUMMARY_H_

#include <stdbool.h>
#include <stddef.h>

#include <implab/storage.h>

/** Forget what was counted. */
void summary_reset(void);

/** The 15 minutes @p rec belongs to (local). @return false for a value with uncertain time (not summarised). */
bool summary_window(const struct implab_record *rec, struct implab_datetime *window);

/** @return true if @p window is later than the window being counted: write that one first. */
bool summary_is_later(const struct implab_datetime *window);

/** Count @p rec in the window being counted (it starts at @p window when nothing is counted yet). */
void summary_add(const struct implab_record *rec, const struct implab_datetime *window);

/** The window being counted and how many quantities it has. @return 0 if nothing is counted. */
size_t summary_pending(struct implab_datetime *window);

/** Summary number @p i (< summary_pending()) of the window being counted. */
void summary_get(size_t i, struct implab_summary *out);

/** The window was written: start the next one. */
void summary_clear(void);

#endif /* IMPLAB_STORAGE_SUMMARY_H_ */
