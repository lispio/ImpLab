/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reading records as CSV lines (see include/implab/record.h).
 *
 * The parser is strict: every field must have exactly the expected form, so a damaged line is rejected
 * rather than read as a different value. The checksum is checked first.
 */

/* strnlen() */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/sys/crc.h>

#include <implab/record.h>

#define CRC_DIGITS 8
#define FIELDS     9 /* seq,time,flags,node,node_name,sensor,quantity,value,crc */

static bool name_valid(const char *name)
{
	size_t len = strnlen(name, IMPLAB_RECORD_NAME_MAX + 1);

	if (len == 0 || len > IMPLAB_RECORD_NAME_MAX) {
		return false;
	}
	for (size_t i = 0; i < len; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) {
			return false;
		}
	}
	return true;
}

/* "-12.345" from value -12345 with 3 decimals. */
static int format_value(int32_t value, uint8_t decimals, char *buf, size_t size)
{
	int64_t v = value;
	const char *sign = v < 0 ? "-" : "";
	uint64_t abs = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
	uint64_t scale = 1;

	for (uint8_t i = 0; i < decimals; i++) {
		scale *= 10;
	}
	if (decimals == 0) {
		return snprintf(buf, size, "%s%llu", sign, (unsigned long long)abs);
	}
	return snprintf(buf, size, "%s%llu.%0*llu", sign, (unsigned long long)(abs / scale), decimals,
			(unsigned long long)(abs % scale));
}

int implab_record_format(const struct implab_record *rec, char *buf, size_t size)
{
	char value[24];

	if (rec == NULL || buf == NULL || !implab_datetime_is_valid(&rec->time) ||
	    !implab_node_name_is_valid(rec->node_name) || !name_valid(rec->sensor) ||
	    !name_valid(rec->quantity) || rec->decimals > IMPLAB_RECORD_MAX_DECIMALS) {
		return -EINVAL;
	}
	format_value(rec->value, rec->decimals, value, sizeof(value));

	char time[IMPLAB_DATETIME_TEXT_MAX + 1];

	implab_datetime_format(&rec->time, time, sizeof(time));
	int len = snprintf(buf, size, "%u,%s,%s,%u,%s,%s,%s,%s,", rec->seq, time, rec->time_uncertain ? "U" : "",
			   rec->node, rec->node_name, rec->sensor, rec->quantity, value);

	if (len < 0 || (size_t)len + CRC_DIGITS + IMPLAB_LINE_END_LEN + 1 > size ||
	    len + CRC_DIGITS + IMPLAB_LINE_END_LEN > IMPLAB_RECORD_LINE_MAX) {
		return -ENOSPC;
	}
	/* The checksum covers everything before the comma that precedes it. */
	uint32_t crc = crc32_ieee((const uint8_t *)buf, len - 1);

	len += snprintf(&buf[len], size - len, "%08x" IMPLAB_LINE_END, crc);
	return len;
}

/* Unsigned decimal number of 1..max_digits digits filling the whole field. */
static bool parse_uint(const char *s, size_t len, size_t max_digits, uint64_t *out)
{
	uint64_t v = 0;

	if (len == 0 || len > max_digits) {
		return false;
	}
	for (size_t i = 0; i < len; i++) {
		if (s[i] < '0' || s[i] > '9') {
			return false;
		}
		v = v * 10 + (uint64_t)(s[i] - '0');
	}
	*out = v;
	return true;
}

