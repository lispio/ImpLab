/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reading storage on the SD card (see include/implab/storage.h).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/util.h>

#include <implab/errors.h>
#include <implab/events.h>
#include <implab/storage.h>

#include "summary.h"
#include "tail.h"
#include "work_buf.h"

LOG_MODULE_REGISTER(implab_storage, LOG_LEVEL_INF);

#define DATA_DIR     "IMPLAB/DATA"
#define POINTER_FILE "CURRENT.TXT"
#define FORMAT_FILE  "IMPLAB/FORMAT.TXT"
#define FORMAT_TEXT  "implab card format "
#define MOUNT_MAX    16
#define REL_LEN      17 /* "2026/20261121.CSV" */
#define REL_BUF      32 /* room for any uint16_t year, so snprintf never truncates */
#define PATH_MAX_LEN (MOUNT_MAX + sizeof("/" DATA_DIR "/") + REL_LEN + 1)
#define TAIL_BYTES   1024 /* the last valid record is looked for in the last 1 KB of a file */
#define CHUNK        256

static char mount[MOUNT_MAX];
static bool is_open;
static struct fs_file_t file;
static bool file_open;
static char file_rel[REL_BUF];
static uint32_t next_seq = 1;
static bool dirty;
static int64_t last_sync;
static uint64_t used_bytes;  /* size of all data files */
static uint64_t limit_bytes; /* data limit */
/* The work buffer of lib/storage (work_buf.h), defined here: file tails, pointer file. */
char storage_work_buf[STORAGE_WORK_BUF_SIZE] __aligned(4);
static char *const buf = storage_work_buf;
BUILD_ASSERT(TAIL_BYTES + 1 <= STORAGE_WORK_BUF_SIZE);
BUILD_ASSERT(CHUNK <= STORAGE_WORK_BUF_SIZE);

static void path_of(char *path, const char *rel)
{
	snprintf(path, PATH_MAX_LEN, "%s/" DATA_DIR "%s%s", mount, rel[0] != '\0' ? "/" : "", rel);
}

static int make_dir(const char *rel)
{
	char path[PATH_MAX_LEN];
	int ret;

	if (strcmp(rel, "IMPLAB") == 0) {
		snprintf(path, sizeof(path), "%s/IMPLAB", mount);
	} else {
		path_of(path, rel);
	}
	/* Checked first: the file system logs an error for every directory that already exists. */
	struct fs_dirent entry;

	if (fs_stat(path, &entry) == 0) {
		return entry.type == FS_DIR_ENTRY_DIR ? 0 : -ENOTDIR;
	}
	ret = fs_mkdir(path);
	return ret == -EEXIST ? 0 : ret;
}

/* IMPLAB/FORMAT.TXT of this firmware's format. */
static int format_write(const char *path)
{
	static const char text[] = FORMAT_TEXT STRINGIFY(IMPLAB_STORAGE_FORMAT) IMPLAB_LINE_END;
	struct fs_file_t f;
	int ret;

	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_CREATE | FS_O_WRITE | FS_O_TRUNC);
	if (ret == 0) {
		ret = fs_write(&f, text, sizeof(text) - 1) == sizeof(text) - 1 ? 0 : -EIO;
		fs_close(&f);
	}
	return ret;
}

/*
 * IMPLAB/FORMAT.TXT: written on a new card. @retval -ENOTSUP a newer format, a file that cannot be read, or no file
 * but an EVENTS.CSV (a layout this firmware does not know: its data stays as it is).
 */
static int format_check(void)
{
	char path[PATH_MAX_LEN];
	char events[PATH_MAX_LEN];
	struct fs_dirent entry;
	struct fs_file_t f;
	unsigned int version;
	int ret;

	snprintf(path, sizeof(path), "%s/" FORMAT_FILE, mount);
	fs_file_t_init(&f);
	if (fs_stat(path, &entry) != 0) {
		snprintf(events, sizeof(events), "%s/IMPLAB/EVENTS.CSV", mount);
		/* No FORMAT.TXT: a new card, unless it has events already (written by something else). */
		if (fs_stat(events, &entry) == 0) {
			LOG_WRN("IMPLAB/EVENTS.CSV without " FORMAT_FILE ": a layout not known, the card is not written");
			return -ENOTSUP;
		}
		return format_write(path);
	}
	ret = fs_open(&f, path, FS_O_READ);
	if (ret != 0) {
		return ret;
	}
	ssize_t n = fs_read(&f, buf, 63);

	fs_close(&f);
	buf[n > 0 ? n : 0] = '\0';
	if (n <= 0 || strncmp(buf, FORMAT_TEXT, sizeof(FORMAT_TEXT) - 1) != 0 ||
	    sscanf(&buf[sizeof(FORMAT_TEXT) - 1], "%u", &version) != 1 || version == 0) {
		LOG_WRN(FORMAT_FILE " cannot be read: the card is not written");
		return -ENOTSUP;
	}
	if (version > IMPLAB_STORAGE_FORMAT) {
		LOG_WRN("card of a newer firmware (format %u, this one %u): not written", version,
			IMPLAB_STORAGE_FORMAT);
		return -ENOTSUP;
	}
	return 0;
}

