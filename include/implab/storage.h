/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reading storage on the SD card (doc/devices.en.md, "Data storage on the SD card"; the format: doc/card.en.md).
 *
 * Files below the mount point:
 *
 *   IMPLAB/DATA/2026/20261121.CSV   one file per day, a folder per year (records: include/implab/record.h)
 *   IMPLAB/DATA/2000/20000101.CSV   readings with uncertain time (the clock was not set)
 *   IMPLAB/DATA/CURRENT.TXT         the file being written and the seq at the moment it was chosen
 *   IMPLAB/FORMAT.TXT               "implab card format 1": the layout of the files on the card
 *
 * Every line ends with CR LF (IMPLAB_LINE_END, include/implab/record.h). The format number changes only
 * when an older firmware would read the files wrong; a card of a newer format is not written at all, so
 * its data stays as it is (an older firmware does not know its layout).
 *
 * Append-only. The next seq comes from the last valid record of the file named in CURRENT.TXT (at least
 * the seq stored there), so it never repeats, also when the clock was set back. Without a valid
 * CURRENT.TXT the last records of all files are checked. A line cut by power loss (also zeros left at the
 * end of the file) is removed when the file is opened again.
 *
 * Data limit (CONFIG_IMPLAB_STORAGE_LIMIT_MB, by default the whole card except
 * CONFIG_IMPLAB_STORAGE_RESERVE_MB): above it the oldest daily files are deleted, the oldest date first;
 * the folder 2000 (uncertain time, possibly recent data) only when no other file is left; never the file
 * being written. The reserve is also kept free when other files fill the card. Every deletion is logged.
 *
 * The functions up to implab_storage_next_seq() are not thread safe: only the SD card thread uses them
 * (implab_storage_start()). Other threads pass measurements with implab_storage_submit() and read the
 * state with implab_storage_status().
 */

#ifndef IMPLAB_STORAGE_H_
#define IMPLAB_STORAGE_H_

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/sys/atomic.h>

#include <implab/record.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Most values in one measurement (e.g. temperature, humidity, pressure). */
#define IMPLAB_STORAGE_MAX_VALUES 8

/**
 * Layout of the files on the card written by this firmware (IMPLAB/FORMAT.TXT). A card without FORMAT.TXT but with
 * IMPLAB/EVENTS.CSV is of an unknown layout (written by something else): it is not written, like a newer one.
 */
#define IMPLAB_STORAGE_FORMAT 1

/**
 * Start using the file system mounted at @p mount_point (e.g. "/SD:"): check IMPLAB/FORMAT.TXT (written if
 * missing), create the folders if needed and find the next seq. Nothing is ever formatted or deleted.
 *
 * @retval 0         Success.
 * @retval -ENOTSUP  The card has a newer or unknown format, or a FORMAT.TXT that cannot be read: nothing is
 *                   written.
 * @retval <0        The file system cannot be used (e.g. -EIO, card removed).
 */
int implab_storage_open(const char *mount_point);

/**
 * Store one measurement: @p n values (1..IMPLAB_STORAGE_MAX_VALUES) measured together. They get one
 * common seq (the seq fields of @p values are ignored); the file is chosen by the time of the first value.
 * The data reaches the card at the latest after CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S
 * (implab_storage_tick()) or on implab_storage_close().
 *
 * @return the seq of the measurement (>= 1), or
 * @retval -EINVAL A value is not a valid record (nothing is written).
 * @retval -ENODEV Storage is not open.
 * @retval <0      Writing failed (e.g. card removed).
 */
int64_t implab_storage_append(const struct implab_record *values, size_t n);

/** Write buffered data to the card if CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S has passed. Call often. */
int implab_storage_tick(void);

/** Write buffered data to the card and stop using the file system (before unmounting it). */
int implab_storage_close(void);

/** How full the data limit is. */
enum implab_storage_level {
	IMPLAB_STORAGE_OK,
	IMPLAB_STORAGE_WARNING,  /**< at least 80% of the limit used */
	IMPLAB_STORAGE_CRITICAL, /**< at least 90% of the limit used; the oldest data goes at 100% */
};

struct implab_storage_usage {
	uint64_t used_bytes;  /**< all data files */
	uint64_t limit_bytes; /**< data limit */
	enum implab_storage_level level;
};

/**
 * Change the data limit (0 = back to the default from Kconfig); data above it is deleted at once.
 *
 * @retval 0       Success.
 * @retval -ENODEV Storage is not open.
 */
