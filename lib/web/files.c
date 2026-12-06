/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Files of the card for the local page (see include/implab/webfiles.h). Each step is a job of the card
 * thread (implab_storage_job()). A list opens its folder again at every part; a download keeps its file
 * open, so a part is only a read (no path lookup, no seek through the cluster chain). A removed card ends
 * the list or the download with an error.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/fs/fs.h>
#include <zephyr/sys/util.h>

#include <implab/storage.h>
#include <implab/webfiles.h>

#define FOLDER       "IMPLAB"
#define CARD_PATH    48  /* "/SD:/IMPLAB/DATA/2026/20261127.CSV" */
#define ENTRY_MAX    64  /* one entry of the JSON list */
#define TAIL_CHUNK   256 /* looking for the last complete line, from the end */

static bool digits(const char *s, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (s[i] < '0' || s[i] > '9') {
			return false;
		}
	}
	return true;
}

bool implab_web_file_valid(const char *p)
{
	size_t len;

	if (p == NULL) {
		return false;
	}
	len = strlen(p);
	if (strcmp(p, "EVENTS.CSV") == 0 || strcmp(p, "NODES.CSV") == 0 || strcmp(p, "FORMAT.TXT") == 0) {
		return true;
	}
	/* LOG/LOG0.LOG ... LOG/LOG99.LOG */
	if ((len == 12 || len == 13) && strncmp(p, "LOG/LOG", 7) == 0 && digits(&p[7], len - 11) &&
	    strcmp(&p[len - 4], ".LOG") == 0) {
		return true;
	}
	/* DATA/2026/20261127.CSV or .SUM, the day in its own year */
	return len == 22 && strncmp(p, "DATA/", 5) == 0 && digits(&p[5], 4) && p[9] == '/' && digits(&p[10], 8) &&
	       strncmp(&p[5], &p[10], 4) == 0 && (strcmp(&p[18], ".CSV") == 0 || strcmp(&p[18], ".SUM") == 0);
}

bool implab_web_dir_valid(const char *dir)
{
	return dir != NULL &&
	       (dir[0] == '\0' || (strlen(dir) == 9 && strncmp(dir, "DATA/", 5) == 0 && digits(&dir[5], 4)));
}

/* The folders of the card a list goes through, in order. */
struct source {
	const char *folder; /* below IMPLAB/ ("" = IMPLAB itself) */
	bool dirs;          /* lists its year folders instead of files */
};

static const struct source root_sources[] = {{"", false}, {"LOG", false}, {"DATA", true}};

void implab_web_list_begin(struct implab_web_list *l, const char *dir)
{
	memset(l, 0, sizeof(*l));
	snprintf(l->dir, sizeof(l->dir), "%s", implab_web_dir_valid(dir) ? dir : "");
}

struct list_step {
	struct implab_web_list *l;
	char *buf;
	size_t size;
	size_t len;
};

/* Add @p text to the list; false if it does not fit (with room for the closing "]"). */
static bool add(struct list_step *s, const char *text)
{
	size_t n = strlen(text);

	if (s->len + n + 2 > s->size) {
		return false;
	}
	memcpy(&s->buf[s->len], text, n);
	s->len += n;
	return true;
}

/* List one folder from entry l->next on. @return false when the buffer is full. */
static bool list_folder(struct list_step *s, const char *mount, const struct source *src)
{
	char path[CARD_PATH];
	char rel[IMPLAB_WEB_PATH_MAX + 8];
	char entry[ENTRY_MAX];
	struct fs_dir_t dir;
	struct fs_dirent e;
	uint16_t index = 0;
	bool room = true;

	snprintf(path, sizeof(path), "%s/" FOLDER "%s%s", mount, src->folder[0] != '\0' ? "/" : "", src->folder);
	fs_dir_t_init(&dir);
	if (fs_stat(path, &e) != 0 || fs_opendir(&dir, path) != 0) {
		return true; /* no such folder (yet): nothing in it (checked first, opening it would log an error) */
	}
	while (fs_readdir(&dir, &e) == 0 && e.name[0] != '\0') {
		snprintf(rel, sizeof(rel), "%s%s%s", src->folder, src->folder[0] != '\0' ? "/" : "", e.name);
		if (src->dirs) {
			if (e.type != FS_DIR_ENTRY_DIR || !implab_web_dir_valid(rel)) {
				continue;
			}
			snprintf(entry, sizeof(entry), "%s{\"path\":\"%s\",\"dir\":true}", s->l->any ? "," : "", rel);
		} else {
			if (e.type != FS_DIR_ENTRY_FILE || !implab_web_file_valid(rel)) {
				continue;
			}
			snprintf(entry, sizeof(entry), "%s{\"path\":\"%s\",\"size\":%u}", s->l->any ? "," : "", rel,
				 (unsigned int)e.size);
		}
		if (index++ < s->l->next) {
			continue; /* listed in an earlier part */
		}
		if (!add(s, entry)) {
			room = false;
			break;
		}
		s->l->any = true;
		s->l->next = index;
	}
	fs_closedir(&dir);
	return room;
}