/* "2026/20261121.CSV" for the date of @p dt. */
static void rel_for(const struct implab_datetime *dt, char *rel)
{
	snprintf(rel, REL_BUF, "%04u/%04u%02u%02u.CSV", dt->year, dt->year, dt->month, dt->day);
}

/* Only names this module writes are accepted (CURRENT.TXT may have been edited on a computer). */
static bool rel_valid(const char *rel)
{
	static const char form[] = "dddd/dddddddd.CSV";

	if (strlen(rel) != REL_LEN || strncmp(rel, rel + 5, 4) != 0) {
		return false;
	}
	for (int i = 0; i < REL_LEN; i++) {
		if (form[i] == 'd' ? (rel[i] < '0' || rel[i] > '9') : rel[i] != form[i]) {
			return false;
		}
	}
	return true;
}

/* A file of the data folder this module writes: a day's data ("....CSV") or its summaries ("....SUM"). */
static bool is_sum(const char *rel)
{
	size_t n = strlen(rel);

	return n == REL_LEN && strcmp(&rel[n - 4], ".SUM") == 0;
}

static bool file_valid(const char *rel)
{
	char csv[REL_BUF];

	if (!is_sum(rel)) {
		return rel_valid(rel);
	}
	snprintf(csv, sizeof(csv), "%.13s.CSV", rel);
	return rel_valid(csv);
}

/* Highest seq of a valid record in the last TAIL_BYTES of a data file. */
static int last_seq_in(const char *rel, uint32_t *seq)
{
	char path[PATH_MAX_LEN];
	struct fs_file_t f;
	struct fs_dirent entry;
	struct implab_record rec;
	int ret;

	path_of(path, rel);
	ret = fs_stat(path, &entry);
	if (ret != 0) {
		return ret;
	}
	off_t start = entry.size > TAIL_BYTES ? (off_t)(entry.size - TAIL_BYTES) : 0;

	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_READ);
	if (ret != 0) {
		return ret;
	}
	ret = fs_seek(&f, start, FS_SEEK_SET);
	ssize_t n = ret == 0 ? fs_read(&f, buf, TAIL_BYTES) : ret;

	fs_close(&f);
	if (n < 0) {
		return (int)n;
	}
	buf[n] = '\0';

	/* Lines from the end; the first piece may be a partial line (it does not parse). */
	bool found = false;
	char *end = &buf[n];

	while (end > buf && !found) {
		*end = '\0';
		char *line = end;

		while (line > buf && line[-1] != '\n') {
			line--;
		}
		if (implab_record_parse(line, &rec) == 0) {
			*seq = rec.seq;
			found = true;
		}
		end = line > buf ? line - 1 : buf;
	}
	return found ? 0 : -ENOENT;
}

/* CURRENT.TXT: "2026/20261121.CSV,1043,<crc>" */
static int pointer_read(char *rel, uint32_t *seq)
{
	char path[PATH_MAX_LEN];
	struct fs_file_t f;
	unsigned int crc;
	unsigned long s;

	struct fs_dirent entry;

	path_of(path, POINTER_FILE);
	if (fs_stat(path, &entry) != 0) {
		return -ENOENT;
	}
	fs_file_t_init(&f);
	if (fs_open(&f, path, FS_O_READ) != 0) {
		return -ENOENT;
	}
	ssize_t n = fs_read(&f, buf, 64);

	fs_close(&f);
	if (n <= 0) {
		return -ENOENT;
	}
	buf[n] = '\0';
	char *comma = strrchr(buf, ',');

	if (comma == NULL || sscanf(comma + 1, "%8x", &crc) != 1 ||
	    crc != crc32_ieee((const uint8_t *)buf, comma - buf)) {
		return -EBADMSG;
	}
	*comma = '\0';
	comma = strchr(buf, ',');
	if (comma == NULL || comma - buf != REL_LEN || sscanf(comma + 1, "%lu", &s) != 1) {
		return -EBADMSG;
	}
	*comma = '\0';
	if (!rel_valid(buf)) {
		return -EBADMSG;
	}
	strcpy(rel, buf);
	*seq = (uint32_t)s;
	return 0;
}