int implab_storage_set_limit(uint64_t bytes);

/** Current use of the data limit. */
void implab_storage_usage(struct implab_storage_usage *usage);

/** @return the seq the next measurement will get. */
uint32_t implab_storage_next_seq(void);

/*
 * Summaries of 15 minutes (IMPLAB/DATA/YYYY/YYYYMMDD.SUM, next to the day's data file): for each quantity
 * of each node the number of values, minimum, maximum and average, for the charts on the screen (an overview;
 * the data files keep every value). Values with uncertain time are left out. The window being counted is
 * written in parts (every CONFIG_IMPLAB_STORAGE_SUMMARY_WRITE_S, and at a card removal), so a window may have
 * several lines; a reader adds them up.
 *
 *   time,node,sensor,quantity,count,min,max,avg,crc
 *   2026-11-25T10:00:00+01:00,1,i2c0-38,temperature,90,24.81,25.31,25.02,<crc>
 */
#define IMPLAB_SUMMARY_HEADER "time,node,sensor,quantity,count,min,max,avg,crc"
#define IMPLAB_SUMMARY_MINUTES 15

struct implab_summary {
	struct implab_datetime time; /**< start of the 15 minutes (local, with its offset) */
	uint16_t node;
	char sensor[IMPLAB_RECORD_NAME_MAX + 1];
	char quantity[IMPLAB_RECORD_NAME_MAX + 1];
	uint32_t count;
	uint8_t decimals;
	int32_t min;
	int32_t max;
	int32_t avg;
};

/** One line of a .SUM file ending with "\n". @return its length or -EINVAL / -ENOSPC. */
int implab_summary_format(const struct implab_summary *s, char *buf, size_t size);

/** Read one line of a .SUM file. @return 0, -EBADMSG (checksum) or -EINVAL (not a summary, e.g. the header). */
int implab_summary_parse(const char *line, struct implab_summary *s);

/*
 * Charts on the screen (an overview; exact charts come from the data files on a PC or the server): one
 * quantity of one node in points of equal time.
 *
 *   1 h:   60 points of 1 min, from the data file of the day (every value)
 *   24 h:  96 points of 15 min, from the summaries (.SUM)
 *   7 d:  168 points of 1 h, from the summaries
 *
 * For 24 h and 7 d the 15 minutes being counted now come from the data file of today (their summaries may
 * be written only in part); a day without summaries (e.g. its .SUM file deleted) from its data
 * file. Times without data stay gaps in the line.
 *
 * implab_chart_next_file() gives the files to read, newest first; each is read back with
 * implab_storage_lines_back() (in the SD card thread: implab_storage_read_start()) with implab_chart_line()
 * and the chart as user data, until the data is older than the chart. A file that is missing (-ENOENT) is
 * told with implab_chart_missing(): for a .SUM file the next file is the data file of that day.
 */
enum implab_chart_range {
	IMPLAB_CHART_1H,
	IMPLAB_CHART_24H,
	IMPLAB_CHART_7D,
};

#define IMPLAB_CHART_POINTS_MAX 168

struct implab_chart_point {
	uint32_t count; /**< values (0: no data, a gap in the line) */
	int32_t min;
	int32_t max;
	int64_t sum;    /**< average = sum / count */
};

struct implab_chart {
	uint16_t node;
	char sensor[IMPLAB_RECORD_NAME_MAX + 1];
	char quantity[IMPLAB_RECORD_NAME_MAX + 1];
	uint8_t range;    /**< enum implab_chart_range */
	uint16_t points;
	uint32_t step_s;  /**< seconds of one point */
	int64_t start_s;  /**< UTC seconds where point 0 begins (implab_datetime_seconds()) */
	int64_t local_s;  /**< the same in local time, for the time labels */
	uint8_t decimals; /**< of the values (from the data) */
	bool any;         /**< any value found */
	bool done;        /**< data older than the chart was reached */
	uint8_t day;      /**< the next file: days before the end */
	uint8_t file;     /**< what the file being read is (internal) */
	bool tail_read;   /**< the 15 minutes of now were read from today's data file */
	bool missing;     /**< the last .SUM was missing: its day's data file next */
	int64_t split_s;  /**< UTC seconds: summaries before, data from the data file after (24 h, 7 d) */
	int64_t end_local_s; /**< local seconds of the end */
	struct implab_chart_point p[IMPLAB_CHART_POINTS_MAX];
};

