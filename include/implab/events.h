/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Events and the recent log (doc/devices.en.md, "Data storage on the SD card"; the format: doc/card.en.md).
 *
 * Events are short notes for the user about what happened (start, time set, card removed, data limit,
 * ...). Each one is also written to the log, so the log shows what happened before and after it. Both
 * are kept in RAM: the SD card thread writes them to IMPLAB/EVENTS.CSV and IMPLAB/LOG/LOG0.LOG, and the
 * Logs screen shows the latest ones, also without a card.
 *
 * Never put sensitive data into events or log messages (PIN, password, API key, any secret). Record
 * that something happened ("wrong PIN"), never the data itself (doc/security.en.md).
 *
 * EVENTS.CSV, one event per line, readable in a spreadsheet:
 *
 *   time,flags,event,code,detail,crc
 *   2026-11-21T19:00:00+01:00,,boot,S0000,reset=power_on fw=0.0.1-dev build=0123456789ab,<crc>
 *   2026-11-21T19:02:11+01:00,,pin_wrong,E6901,attempt=1 by=web ip=192.168.0.23,<crc>
 *
 * Every event has its result code (include/implab/errors.h) in a column of its own: S0000 for an event without an
 * error (something happened: a card inserted, the time set), an E code for an error or a warning, kind 9 for
 * security. The detail has the rest, never the code.
 *
 * flags: letters, "U" = time uncertain (as in the data files; other upper-case letters are flags of a newer
 * firmware, ignored); crc: CRC-32 of the line up to the comma before it. The layout: doc/card.en.md.
 */

#ifndef IMPLAB_EVENTS_H_
#define IMPLAB_EVENTS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/sys/util.h>

#include <implab/clock.h>