static int pointer_write(const char *rel, uint32_t seq)
{
	char path[PATH_MAX_LEN];
	char text[48];
	struct fs_file_t f;
	int n = snprintf(text, sizeof(text), "%s,%u,", rel, seq);
	int ret;

	n += snprintf(&text[n], sizeof(text) - n, "%08x" IMPLAB_LINE_END, crc32_ieee((const uint8_t *)text, n - 1));
	path_of(path, POINTER_FILE);
	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_CREATE | FS_O_WRITE);
	if (ret != 0) {
		return ret;
	}
	ret = fs_truncate(&f, 0);
	if (ret == 0) {
		ret = fs_write(&f, text, n) == n ? 0 : -EIO;
	}
	if (ret == 0) {
		ret = fs_sync(&f);
	}
	fs_close(&f);
	return ret;
}

/*
 * Call @p fn for every file "YYYY/YYYYMMDD.CSV" and "YYYY/YYYYMMDD.SUM" (with its size); stops when @p fn
 * returns false.
 */
static void for_each_data_file(bool (*fn)(const char *rel, size_t size, void *ctx), void *ctx)
{
	char path[PATH_MAX_LEN];
	struct fs_dir_t years;
	struct fs_dir_t days;
	struct fs_dirent year;
	struct fs_dirent day;
	bool more = true;

	path_of(path, "");
	fs_dir_t_init(&years);
	if (fs_opendir(&years, path) != 0) {
		return;
	}
	while (more && fs_readdir(&years, &year) == 0 && year.name[0] != '\0') {
		if (year.type != FS_DIR_ENTRY_DIR || strlen(year.name) != 4) {
			continue;
		}
		path_of(path, year.name);
		fs_dir_t_init(&days);
		if (fs_opendir(&days, path) != 0) {
			continue;
		}
		while (more && fs_readdir(&days, &day) == 0 && day.name[0] != '\0') {
			char rel[2 * sizeof(day.name) + 2];

			snprintf(rel, sizeof(rel), "%s/%s", year.name, day.name);
			if (day.type == FS_DIR_ENTRY_FILE && file_valid(rel)) {
				more = fn(rel, day.size, ctx);
			}
		}
		fs_closedir(&days);
	}
	fs_closedir(&years);
}

struct scan {
	uint32_t highest;
	int files;
};

static bool scan_file(const char *rel, size_t size, void *ctx)
{
	struct scan *scan = ctx;
	uint32_t seq;

	ARG_UNUSED(size);
	if (!is_sum(rel) && last_seq_in(rel, &seq) == 0) {
		scan->highest = MAX(scan->highest, seq);
		scan->files++;
	}
	return true;
}

/* No valid CURRENT.TXT: the highest seq of the last records of all data files. */
static uint32_t scan_all(bool pointer_missing)
{
	struct scan scan = {0};

	for_each_data_file(scan_file, &scan);
	if (pointer_missing && scan.files == 0) {
		LOG_INF("no data files yet");
	} else {
		LOG_WRN("%s " POINTER_FILE ": checked %d data files, last seq %u",
			pointer_missing ? "no" : "damaged", scan.files, scan.highest);
	}
	return scan.highest;
}

static bool add_size(const char *rel, size_t size, void *ctx)
{
	ARG_UNUSED(rel);
	*(uint64_t *)ctx += size;
	return true;
}

/*
 * Oldest data file by name (names sort by date), never the file being written. The folder 2000 holds
 * readings with uncertain time, which may be recent: it is used only when no other file is left.
 */
struct oldest {
	bool uncertain; /* look in 2000 only */
	char rel[REL_BUF];
	size_t size;
};

static bool find_oldest(const char *rel, size_t size, void *ctx)
{
	struct oldest *o = ctx;
	bool in_2000 = strncmp(rel, "2000/", 5) == 0;

	/* Never the day being written: its data file nor its summaries (the same name up to the dot). */
	if (in_2000 == o->uncertain && strncmp(rel, file_rel, 13) != 0 &&
	    (o->rel[0] == '\0' || strcmp(rel, o->rel) < 0)) {
		strcpy(o->rel, rel);
		o->size = size;
	}
	return true;
}

