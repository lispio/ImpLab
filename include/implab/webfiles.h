/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Files of the card for the local page (lib/web): which may be downloaded, the list of a folder as JSON,
 * and a file in parts. Everything on the card runs in the card thread (implab_storage_job()), so call
 * these from a thread that may wait, never the LVGL thread. A download ends at the last complete line as
 * it was when the download began (the newest file may end in a line still being written). The file stays
 * open from implab_web_file_begin() to implab_web_file_end(), so each part is only read, not looked up and
 * sought again.
 *
 * Paths are relative to the card's IMPLAB folder, and only these may be listed or read:
 *   EVENTS.CSV, NODES.CSV, FORMAT.TXT, LOG/LOG<n>.LOG, DATA/<yyyy>/<yyyymmdd>.CSV and DATA/<yyyy>/<yyyymmdd>.SUM
 * Anything else (other names, "..", "/", other characters) is not found.
 */

#ifndef IMPLAB_WEBFILES_H_
#define IMPLAB_WEBFILES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/fs/fs.h>

/** Longest path, "DATA/2026/20261127.CSV", and the end. */
#define IMPLAB_WEB_PATH_MAX 23

/** @return true if @p path is a file that may be downloaded (see above). */
bool implab_web_file_valid(const char *path);

/** @return true if @p dir may be listed: "" (the files, the logs and the years) or "DATA/<yyyy>". */
bool implab_web_dir_valid(const char *dir);

/** A folder list being written (implab_web_list_next()). */
struct implab_web_list {
	char dir[12];  /**< "" or "DATA/2026" */
	uint8_t part;  /**< which folder of the card is being listed (internal) */
	uint16_t next; /**< entries of it already listed (internal) */
	bool started;
	bool any;
	bool done;
};

/** Begin the list of @p dir (checked with implab_web_dir_valid()). */
void implab_web_list_begin(struct implab_web_list *l, const char *dir);

/**
 * The next part of the list as JSON into @p buf, as many entries as fit:
 *   [{"path":"EVENTS.CSV","size":1234},{"path":"DATA/2026","dir":true}]
 * @return bytes written (0: the list is complete), or -ENODEV (no card) or another negative error.
 */
int implab_web_list_next(struct implab_web_list *l, char *buf, size_t size);

/** A file being downloaded (keep it in static storage: the card thread uses it). */
struct implab_web_file {
	char path[IMPLAB_WEB_PATH_MAX];
	int64_t pos;            /**< bytes already read */
	int64_t end;            /**< the end: after the last complete line when it began */
	struct fs_file_t file;  /**< open from begin to end (internal) */
	bool open;
};

/**
 * Begin reading @p path; the file stays open until implab_web_file_end() (a download still open in @p f is
 * ended first). @return 0, -ENOENT (not a file of the list, or missing), -ENODEV (no card).
 */
int implab_web_file_begin(struct implab_web_file *f, const char *path);

/** The next part into @p buf. @return bytes (0: the end), or a negative error (e.g. the card was removed). */
int implab_web_file_next(struct implab_web_file *f, uint8_t *buf, size_t size);

/** End the download: the file is closed. Call it always, also after an error or when the client is gone. */
void implab_web_file_end(struct implab_web_file *f);

#endif /* IMPLAB_WEBFILES_H_ */