#ifdef __cplusplus
extern "C" {
#endif

enum implab_event_code {
	IMPLAB_EVENT_BOOT,            /**< start; detail: reset cause, firmware, build */
	IMPLAB_EVENT_TIME_SET,        /**< the user set the time; detail: uptime, to place readings with flag U */
	IMPLAB_EVENT_CARD_INSERTED,   /**< a card is in use; detail: size */
	IMPLAB_EVENT_CARD_REMOVED,
	IMPLAB_EVENT_CARD_UNREADABLE, /**< no FAT file system or the card did not start properly */
	IMPLAB_EVENT_DATA_WARNING,    /**< 80% of the data limit */
	IMPLAB_EVENT_DATA_CRITICAL,   /**< 90% of the data limit */
	IMPLAB_EVENT_DATA_DELETED,    /**< oldest data deleted at the data limit; detail: file */
	IMPLAB_EVENT_VALUES_LOST,     /**< RAM queue was full while there was no card; detail: count */
	IMPLAB_EVENT_SETTING_CHANGED, /**< detail: the name of the setting, never its value */
	IMPLAB_EVENT_PIN_SET,         /**< a PIN was set or changed (never the digits) */
	IMPLAB_EVENT_PIN_REMOVED,
	IMPLAB_EVENT_PIN_WRONG,       /**< detail: attempt number since the last right PIN */
	IMPLAB_EVENT_PIN_LOCKED,      /**< too many wrong PINs; detail: wait in seconds */
	IMPLAB_EVENT_WIFI_CONNECTED,  /**< detail: the nexus's IPv4 address in the local network */
	IMPLAB_EVENT_WIFI_LOST,
	IMPLAB_EVENT_WIFI_FAILED,     /**< no detail: the code is the reason (E6101-E6104) */
	IMPLAB_EVENT_NODE_JOINED,     /**< detail: node_id, again=1 if it was known (never the key) */
	IMPLAB_EVENT_NODE_REMOVED,    /**< detail: node_id */
	IMPLAB_EVENT_NODE_ERROR,      /**< a node reports a sensor error; detail: node_id, code, sensor */
	IMPLAB_EVENT_NODE_ERROR_CLEARED, /**< the error ended; detail: node_id, the code that ended */
	IMPLAB_EVENT_NODE_COMMAND,    /**< a command for a node was queued; detail: node_id, command, argument */
	IMPLAB_EVENT_NODE_COMMAND_RESULT, /**< how a command ended; detail: node_id, command, argument, code */
	IMPLAB_EVENT_NODE_SILENT,     /**< no messages for 2 report intervals; detail: node_id, seconds quiet */
	IMPLAB_EVENT_NODE_BACK,       /**< a silent node sends again; detail: node_id */
	IMPLAB_EVENT_WARNING,         /**< a warning began; detail: node_id, quantity, limit=max or min, value */
	IMPLAB_EVENT_WARNING_CLEARED, /**< a warning ended; detail: node_id, quantity, limit=max or min */
	IMPLAB_EVENT_NODE_OFFLINE,    /**< the user set a node offline; detail: node_id */
	IMPLAB_EVENT_NODE_ONLINE,     /**< a node is online again; detail: node_id, by=user or by=messages */
	IMPLAB_EVENT_WEB_CERTIFICATE, /**< a new key and certificate of the local page (new fingerprint) */
	IMPLAB_EVENT_WEB_LOGIN,       /**< a login to the local page; detail: ip (never the PIN) */
	IMPLAB_EVENT_WEB_LOGOUT,      /**< its session ended; detail: by=user, screen, timeout, pin (PIN changed) or replaced */
	IMPLAB_EVENT_WEB_BUSY,        /**< another device was refused while the session is in use; detail: ip */
	IMPLAB_EVENT_WEB_DOWNLOAD,    /**< a file of the card is downloaded from the local page; detail: file */
	IMPLAB_EVENT_WEB_ENABLED,     /**< the local page was switched on; detail: auth=pin, or auth=none (open) */
	IMPLAB_EVENT_WEB_DISABLED,    /**< the local page was switched off */
	IMPLAB_EVENT_WIFI_AP_STARTED, /**< the nexus's own network is up (never its password) */
	IMPLAB_EVENT_WIFI_AP_JOINED,  /**< a device joined the own network; detail: devices, repeats (never its MAC) */
	IMPLAB_EVENT_WIFI_AP_LEFT,    /**< a device left the own network; detail: devices */
	IMPLAB_EVENT_SETTINGS_NEWER,  /**< settings of a newer firmware found at start; detail: format */
	IMPLAB_EVENT_CARD_NEWER,      /**< a card of a newer format (not written); detail: size_mb */
	IMPLAB_EVENT_NODE_REFUSED,    /**< messages of a node refused (E3901, E3902); detail: node, repeats */
	IMPLAB_EVENT_NODE_FIRMWARE,   /**< another firmware version on a node; detail: node, from, to */
	IMPLAB_EVENT_NODE_EVENT,      /**< an event a node sent (its code in the code column); detail: node, by the code */
	IMPLAB_EVENT_NODE_EVENT_CLEARED, /**< the end of a node's state (the same code as its beginning) */
	IMPLAB_EVENT_CARD_FAILED,     /**< the card is there but cannot be written (E4101); detail: size_mb */
	IMPLAB_EVENT_SETUP_STARTED,   /**< the setup mode began (include/implab/setup.h); detail: by */
	IMPLAB_EVENT_SETUP_ENDED,     /**< the setup mode ended; detail: reason (saved, timeout) */
	IMPLAB_EVENT_COUNT,
};

/**
 * Longest event detail (without the NUL): room for the longest one, the boot detail with a build of a tag,
 * "reset=power_on fw=0.0.1-dev build=0.1.0-12-g0123456789ab-dirty" (git describe, scripts/build_id.cmake).
 */
#define IMPLAB_EVENT_DETAIL_MAX 63

/*
 * Field names in the detail mean the same everywhere (doc/architecture.en.md, "Event details"):
 * devices=N a state (how many now), count=N how many items (values lost), repeats=K how many times the same thing
 * was not written since the previous entry. An event that may come again and again is written at most once per
 * IMPLAB_EVENT_REPEAT_EVERY_MS for each source (node and code, device): repeats is then always "per hour" and can
 * be compared across events.
 */
#define IMPLAB_EVENT_REPEAT_EVERY_MS (60 * 60 * 1000)

/** Longest EVENTS.CSV line including "\n" (and the code column). */
#define IMPLAB_EVENT_LINE_MAX 140

/** First line of EVENTS.CSV. */
#define IMPLAB_EVENT_HEADER "time,flags,event,code,detail,crc"

struct implab_event_rec {
	struct implab_datetime time;
	bool time_uncertain;
	uint8_t code;    /**< the event: enum implab_event_code */
	uint16_t result; /**< its result code (include/implab/errors.h): S0000 without an error */
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1];
};

/** @return true for an audit event: also kept in the security log in flash (include/implab/seclog.h). */
bool implab_event_is_audit(enum implab_event_code code);

/** Name of an event in files and on the screen, e.g. "card_removed". */
const char *implab_event_name(enum implab_event_code code);

/**
 * Record an event (any thread, not from an interrupt). @p fmt is printf-like; the detail is cut at
 * IMPLAB_EVENT_DETAIL_MAX characters and characters other than letters, digits, space and _ . = : / -
 * are replaced by "_". The event is also logged at level INF.
 */
#if defined(CONFIG_IMPLAB_EVENTS)
void implab_event(enum implab_event_code code, const char *fmt, ...);

/** implab_event() with its result code @p result (an error, a warning, or a success other than S0000). */
void implab_event_code(enum implab_event_code code, uint16_t result, const char *fmt, ...);
#else
static inline void implab_event(enum implab_event_code code, const char *fmt, ...)
{
	(void)code;
	(void)fmt;
}
static inline void implab_event_code(enum implab_event_code code, uint16_t result, const char *fmt, ...)
{
	(void)code;
	(void)result;
	(void)fmt;
}
#endif

/** One EVENTS.CSV line ending with the line end, with the code column. @return its length, or -ENOSPC. */
int implab_event_format(const struct implab_event_rec *ev, char *buf, size_t size);

