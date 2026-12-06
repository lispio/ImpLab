/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Files of the card for the local page (include/implab/webfiles.h) on the FAT file system in RAM of
 * test_web_start() (main.c): only the
 * files of the list may be listed or read, the list in parts as JSON, a download in parts that ends at the
 * last complete line.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <implab/storage.h>
#include <implab/webfiles.h>

void *test_web_start(void);

ZTEST(implab_webfiles, test_paths)
{
	static const char *const good[] = {"EVENTS.CSV", "NODES.CSV", "FORMAT.TXT", "LOG/LOG0.LOG", "LOG/LOG12.LOG",
					   "DATA/2026/20261127.CSV", "DATA/2026/20261127.SUM"};
	static const char *const bad[] = {"", "events.csv", "/EVENTS.CSV", "../EVENTS.CSV", "EVENTS1.CSV", "LOG/LOG.LOG",
					  "LOG/LOG123.LOG", "LOG/../EVENTS.CSV", "DATA/2026/20251127.CSV",
					  "DATA/2026/20261127.TXT", "DATA/2026/2026112.CSV", "DATA/202x/20261127.CSV",
					  "DATA/2026/../../SECRET.TXT", "SECRET.TXT", "DATA/2026/20261127.CSV/x"};

	for (size_t i = 0; i < ARRAY_SIZE(good); i++) {
		zassert_true(implab_web_file_valid(good[i]), "%s", good[i]);
	}
	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		zassert_false(implab_web_file_valid(bad[i]), "%s", bad[i]);
	}
	zassert_true(implab_web_dir_valid(""));
	zassert_true(implab_web_dir_valid("DATA/2026"));
	zassert_false(implab_web_dir_valid("DATA"));
	zassert_false(implab_web_dir_valid("DATA/2026/"));
	zassert_false(implab_web_dir_valid("LOG"));
	zassert_false(implab_web_dir_valid(NULL));
}

/* The whole list of @p dir, in parts of the smallest buffer. */
static void list(const char *dir, char *out, size_t size)
{
	struct implab_web_list l;
	char part[66];
	int n;
	size_t len = 0;

	implab_web_list_begin(&l, dir);
	while ((n = implab_web_list_next(&l, part, sizeof(part))) > 0) {
		zassert_true(len + n < size);
		memcpy(&out[len], part, n);
		len += n;
	}
	zassert_equal(n, 0);
	out[len] = '\0';
}

ZTEST(implab_webfiles, test_lists)
{
	static char text[1024];

	list("", text, sizeof(text));
	/* FORMAT.TXT: written by implab_storage_open() in the setup ("implab card format 1" and CR LF). */
	zassert_str_equal(text, "[{\"path\":\"FORMAT.TXT\",\"size\":22},{\"path\":\"EVENTS.CSV\",\"size\":58},"
				"{\"path\":\"NODES.CSV\",\"size\":7},{\"path\":\"LOG/LOG0.LOG\",\"size\":9},"
				"{\"path\":\"DATA/2026\",\"dir\":true}]", "%s", text);
	list("DATA/2026", text, sizeof(text));
	zassert_str_equal(text, "[{\"path\":\"DATA/2026/20261127.CSV\",\"size\":13},"
				"{\"path\":\"DATA/2026/20261127.SUM\",\"size\":10}]");
	list("DATA/2025", text, sizeof(text));
	zassert_str_equal(text, "[]", "a year without data");
}

ZTEST(implab_webfiles, test_download_to_the_last_complete_line)
{
	static struct implab_web_file f; /* static, as the header asks (zeroed: nothing open) */
	uint8_t part[5];
	char text[128];
	size_t len = 0;
	int n;

	zassert_ok(implab_web_file_begin(&f, "EVENTS.CSV"));
	while ((n = implab_web_file_next(&f, part, sizeof(part))) > 0) {
		memcpy(&text[len], part, n);
		len += n;
	}
	zassert_equal(n, 0);
	text[len] = '\0';
	zassert_str_equal(text, "time,flags,event,detail,crc\nline 1\n", "without the line still being written");
	zassert_true(f.open, "open until the end is called");
	implab_web_file_end(&f);
	zassert_false(f.open);
	implab_web_file_end(&f); /* twice: nothing happens */

	/* Begun again without an end (the client went away unnoticed): the open file is closed first. */
	zassert_ok(implab_web_file_begin(&f, "NODES.CSV"));
	zassert_ok(implab_web_file_begin(&f, "LOG/LOG0.LOG"));
	zassert_equal(implab_web_file_next(&f, part, sizeof(part)), 5);
	implab_web_file_end(&f);

	zassert_equal(implab_web_file_begin(&f, "SECRET.TXT"), -ENOENT, "not of the list");
	zassert_false(f.open);
	zassert_equal(implab_web_file_begin(&f, "LOG/LOG3.LOG"), -ENOENT, "missing");
	zassert_false(f.open);
	zassert_equal(implab_web_file_next(&f, part, sizeof(part)), 0);
}

ZTEST_SUITE(implab_webfiles, NULL, test_web_start, NULL, NULL, NULL);