static int list_job(const char *mount, void *arg)
{
	struct list_step *s = arg;
	struct implab_web_list *l = s->l;
	const struct source *sources = root_sources;
	size_t count = ARRAY_SIZE(root_sources);
	struct source year = {l->dir, false};

	if (l->dir[0] != '\0') {
		sources = &year;
		count = 1;
	}
	if (!l->started) {
		add(s, "[");
		l->started = true;
	}
	for (; l->part < count; l->part++, l->next = 0) {
		if (!list_folder(s, mount, &sources[l->part])) {
			return 0; /* full: the rest in the next part */
		}
	}
	s->buf[s->len++] = ']'; /* add() always left room for it */
	l->done = true;
	return 0;
}

int implab_web_list_next(struct implab_web_list *l, char *buf, size_t size)
{
	struct list_step s = {.l = l, .buf = buf, .size = size};

	if (l->done) {
		return 0;
	}
	if (size < ENTRY_MAX + 2) {
		return -EINVAL;
	}
	int err = implab_storage_job(list_job, &s);

	return err != 0 ? err : (int)s.len;
}

/* The card path of a file of the list. */
static void card_path(char *path, const char *mount, const char *rel)
{
	snprintf(path, CARD_PATH, "%s/" FOLDER "/%s", mount, rel);
}

/*
 * Open the file and find where it ends now: after its last "\n" (a line still being written is left out).
 * The file stays open, at its start, for the parts (read_job()).
 */
static int begin_job(const char *mount, void *arg)
{
	static char tail[TAIL_CHUNK];
	struct implab_web_file *f = arg;
	char path[CARD_PATH];
	struct fs_dirent st;
	int64_t to;
	int err;

	card_path(path, mount, f->path);
	if (fs_stat(path, &st) != 0 || st.type != FS_DIR_ENTRY_FILE) {
		return -ENOENT;
	}
	fs_file_t_init(&f->file);
	err = fs_open(&f->file, path, FS_O_READ);
	if (err != 0) {
		return err;
	}
	f->end = 0;
	for (to = (int64_t)st.size; to > 0 && f->end == 0;) {
		int64_t from = MAX(to - TAIL_CHUNK, 0);
		ssize_t n;

		if (fs_seek(&f->file, from, FS_SEEK_SET) != 0 ||
		    (n = fs_read(&f->file, tail, (size_t)(to - from))) <= 0) {
			err = -EIO;
			break;
		}
		for (ssize_t i = n - 1; i >= 0; i--) {
			if (tail[i] == '\n') {
				f->end = from + i + 1;
				break;
			}
		}
		to = from;
	}
	if (err == 0) {
		err = fs_seek(&f->file, 0, FS_SEEK_SET);
	}
	if (err != 0) {
		fs_close(&f->file);
		return err;
	}
	f->open = true;
	return 0;
}

static int end_job(const char *mount, void *arg)
{
	struct implab_web_file *f = arg;

	ARG_UNUSED(mount);
	return fs_close(&f->file);
}

void implab_web_file_end(struct implab_web_file *f)
{
	if (f->open) {
		/* Also when the card is gone meanwhile (-ENODEV): the handle is of no use then either. */
		(void)implab_storage_job(end_job, f);
		f->open = false;
	}
}

int implab_web_file_begin(struct implab_web_file *f, const char *path)
{
	implab_web_file_end(f); /* a download not ended (the client went away unnoticed) */
	memset(f, 0, sizeof(*f));
	if (!implab_web_file_valid(path)) {
		return -ENOENT;
	}
	snprintf(f->path, sizeof(f->path), "%s", path);
	return implab_storage_job(begin_job, f);
}

struct read_step {
	struct implab_web_file *f;
	uint8_t *buf;
	size_t size;
};

/* The next part: only a read, the file is open at the right place. */
static int read_job(const char *mount, void *arg)
{
	struct read_step *r = arg;
	size_t want = (size_t)MIN((int64_t)r->size, r->f->end - r->f->pos);
	ssize_t n;

	ARG_UNUSED(mount);
	if (want == 0) {
		return 0;
	}
	n = fs_read(&r->f->file, r->buf, want);
	if (n < 0) {
		return (int)n;
	}
	if (n == 0) {
		return -EIO; /* shorter than when it began */
	}
	r->f->pos += n;
	return (int)n;
}

int implab_web_file_next(struct implab_web_file *f, uint8_t *buf, size_t size)
{
	struct read_step r = {.f = f, .buf = buf, .size = size};

	if (!f->open || f->pos >= f->end) {
		return 0;
	}
	return implab_storage_job(read_job, &r);
}
