/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Recovery of a file the card thread appends to (internal to lib/storage, see storage.c).
 */

#ifndef IMPLAB_STORAGE_TAIL_H_
#define IMPLAB_STORAGE_TAIL_H_

#include <zephyr/fs/fs.h>

/**
 * Cut off what power loss or a removed card may have left after the last complete line of @p f (a cut
 * line or zeros), then move to the end of the file. @p f is open for reading and writing. Uses the work
 * buffer (work_buf.h).
 *
 * @param name the file's name for the log.
 * @return the size of the file after the recovery (0: empty, write the header), or a negative error.
 */
off_t storage_cut_tail(struct fs_file_t *f, const char *name);

#endif /* IMPLAB_STORAGE_TAIL_H_ */
