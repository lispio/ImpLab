/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * One work buffer of lib/storage (internal). lib/storage is used by one thread (the SD card thread, or a
 * test), and none of the users below calls another while it uses the buffer, so they share it instead of
 * each keeping its own:
 *
 *   storage.c  the tail of a file appended to (storage_cut_tail, also for journal.c), the pointer file
 *   reader.c   reading a file back (a chunk and the line it cut)
 *   journal.c  log text on its way to the card
 *   card.c     the sector read that checks the card is still there
 *
 * Each user checks that its part fits (BUILD_ASSERT).
 */

#ifndef IMPLAB_STORAGE_WORK_BUF_H_
#define IMPLAB_STORAGE_WORK_BUF_H_

#define STORAGE_WORK_BUF_SIZE 1025

/* Aligned for the sector read (card.c). */
extern char storage_work_buf[STORAGE_WORK_BUF_SIZE];

#endif /* IMPLAB_STORAGE_WORK_BUF_H_ */