/**
 * Read one line of EVENTS.CSV (with or without "\n" / "\r\n"), the form of implab_event_format().
 * @retval 0        Success.
 * @retval -EBADMSG The checksum is missing or wrong (damaged or cut line).
 * @retval -EINVAL  Not an event line (e.g. the header) or an event this firmware does not know.
 */
int implab_event_parse(const char *line, struct implab_event_rec *ev);

/**
 * Latest events for the screen, newest first, one per line ("19:20:11 card_removed").
 * @return length of the text in @p buf (always NUL-terminated).
 */
size_t implab_events_recent(char *buf, size_t size);

/** Latest log lines for the screen (complete lines only). @return length of the text in @p buf. */
size_t implab_log_recent(char *buf, size_t size);

/* For the SD card thread: what is not on the card yet. */

/** Oldest event not written yet. @return false if there is none. */
bool implab_events_peek(struct implab_event_rec *ev);
/** The event from implab_events_peek() is on the card. */
void implab_events_commit(void);
/** Events dropped because they were not written in time (since start). */
uint32_t implab_events_lost(void);

/**
 * Log text not written yet (up to @p size bytes, not NUL-terminated).
 * @param lost Set to the number of bytes that were dropped before it (the buffer was full).
 * @return number of bytes copied.
 */
size_t implab_log_peek(char *buf, size_t size, uint32_t *lost);
/** @p n bytes from implab_log_peek() are on the card. */
void implab_log_commit(size_t n);

/*
 * A node's history as periods (the node history screen and the local page): its events read back newest first (EVENTS.CSV)
 * become periods with a begin and an end, e.g. a warning and its warning_cleared. A period without its end
 * is still going on, or ended when the nexus restarted (the boot after it). A new error before the last
 * one cleared ends that one.
 */
enum implab_period_type {
	IMPLAB_PERIOD_ERROR,   /**< node_error .. node_error_cleared */
	IMPLAB_PERIOD_WARNING, /**< warning .. warning_cleared (one quantity, max or min) */
	IMPLAB_PERIOD_NO_DATA, /**< node_silent .. node_back */
	IMPLAB_PERIOD_OFFLINE, /**< node_offline .. node_online */
};

/** Kinds of periods to hand out (a reader still follows all of them). */
#define IMPLAB_PERIODS_ALL      0x0f
#define IMPLAB_PERIODS_WARNINGS (BIT(IMPLAB_PERIOD_WARNING) | BIT(IMPLAB_PERIOD_NO_DATA))
#define IMPLAB_PERIODS_ERRORS   BIT(IMPLAB_PERIOD_ERROR)

enum implab_period_end {
	IMPLAB_PERIOD_ENDED,    /**< by its own event (cleared, back, online) */
	IMPLAB_PERIOD_STILL_ON, /**< no end yet */
	IMPLAB_PERIOD_RESTART,  /**< the nexus restarted while it went on (end = that boot) */
	IMPLAB_PERIOD_REPLACED, /**< an error, ended by another error */
};

struct implab_period {
	uint8_t type;   /**< enum implab_period_type */
	uint8_t how;    /**< enum implab_period_end */
	struct implab_datetime begin;
	struct implab_datetime end; /**< unless still on */
	uint16_t result; /**< the code of the event that began it (an error E1201, a warning E1401 ...) */
	char detail[IMPLAB_EVENT_DETAIL_MAX + 1]; /**< of the event that began it */
	char ended_by[IMPLAB_EVENT_DETAIL_MAX + 1]; /**< detail of the event that ended it ("" if none) */
};

#define IMPLAB_PERIOD_OPEN_MAX 8 /* ends waiting for their begin (one per quantity and kind) */

struct implab_period_reader {
	uint16_t node_id;
	uint8_t kinds; /**< IMPLAB_PERIODS_... */
	bool boot_seen;
	struct implab_datetime boot; /**< the boot nearest after the events read so far */
	struct {
		bool used;
		char key[IMPLAB_EVENT_DETAIL_MAX + 4];
		uint8_t how;
		struct implab_datetime end;
		char ended_by[IMPLAB_EVENT_DETAIL_MAX + 1];
	} open[IMPLAB_PERIOD_OPEN_MAX];
};

/** Start reading the periods of @p node_id of @p kinds (IMPLAB_PERIODS_...). */
void implab_period_reader_init(struct implab_period_reader *r, uint16_t node_id, uint8_t kinds);

/**
 * Take one event, newest first. @return true with @p out when it began a period of the node and kind
 * asked for (with its end, if one was read before).
 */
bool implab_period_feed(struct implab_period_reader *r, const struct implab_event_rec *ev, struct implab_period *out);

/**
 * What a period is, as the screen and the page show it: "Temperature > max, value 25.31",
 * "E1201 read error (i2c0-38)", "No data", "Offline".
 */
void implab_period_what(const struct implab_period *p, char *buf, size_t size);

/**
 * When: "11-25 10:05:00 - 10:12:30 (7 min 30 s)", "11-25 10:05:00 - still on", with ", Imp Nexus restarted" or
 * ", another error" for a period ended that way (the times of EVENTS.CSV, local as written).
 */
void implab_period_when(const struct implab_period *p, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_EVENTS_H_ */