/* Delete the oldest data file (and its year folder once empty). @return false if there is none. */
static bool delete_oldest(void)
{
	char path[PATH_MAX_LEN];
	char year[5] = {0};
	struct oldest o = {.uncertain = false};
	struct fs_dir_t dir;
	struct fs_dirent entry;

	for_each_data_file(find_oldest, &o);
	if (o.rel[0] == '\0') {
		o.uncertain = true;
		for_each_data_file(find_oldest, &o);
	}
	if (o.rel[0] == '\0') {
		return false;
	}
	path_of(path, o.rel);
	if (fs_unlink(path) != 0) {
		return false;
	}
	used_bytes = used_bytes > o.size ? used_bytes - o.size : 0;
	LOG_WRN("data limit reached: deleted %s (%u KB)", o.rel, (unsigned int)DIV_ROUND_UP(o.size, 1024));
	/* file= relative to IMPLAB/, as in every event. */
	implab_event_code(IMPLAB_EVENT_DATA_DELETED, IMPLAB_ERROR_DATA_DELETED, "file=DATA/%s", o.rel);

	memcpy(year, o.rel, 4);
	path_of(path, year);
	fs_dir_t_init(&dir);
	if (fs_opendir(&dir, path) == 0) {
		bool empty = fs_readdir(&dir, &entry) != 0 || entry.name[0] == '\0';

		fs_closedir(&dir);
		if (empty) {
			fs_unlink(path);
		}
	}
	return true;
}

/* Default limit: CONFIG_IMPLAB_STORAGE_LIMIT_MB, or (0) the whole card except the reserve. */
static uint64_t default_limit(void)
{
	const uint64_t reserve = (uint64_t)CONFIG_IMPLAB_STORAGE_RESERVE_MB << 20;
	struct fs_statvfs st;

	if (CONFIG_IMPLAB_STORAGE_LIMIT_MB > 0) {
		return (uint64_t)CONFIG_IMPLAB_STORAGE_LIMIT_MB << 20;
	}
	if (fs_statvfs(mount, &st) != 0) {
		return UINT64_MAX;
	}
	uint64_t total = (uint64_t)st.f_frsize * st.f_blocks;

	return total > reserve ? total - reserve : total / 2;
}

/* Keep the data within the limit and leave the reserve free for logs and the user's files. */
static void enforce_limit(void)
{
	const uint64_t reserve = (uint64_t)CONFIG_IMPLAB_STORAGE_RESERVE_MB << 20;
	struct fs_statvfs st;

	while (used_bytes > limit_bytes && delete_oldest()) {
	}
	while (reserve > 0 && fs_statvfs(mount, &st) == 0 && (uint64_t)st.f_frsize * st.f_bfree < reserve &&
	       delete_oldest()) {
	}
}

/* See tail.h: everything after the last "\n" is cut off. */
off_t storage_cut_tail(struct fs_file_t *f, const char *name)
{
	off_t size = fs_seek(f, 0, FS_SEEK_END) == 0 ? fs_tell(f) : -EIO;
	off_t pos = size;
	off_t keep = 0;

	if (size <= 0) {
		return size;
	}
	while (pos > 0 && keep == 0) {
		off_t from = pos > CHUNK ? pos - CHUNK : 0;
		ssize_t n;

		if (fs_seek(f, from, FS_SEEK_SET) != 0 || (n = fs_read(f, buf, pos - from)) < 0) {
			return -EIO;
		}
		for (ssize_t i = n - 1; i >= 0; i--) {
			if (buf[i] == '\n') {
				keep = from + i + 1;
				break;
			}
		}
		pos = from;
	}
	if (keep < size) {
		if (keep > 0) {
			LOG_WRN("%s: removed %d B after the last complete line", name, (int)(size - keep));
		} else {
			LOG_WRN("%s: no complete line, file emptied", name);
		}
		if (fs_truncate(f, keep) != 0) {
			return -EIO;
		}
	}
	return fs_seek(f, 0, FS_SEEK_END) == 0 ? keep : -EIO;
}

static int close_file(void)
{
	int ret = 0;

	if (file_open) {
		ret = fs_sync(&file);
		fs_close(&file);
		file_open = false;
		dirty = false;
	}
	return ret;
}