/* "-12.345" -> -12345 with 3 decimals. */
static bool parse_value(const char *s, size_t len, int32_t *value, uint8_t *decimals)
{
	bool negative = len > 0 && s[0] == '-';
	const char *digits = negative ? s + 1 : s;
	size_t n = negative ? len - 1 : len;
	const char *dot = memchr(digits, '.', n);
	size_t int_len = dot != NULL ? (size_t)(dot - digits) : n;
	size_t frac_len = dot != NULL ? n - int_len - 1 : 0;
	uint64_t int_part, frac_part = 0;

	if (!parse_uint(digits, int_len, 10, &int_part) ||
	    (dot != NULL && (frac_len > IMPLAB_RECORD_MAX_DECIMALS ||
			     !parse_uint(dot + 1, frac_len, IMPLAB_RECORD_MAX_DECIMALS, &frac_part)))) {
		return false;
	}
	uint64_t scale = 1;

	for (size_t i = 0; i < frac_len; i++) {
		scale *= 10;
	}
	uint64_t abs = int_part * scale + frac_part;

	if (abs > (negative ? (uint64_t)INT32_MAX + 1 : (uint64_t)INT32_MAX)) {
		return false;
	}
	*value = negative ? (int32_t)(-(int64_t)abs) : (int32_t)abs;
	*decimals = (uint8_t)frac_len;
	return true;
}

static bool parse_name(const char *s, size_t len, char *out)
{
	if (len == 0 || len > IMPLAB_RECORD_NAME_MAX) {
		return false;
	}
	memcpy(out, s, len);
	out[len] = '\0';
	return name_valid(out);
}

static bool parse_node_name(const char *s, size_t len, char *out)
{
	if (len == 0 || len > IMPLAB_NODE_NAME_MAX) {
		return false;
	}
	memcpy(out, s, len);
	out[len] = '\0';
	return implab_node_name_is_valid(out);
}

static bool parse_flags(const char *s, size_t len, bool *uncertain)
{
	*uncertain = false;
	for (size_t i = 0; i < len; i++) {
		/* Unknown upper-case letters are flags of newer firmware: kept readable, ignored here. */
		if (s[i] < 'A' || s[i] > 'Z') {
			return false;
		}
		if (s[i] == 'U') {
			*uncertain = true;
		}
	}
	return true;
}

static int hex_digit(char c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	return -1;
}

int implab_record_parse(const char *line, struct implab_record *rec)
{
	if (line == NULL || rec == NULL) {
		return -EINVAL;
	}
	size_t len = strnlen(line, IMPLAB_RECORD_LINE_MAX + 1);

	if (len > 0 && line[len - 1] == '\n') {
		len--;
	}
	if (len > 0 && line[len - 1] == '\r') {
		len--;
	}
	if (len >= IMPLAB_RECORD_LINE_MAX || len < CRC_DIGITS + 1 || line[len - CRC_DIGITS - 1] != ',') {
		return -EBADMSG;
	}

	/* Checksum first: everything after this point is read only from an intact line. */
	uint32_t crc = 0;

	for (size_t i = len - CRC_DIGITS; i < len; i++) {
		int d = hex_digit(line[i]);

		if (d < 0) {
			return -EBADMSG;
		}
		crc = (crc << 4) | (uint32_t)d;
	}
	if (crc != crc32_ieee((const uint8_t *)line, len - CRC_DIGITS - 1)) {
		return -EBADMSG;
	}

	/* Split into fields (the last one is the checksum, already checked). */
	const char *field[FIELDS];
	size_t flen[FIELDS];
	int n = 0;
	const char *start = line;

	for (const char *p = line; p <= line + len && n < FIELDS; p++) {
		if (p == line + len || *p == ',') {
			field[n] = start;
			flen[n] = (size_t)(p - start);
			n++;
			start = p + 1;
		}
	}
	if (n != FIELDS || start != line + len + 1) {
		return -EINVAL;
	}

	struct implab_record r = {0};
	uint64_t seq, node;

	if (!parse_uint(field[0], flen[0], 10, &seq) || seq > UINT32_MAX ||
	    !implab_datetime_parse(field[1], flen[1], &r.time) || !parse_flags(field[2], flen[2], &r.time_uncertain) ||
	    !parse_uint(field[3], flen[3], 5, &node) || node > UINT16_MAX ||
	    !parse_node_name(field[4], flen[4], r.node_name) || !parse_name(field[5], flen[5], r.sensor) ||
	    !parse_name(field[6], flen[6], r.quantity) || !parse_value(field[7], flen[7], &r.value, &r.decimals)) {
		return -EINVAL;
	}
	r.seq = (uint32_t)seq;
	r.node = (uint16_t)node;
	*rec = r;
	return 0;
}
