/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Events and log text from RAM (lib/events) to the card: IMPLAB/EVENTS.CSV and IMPLAB/LOG/LOG0.LOG, and the
 * history of the nodes (lib/nodes) to IMPLAB/NODES.CSV, written by the SD card thread together with the
 * data. LOG0.LOG is the newest log file; above
 * CONFIG_IMPLAB_STORAGE_LOG_FILE_KB the files move up by one number (LOG0 -> LOG1 ...) and the oldest,
 * LOG<CONFIG_IMPLAB_STORAGE_LOG_FILES - 1>, is deleted.
 */

#include <errno.h>
#include <stdio.h>

#include <zephyr/fs/fs.h>

#include <implab/events.h>
#if defined(CONFIG_IMPLAB_NODES)
#include <implab/nodes.h>
#endif

#include "journal.h"
#include "tail.h"
#include "work_buf.h"

#define FILES CONFIG_IMPLAB_STORAGE_LOG_FILES

#define CHUNK 512
BUILD_ASSERT(CHUNK <= STORAGE_WORK_BUF_SIZE);
static char *const chunk = storage_work_buf; /* log text on its way to the card */

static bool exists(const char *path, size_t *size)
{
	struct fs_dirent entry;

	if (fs_stat(path, &entry) != 0) {
		return false;
	}
	if (size != NULL) {
		*size = entry.size;
	}
	return true;
}

static int write_all(struct fs_file_t *f, const void *data, size_t len)
{
	return fs_write(f, data, len) == (ssize_t)len ? 0 : -EIO;
}

static int write_events(const char *mount)
{
	char path[48];
	char line[IMPLAB_EVENT_LINE_MAX + 1];
	struct implab_event_rec ev;
	struct fs_file_t f;
	int ret;

	if (!implab_events_peek(&ev)) {
		return 0;
	}
	snprintf(path, sizeof(path), "%s/IMPLAB/EVENTS.CSV", mount);
	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_CREATE | FS_O_RDWR);
	if (ret != 0) {
		return ret;
	}
	off_t size = storage_cut_tail(&f, "EVENTS.CSV");

	ret = size < 0 ? (int)size : 0;
	if (size == 0) {
		ret = write_all(&f, IMPLAB_EVENT_HEADER IMPLAB_LINE_END, sizeof(IMPLAB_EVENT_HEADER IMPLAB_LINE_END) - 1);
	}
	while (ret == 0 && implab_events_peek(&ev)) {
		int n = implab_event_format(&ev, line, sizeof(line));

		ret = n > 0 ? write_all(&f, line, n) : n;
		if (ret == 0) {
			implab_events_commit();
		}
	}
	int closed = fs_close(&f);

	return ret != 0 ? ret : closed;
}

#if defined(CONFIG_IMPLAB_NODES)
/* NODES.CSV: a new file, or lines lost meanwhile, start with "known" lines of every node. */
static int write_nodes(const char *mount)
{
	static uint32_t lost_written;
	char path[48];
	/* Static: off the card thread stack. */
	static char line[IMPLAB_NODES_HISTORY_LINE_MAX + 1];
	static struct implab_node_history h;
	struct fs_file_t f;
	size_t size = 0;
	int ret;

	snprintf(path, sizeof(path), "%s/IMPLAB/NODES.CSV", mount);
	bool is_new = !exists(path, &size) || size == 0;

	if (is_new || implab_nodes_history_lost() != lost_written) {
		lost_written = implab_nodes_history_lost();
		implab_nodes_history_known();
	}
	if (!implab_nodes_history_peek(&h)) {
		return 0;
	}
	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_CREATE | FS_O_RDWR);
	if (ret != 0) {
		return ret;
	}
	off_t end = storage_cut_tail(&f, "NODES.CSV");

	ret = end < 0 ? (int)end : 0;
	if (end == 0 && !is_new) {
		implab_nodes_history_known(); /* emptied by the recovery: a new file */
	}
	if (end == 0) {
		ret = write_all(&f, IMPLAB_NODES_HISTORY_HEADER IMPLAB_LINE_END,
				sizeof(IMPLAB_NODES_HISTORY_HEADER IMPLAB_LINE_END) - 1);
	}
	while (ret == 0 && implab_nodes_history_peek(&h)) {
		int n = implab_nodes_history_format(&h, line, sizeof(line));

		ret = n > 0 ? write_all(&f, line, n) : n;
		if (ret == 0 || n <= 0) {
			implab_nodes_history_commit(); /* a line that cannot be written is not tried forever */
		}
	}
	int closed = fs_close(&f);

	return ret != 0 ? ret : closed;
}
#endif

static void log_path(char *path, size_t len, const char *mount, int i)
{
	snprintf(path, len, "%s/IMPLAB/LOG/LOG%d.LOG", mount, i);
}

/* LOG0 -> LOG1 -> ... ; the oldest is deleted. */
static void rotate(const char *mount)
{
	char from[48];
	char to[48];

	log_path(to, sizeof(to), mount, FILES - 1);
	if (exists(to, NULL)) {
		(void)fs_unlink(to);
	}
	for (int i = FILES - 1; i > 0; i--) {
		log_path(from, sizeof(from), mount, i - 1);
		log_path(to, sizeof(to), mount, i);
		if (exists(from, NULL)) {
			(void)fs_rename(from, to);
		}
	}
}

static int write_log(const char *mount)
{
	char path[48];
	struct fs_file_t f;
	uint32_t lost;
	size_t n = implab_log_peek(chunk, CHUNK, &lost);
	size_t size = 0;
	int ret = 0;

	if (n == 0 && lost == 0) {
		return 0;
	}
	snprintf(path, sizeof(path), "%s/IMPLAB/LOG", mount);
	if (!exists(path, NULL)) {
		ret = fs_mkdir(path);
		if (ret != 0) {
			return ret;
		}
	}
	log_path(path, sizeof(path), mount, 0);
	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_CREATE | FS_O_WRITE | FS_O_APPEND);
	if (ret != 0) {
		return ret;
	}
	if (lost > 0) {
		char note[40];
		int len = snprintf(note, sizeof(note), "[%u B of log lost]\n", lost);

		ret = write_all(&f, note, len);
	}
	while (ret == 0 && n > 0) {
		ret = write_all(&f, chunk, n);
		if (ret == 0) {
			implab_log_commit(n);
			n = implab_log_peek(chunk, CHUNK, &lost);
		}
	}
	int closed = fs_close(&f);

	if (ret == 0 && closed == 0 && exists(path, &size) &&
	    size >= (size_t)CONFIG_IMPLAB_STORAGE_LOG_FILE_KB * 1024) {
		rotate(mount);
	}
	return ret != 0 ? ret : closed;
}

int journal_write(const char *mount)
{
	int ret = write_events(mount);

	if (ret == 0) {
		ret = write_log(mount);
	}
#if defined(CONFIG_IMPLAB_NODES)
	if (ret == 0) {
		ret = write_nodes(mount);
	}
#endif
	return ret;
}