/* Continue in the data file @p rel; CURRENT.TXT is updated before anything is written to it. */
static int switch_file(const char *rel)
{
	char path[PATH_MAX_LEN];
	char year[5] = {0};
	int ret;

	close_file();
	memcpy(year, rel, 4);
	ret = make_dir(year);
	if (ret == 0) {
		ret = pointer_write(rel, next_seq);
	}
	if (ret != 0) {
		return ret;
	}
	path_of(path, rel);
	fs_file_t_init(&file);
	ret = fs_open(&file, path, FS_O_CREATE | FS_O_RDWR);
	if (ret != 0) {
		return ret;
	}
	file_open = true;
	strcpy(file_rel, rel);

	off_t size = storage_cut_tail(&file, file_rel);

	ret = size < 0 ? (int)size : 0;
	if (size == 0) {
		static const char header[] = IMPLAB_RECORD_HEADER IMPLAB_LINE_END;

		ret = fs_write(&file, header, sizeof(header) - 1) == sizeof(header) - 1 ? 0 : -EIO;
		used_bytes += sizeof(header) - 1;
		dirty = true;
	}
	if (ret != 0) {
		close_file();
	}
	return ret;
}

int implab_storage_open(const char *mount_point)
{
	char rel[REL_BUF];
	uint32_t floor_seq;
	uint32_t last;
	int ret;

	if (mount_point == NULL || strlen(mount_point) >= MOUNT_MAX) {
		return -EINVAL;
	}
	implab_storage_close();
	strcpy(mount, mount_point);

	ret = make_dir("IMPLAB");
	if (ret == 0) {
		ret = format_check();
		if (ret == -ENOTSUP) {
			return ret; /* nothing more is written to this card */
		}
	}
	if (ret == 0) {
		ret = make_dir("");
	}
	if (ret != 0) {
		LOG_ERR("cannot create " DATA_DIR " (%d)", ret);
		return ret;
	}

	ret = pointer_read(rel, &floor_seq);
	file_rel[0] = '\0';
	if (ret == 0) {
		/* Protected from deletion like the file being written. */
		strcpy(file_rel, rel);
		next_seq = floor_seq;
		if (last_seq_in(rel, &last) == 0 && last >= next_seq) {
			next_seq = last + 1;
		}
	} else {
		next_seq = scan_all(ret == -ENOENT) + 1;
	}
	if (next_seq == 0) {
		next_seq = 1;
	}
	is_open = true;
	last_sync = k_uptime_get();
	used_bytes = 0;
	for_each_data_file(add_size, &used_bytes);
	limit_bytes = default_limit();
	enforce_limit();
	LOG_INF("storage on %s, next seq %u, data %u KB of %u KB", mount, next_seq,
		(unsigned int)(used_bytes / 1024), (unsigned int)MIN(limit_bytes / 1024, UINT32_MAX));
	return 0;
}

/* Write the summaries of the window counted so far to its day's .SUM file. */
static int write_summaries(void)
{
	struct implab_datetime w;
	size_t n = summary_pending(&w);
	char rel[REL_BUF];
	char path[PATH_MAX_LEN];
	static char line[IMPLAB_RECORD_LINE_MAX + 16]; /* static: off the card thread stack */
	struct fs_file_t f;
	int ret;

	if (n == 0) {
		return 0;
	}
	snprintf(rel, sizeof(rel), "%04u/%04u%02u%02u.SUM", w.year, w.year, w.month, w.day);
	path_of(path, rel);
	fs_file_t_init(&f);
	ret = fs_open(&f, path, FS_O_CREATE | FS_O_RDWR);
	if (ret != 0) {
		return ret; /* kept: written with the next window */
	}
	off_t size = storage_cut_tail(&f, rel);

	ret = size < 0 ? (int)size : 0;
	if (size == 0) {
		static const char header[] = IMPLAB_SUMMARY_HEADER IMPLAB_LINE_END;

		ret = fs_write(&f, header, sizeof(header) - 1) == (ssize_t)sizeof(header) - 1 ? 0 : -EIO;
		used_bytes += sizeof(header) - 1;
	}
	for (size_t i = 0; i < n && ret == 0; i++) {
		struct implab_summary s;

		summary_get(i, &s);
		int len = implab_summary_format(&s, line, sizeof(line));

		if (len > 0) {
			ret = fs_write(&f, line, len) == len ? 0 : -EIO;
			used_bytes += len;
		}
	}
	if (ret == 0) {
		ret = fs_sync(&f);
	}
	fs_close(&f);
	if (ret == 0) {
		summary_clear();
	}
	return ret;
}