/** Start a chart of @p range ending at @p end (now, local with its offset). */
void implab_chart_begin(struct implab_chart *c, uint16_t node, const char *sensor, const char *quantity,
			uint8_t range, const struct implab_datetime *end);

/** The next file to read ("IMPLAB/DATA/2026/20261125.CSV"), newest first. @return false when there is none. */
bool implab_chart_next_file(struct implab_chart *c, char *path, size_t size);

/** The file implab_chart_next_file() gave last is missing on the card. */
void implab_chart_missing(struct implab_chart *c);

/** Line callback for implab_storage_lines_back() with the chart as @p user. */
bool implab_chart_line(const char *line, void *user);

/*
 * Inline: also used without lib/storage (the screens' builds without the card, their tests on a PC).
 */

/** The average of @p sum over @p count (> 0), rounded half away from zero. */
static inline int32_t implab_chart_avg(int64_t sum, uint32_t count)
{
	return (int32_t)((sum + (sum >= 0 ? 1 : -1) * (int64_t)(count / 2)) / (int64_t)count);
}

/** The average of a point (count > 0). */
static inline int32_t implab_chart_point_avg(const struct implab_chart_point *p)
{
	return implab_chart_avg(p->sum, p->count);
}

/** Min, max and average of the whole time shown (the screen and the local page). */
struct implab_chart_stats {
	int32_t min, max, avg;
	uint32_t count; /**< values (0: no data) */
};

static inline void implab_chart_stats(const struct implab_chart *c, struct implab_chart_stats *s)
{
	int64_t sum = 0;

	*s = (struct implab_chart_stats){0};
	for (uint16_t i = 0; i < c->points && i < IMPLAB_CHART_POINTS_MAX; i++) {
		const struct implab_chart_point *p = &c->p[i];

		if (p->count == 0) {
			continue;
		}
		s->min = s->count == 0 ? p->min : (p->min < s->min ? p->min : s->min);
		s->max = s->count == 0 ? p->max : (p->max > s->max ? p->max : s->max);
		s->count += p->count;
		sum += p->sum;
	}
	if (s->count > 0) {
		s->avg = implab_chart_avg(sum, s->count);
	}
}

/*
 * Reading files back, newest first (history on the screen: events, a node's warnings, readings). Files are
 * read from the end in small chunks, so a long file costs neither time nor RAM.
 */

/** Longest line handed out by implab_storage_lines_back() (a longer one is skipped). */
#define IMPLAB_STORAGE_LINE_MAX 240

/**
 * Called for each line, newest first (without "\n"). @return false to stop (e.g. a page is full).
 */
typedef bool (*implab_storage_line_fn)(const char *line, void *user);

/**
 * Hand out the lines of the file @p path that come before @p *pos, newest first, until @p line returns
 * false or the start of the file. @p *pos < 0 starts at the end; afterwards it is the start of the oldest
 * line handed out (0 = the start of the file was reached), so the next call goes on before it. A line
 * still being written (no "\n" yet) at the end is left out.
 * Not thread safe: the SD card thread only (implab_storage_read_start()), or tests.
 * @return the number of lines handed out, or a negative error (e.g. -ENOENT: no such file).
 */
int implab_storage_lines_back(const char *path, int64_t *pos, implab_storage_line_fn line, void *user);

/* SD card thread (CONFIG_IMPLAB_STORAGE_CARD) */

enum implab_card_state {
	IMPLAB_CARD_NONE,   /**< the board has no SD card support */
	IMPLAB_CARD_ABSENT, /**< no card */
	IMPLAB_CARD_OK,     /**< card mounted, data is written */
	IMPLAB_CARD_NO_FAT, /**< no FAT file system found (or the card did not start properly: reinsert it);
			     *   never formatted automatically */
	IMPLAB_CARD_ERROR,  /**< card present but cannot be written (E4101): not used until taken out */
	IMPLAB_CARD_NEWER,  /**< written by a firmware with a newer format (IMPLAB/FORMAT.TXT): not written */
};

struct implab_storage_status {
	enum implab_card_state card;
	uint32_t card_mb;                   /**< card capacity */
	uint32_t free_kb;                   /**< free space on the card (updated every few minutes) */
	struct implab_storage_usage usage;  /**< valid while card == IMPLAB_CARD_OK */
	uint32_t next_seq;
	uint32_t queued_values;             /**< waiting in RAM for the card */
	uint32_t lost_values;               /**< dropped because the RAM queue was full (since start) */
};

