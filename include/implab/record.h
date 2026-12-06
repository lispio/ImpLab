/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reading records on the SD card (doc/devices.en.md, "Data storage on the SD card"; the format: doc/card.en.md).
 *
 * One record is one value, written as one CSV line readable in a spreadsheet without any tool:
 *
 *   seq,time,flags,node,node_name,sensor,quantity,value,crc
 *   1042,2026-11-21T14:35:07+01:00,,0,Nexus,i2c0-44,temperature,21.37,...
 *   1042,2026-11-21T14:35:07+01:00,,0,Nexus,i2c0-44,relative_humidity,48.2,...
 *
 * - seq: number of the measurement; all values measured together share it (a sensor with three
 *   quantities gives three lines with the same seq),
 * - time: local time of the measurement to the second with its offset from UTC (ISO 8601), so the file
 *   shows the time of the screen and every time is unambiguous, also in the hour that repeats when
 *   daylight saving time ends; without the offset while the time is not set (flag U),
 * - flags: letters; "U" = time uncertain (the clock was not set, the time counts from 2000-01-01),
 * - node, node_name: node_id (0 = the nexus) and the name the user gave the node when the line was written
 *   (the node's id while it has no name); the node_id stays the same when the node is renamed,
 * - value: the scaled integer of lib/value written with its decimals ("41.5" = 415 with 1 decimal),
 * - crc: CRC-32 (IEEE) of the line up to the comma before it, 8 lowercase hex digits, so a damaged or
 *   cut line (power loss) is detected.
 *
 * Sensor ids and quantity names use only a-z 0-9 _ - . and node names only ASCII letters, digits, space
 * and _ - . (not starting with -): no quoting, nothing a spreadsheet would read as a formula.
 * Values are always metric/SI (raw values); units will be described later in a separate file of the sensors
 * (doc/card.en.md).
 */

#ifndef IMPLAB_RECORD_H_
#define IMPLAB_RECORD_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/clock.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * End of every line in the files on the card: CR LF, as in the CSV standard (RFC 4180), so the files open
 * the same way on Windows, Linux and macOS. The readers also take lines that end with "\n" only.
 */
#define IMPLAB_LINE_END     "\r\n"
#define IMPLAB_LINE_END_LEN 2

/** First line of every data file. */
#define IMPLAB_RECORD_HEADER "seq,time,flags,node,node_name,sensor,quantity,value,crc"

/** Longest sensor id or quantity name (without the terminating NUL). */
#define IMPLAB_RECORD_NAME_MAX 23

/** Longest node name given by the user (without the terminating NUL). */
#define IMPLAB_NODE_NAME_MAX 20

/** Longest record line including its end (a longer line is not a valid record). */
#define IMPLAB_RECORD_LINE_MAX 160

/** Highest number of decimals of a value (as in lib/value). */
#define IMPLAB_RECORD_MAX_DECIMALS 6

struct implab_record {
	uint32_t seq;                 /**< measurement number, shared by the values of one measurement */
	struct implab_datetime time;  /**< time of the measurement */
	bool time_uncertain;          /**< flag "U": the clock was not set */
	uint16_t node;                /**< node_id, 0 = the nexus itself */
	char node_name[IMPLAB_NODE_NAME_MAX + 1];  /**< e.g. "Fermentor 1" */
	char sensor[IMPLAB_RECORD_NAME_MAX + 1];   /**< e.g. "i2c0-44", "sys" */
	char quantity[IMPLAB_RECORD_NAME_MAX + 1]; /**< e.g. "temperature" */
	int32_t value;                /**< scaled integer, e.g. 2481 */
	uint8_t decimals;             /**< e.g. 2: 2481 = 24.81 */
};

/** @return true if @p name is a valid node name (see above). Inline: also used without lib/storage. */
static inline bool implab_node_name_is_valid(const char *name)
{
	size_t len;

	/* Not starting with "-": a spreadsheet would read it as a formula. */
	if (name == NULL || name[0] == '-') {
		return false;
	}
	for (len = 0; name[len] != '\0'; len++) {
		char c = name[len];

		if (len == IMPLAB_NODE_NAME_MAX ||
		    !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' ||
		      c == '_' || c == '-' || c == '.')) {
			return false;
		}
	}
	return len > 0;
}

/**
 * Write @p rec as one CSV line ending with "\n" (NUL-terminated).
 *
 * @return length of the line in bytes (without the NUL), or
 * @retval -EINVAL Invalid record (date, names, decimals).
 * @retval -ENOSPC @p buf is too small (IMPLAB_RECORD_LINE_MAX + 1 is always enough).
 */
int implab_record_format(const struct implab_record *rec, char *buf, size_t size);

/**
 * Read a record from one CSV line (with or without "\n" or "\r\n" at the end).
 *
 * @retval 0        Success.
 * @retval -EBADMSG The checksum is missing or wrong (damaged or cut line).
 * @retval -EINVAL  The line has a correct checksum but is not a valid record (e.g. the header line).
 */
int implab_record_parse(const char *line, struct implab_record *rec);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_RECORD_H_ */