/* Uptime of the first value counted since the summaries were last written. */
static int64_t pending_since_ms;

/* Count a written value in its 15 minutes; a later window first writes the one before. */
static void summarise(const struct implab_record *rec)
{
	struct implab_datetime w;

	if (!summary_window(rec, &w)) {
		return;
	}
	if (summary_is_later(&w) && write_summaries() != 0) {
		LOG_WRN("summaries not written");
		summary_clear(); /* not counted into the next window */
	}
	struct implab_datetime counted;

	if (summary_pending(&counted) == 0) {
		pending_since_ms = k_uptime_get();
	}
	summary_add(rec, &w);
}

int64_t implab_storage_append(const struct implab_record *values, size_t n)
{
	static char line[IMPLAB_RECORD_LINE_MAX + 1]; /* static: off the card thread stack */
	char rel[REL_BUF];
	int ret;

	if (!is_open) {
		return -ENODEV;
	}
	if (values == NULL || n == 0 || n > IMPLAB_STORAGE_MAX_VALUES) {
		return -EINVAL;
	}
	/* Check all values first, so a measurement is never written in part because of a bad value. */
	for (size_t i = 0; i < n; i++) {
		ret = implab_record_format(&values[i], line, sizeof(line));
		if (ret < 0) {
			return ret;
		}
	}

	rel_for(&values[0].time, rel);
	if (!file_open || strcmp(rel, file_rel) != 0) {
		ret = switch_file(rel);
		if (ret != 0) {
			return ret;
		}
	}

	uint32_t seq = next_seq;

	for (size_t i = 0; i < n; i++) {
		struct implab_record rec = values[i];

		rec.seq = seq;
		ret = implab_record_format(&rec, line, sizeof(line));
		if (fs_write(&file, line, ret) != ret) {
			close_file();
			return -EIO;
		}
		used_bytes += ret;
		summarise(&rec);
	}
	next_seq++;
	dirty = true;
	if (used_bytes > limit_bytes) {
		enforce_limit();
	}
	return seq;
}

#if !defined(CONFIG_IMPLAB_STORAGE_CARD)
/* No card thread (tests): the job runs at once on the opened storage. */
int implab_storage_job(implab_storage_job_fn run, void *arg)
{
	if (run == NULL) {
		return -EINVAL;
	}
	return is_open ? run(mount, arg) : -ENODEV;
}
#endif

int implab_storage_tick(void)
{
	int64_t now = k_uptime_get();
	struct implab_datetime clock;
	struct implab_datetime w;

	/*
	 * The 15 minutes are over (and no value came since): write their summaries now. Within the window, the
	 * part counted so far after CONFIG_IMPLAB_STORAGE_SUMMARY_WRITE_S, so a power loss loses little.
	 */
	if (is_open && summary_pending(&w) > 0 &&
	    ((implab_clock_is_set() && implab_clock_get(&clock) == 0 &&
	      implab_datetime_seconds(&clock) >= implab_datetime_seconds(&w) + IMPLAB_SUMMARY_MINUTES * 60) ||
	     now - pending_since_ms >= CONFIG_IMPLAB_STORAGE_SUMMARY_WRITE_S * 1000LL)) {
		write_summaries();
	}

	if (!file_open || !dirty || now - last_sync < CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S * 1000LL) {
		return 0;
	}
	last_sync = now;
	dirty = false;
	return fs_sync(&file);
}

int implab_storage_close(void)
{
	if (is_open) {
		write_summaries(); /* the window so far (a reader adds up two lines of a window) */
	}
	summary_reset();
	int ret = close_file();

	is_open = false;
	return ret;
}

uint32_t implab_storage_next_seq(void)
{
	return next_seq;
}

int implab_storage_set_limit(uint64_t bytes)
{
	if (!is_open) {
		return -ENODEV;
	}
	limit_bytes = bytes > 0 ? bytes : default_limit();
	enforce_limit();
	return 0;
}

void implab_storage_usage(struct implab_storage_usage *usage)
{
	uint64_t pct = limit_bytes > 0 ? used_bytes * 100 / limit_bytes : 100;

	usage->used_bytes = used_bytes;
	usage->limit_bytes = limit_bytes;
	usage->level = pct >= 90 ? IMPLAB_STORAGE_CRITICAL : pct >= 80 ? IMPLAB_STORAGE_WARNING : IMPLAB_STORAGE_OK;
}