/** Called by the SD card thread around every use of the card (e.g. pause drawing on a shared SPI bus). */
typedef void (*implab_storage_bus_fn)(void);

/**
 * Check the card once (in the calling thread, e.g. before the display starts drawing) and start the SD
 * card thread: hot swap, writing queued measurements every CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S.
 *
 * @param bus_lock, bus_unlock May be NULL.
 */
int implab_storage_start(implab_storage_bus_fn bus_lock, implab_storage_bus_fn bus_unlock);

/**
 * Queue one measurement (@p n values measured together) for the card; any thread. The seq and the node
 * name are set when it is written. When the queue (CONFIG_IMPLAB_STORAGE_QUEUE_VALUES) is full, the
 * oldest whole measurements are dropped and counted as lost.
 *
 * @retval 0       Success.
 * @retval -EINVAL Invalid values or @p n.
 */
int implab_storage_submit(const struct implab_record *values, size_t n);

/** Current state of the card and the storage; any thread. */
void implab_storage_status(struct implab_storage_status *status);

/**
 * A request to read a file of the card back (implab_storage_lines_back()) in the SD card thread, so the
 * screen never waits for the card (starting a card can take seconds). Keep it in static storage: the
 * card thread uses it until implab_storage_read_done(), also when the screen that asked is gone; the
 * @p line callback runs in the card thread and must not touch the screen. implab_storage_read_cancel()
 * stops it at the next line (a screen left during a reading).
 */
struct implab_storage_read {
	const char *path;            /**< below the card, e.g. "IMPLAB/EVENTS.CSV" */
	int64_t pos;                 /**< in and out, as in implab_storage_lines_back() (-1: from the end) */
	implab_storage_line_fn line; /**< called for each line, newest first */
	void *user;
	int result;                  /**< lines handed out, or -ENODEV (no card in use), -ECANCELED or a file error */
	atomic_t busy;               /**< set from the start until the card thread is done */
	atomic_t cancel;             /**< set by implab_storage_read_cancel(), cleared by the next start */
};

/**
 * Work on the card, e.g. the local page reading a file: @p run gets the mount point (e.g. "/SD:").
 * @see implab_storage_job()
 */
typedef int (*implab_storage_job_fn)(const char *mount, void *arg);

/**
 * Run @p run(mount, @p arg) on the card in the SD card thread (like the reading requests) and wait until it
 * is done; any thread that may wait, but never the LVGL thread: the card thread takes the LVGL lock while
 * it starts a card. Without a card thread (tests) it runs at once on the storage opened with
 * implab_storage_open().
 * @return what @p run returned, or -ENODEV (no card in use).
 */
int implab_storage_job(implab_storage_job_fn run, void *arg);

/**
 * Run @p req on the file system mounted at @p mount: implab_storage_lines_back() of @p mount/path, stopped
 * at the next line once req->cancel is set (or not started if it is set already); a cancelled request ends
 * with -ECANCELED. Sets req->result and req->pos; leaves req->busy as it is. Not thread safe: the SD card
 * thread, or tests.
 */
void implab_storage_read_run(struct implab_storage_read *req, const char *mount);

#if defined(CONFIG_IMPLAB_STORAGE_CARD)
/** Queue @p req for the card thread; any thread. @return 0, or -EBUSY (still running or the queue full). */
int implab_storage_read_start(struct implab_storage_read *req);

/** @return true once the card thread is done with @p req (then its result and pos are valid). */
bool implab_storage_read_done(const struct implab_storage_read *req);

/**
 * Stop @p req at its next line, or before it starts; any thread. Does not wait: the card thread is done
 * with it soon after (implab_storage_read_done()). The lines handed out so far stay handed out.
 */
void implab_storage_read_cancel(struct implab_storage_read *req);
#else
/* No SD card on this build (e.g. the screen preview on a PC): every reading is done at once, no card. */
static inline int implab_storage_read_start(struct implab_storage_read *req)
{
	req->result = -ENODEV;
	return 0;
}
static inline bool implab_storage_read_done(const struct implab_storage_read *req)
{
	(void)req;
	return true;
}
static inline void implab_storage_read_cancel(struct implab_storage_read *req)
{
	(void)req;
}
#endif

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_STORAGE_H_ */
