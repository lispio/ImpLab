/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reading a file from the end, newest line first (see include/implab/storage.h).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/fs/fs.h>
#include <zephyr/sys/util.h>

#include <implab/storage.h>

#include "work_buf.h"

#define CHUNK 512

BUILD_ASSERT(CHUNK + IMPLAB_STORAGE_LINE_MAX + 1 <= STORAGE_WORK_BUF_SIZE);

/* The last "\n" in the first @p len bytes of @p s, or NULL (memrchr() is not in every C library). */
static char *last_newline(char *s, size_t len)
{
	while (len > 0) {
		if (s[--len] == '\n') {
			return &s[len];
		}
	}
	return NULL;
}

int implab_storage_lines_back(const char *path, int64_t *pos, implab_storage_line_fn line, void *user)
{
	struct fs_file_t f;
	struct fs_dirent st;
	/* A chunk read and, after it, the start of the line it cut (read before, so later in the file). */
	char *const buf = storage_work_buf;
	size_t carry = 0; /* bytes after the chunk: the beginning of a line not yet complete */
	int count = 0;
	int err;

	if (path == NULL || pos == NULL || line == NULL) {
		return -EINVAL;
	}
	err = fs_stat(path, &st);
	if (err != 0) {
		return err;
	}
	int64_t end = *pos < 0 ? (int64_t)st.size : MIN(*pos, (int64_t)st.size);
	bool skip_tail = *pos < 0; /* the last line may still be being written */

	fs_file_t_init(&f);
	err = fs_open(&f, path, FS_O_READ);
	if (err != 0) {
		return err;
	}
	bool more = true;

	while (end > 0 && more) {
		size_t n = (size_t)MIN((int64_t)CHUNK, end);
		int64_t start = end - (int64_t)n;

		/* The carried bytes follow the new chunk. */
		memmove(&buf[n], buf, carry);
		err = fs_seek(&f, start, FS_SEEK_SET);
		if (err == 0) {
			ssize_t got = fs_read(&f, buf, n);

			err = got == (ssize_t)n ? 0 : (got < 0 ? (int)got : -EIO);
		}
		if (err != 0) {
			break;
		}
		size_t len = n + carry;

		buf[len] = '\0';
		/* Lines from the end of what we have; the first one may begin in an earlier chunk. */
		size_t line_end = len;

		if (skip_tail) {
			skip_tail = false;
			if (len > 0 && buf[len - 1] != '\n') {
				/* A line without "\n" at the very end: still being written, left out. */
				char *nl = last_newline(buf, len);

				line_end = nl != NULL ? (size_t)(nl - buf) + 1 : 0;
			}
		}
		for (;;) {
			/* Skip the "\n" (and "\r") that ends this line. */
			size_t e = line_end;

			while (e > 0 && (buf[e - 1] == '\n' || buf[e - 1] == '\r')) {
				e--;
			}
			char *nl = e > 0 ? last_newline(buf, e) : NULL;

			if (nl == NULL && start > 0) {
				break; /* the line begins in an earlier chunk */
			}
			size_t b = nl != NULL ? (size_t)(nl - buf) + 1 : 0;

			if (e > b && e - b <= IMPLAB_STORAGE_LINE_MAX) {
				buf[e] = '\0';
				count++;
				if (!line(&buf[b], user)) {
					*pos = start + (int64_t)b;
					more = false;
					break;
				}
			}
			line_end = b;
			if (b == 0) {
				break;
			}
		}
		if (!more) {
			break;
		}
		/* What is left (the start of a line cut by the chunk) is carried to the next read. */
		carry = line_end;
		if (carry > IMPLAB_STORAGE_LINE_MAX) {
			carry = 0; /* a line too long: skipped */
		}
		end = start;
		if (start == 0) {
			*pos = 0;
		}
	}
	fs_close(&f);
	return err != 0 ? err : count;
}

/* A line for the request's callback, unless the request was cancelled meanwhile. */
static bool request_line(const char *line, void *user)
{
	struct implab_storage_read *req = user;

	return !atomic_get(&req->cancel) && req->line(line, req->user);
}

void implab_storage_read_run(struct implab_storage_read *req, const char *mount)
{
	char path[64];

	if (atomic_get(&req->cancel)) {
		req->result = -ECANCELED;
		return;
	}
	if (snprintf(path, sizeof(path), "%s/%s", mount, req->path) >= (int)sizeof(path)) {
		req->result = -ENAMETOOLONG;
		return;
	}
	req->result = implab_storage_lines_back(path, &req->pos, request_line, req);
	if (atomic_get(&req->cancel)) {
		req->result = -ECANCELED; /* the lines so far were handed out; result and pos mean nothing now */
	}
}
