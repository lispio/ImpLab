/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The secret detector: a log backend that sees every log line in full (not only what fits the RAM log),
 * and a list of secrets to look for in it, in the events, in the log for the card and in the security log in
 * flash.
 *
 * A secret is looked for as given (a PIN, a password, a token) and, for keys, as hex in lower and upper
 * case, as a hex dump ("a0 a1 ...") and as raw bytes, each by its first SECRET_PART bytes: a part of a key
 * in the log is a leak too.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/logging/log_output.h>

#include <implab/events.h>
#include <implab/seclog.h>

#include "detector.h"

#define SECRETS_MAX 48
#define SECRET_MAX  80
#define SECRET_PART 8 /* bytes of a key looked for */
#define LINE_MAX    512

struct secret {
	uint8_t data[SECRET_MAX];
	size_t len;
	char what[24];
};

static struct secret secrets[SECRETS_MAX];
static size_t secret_count;
static int hits;
static uint32_t dropped;
static char first_hit[LINE_MAX + 1];
static char line[LINE_MAX];
static size_t line_len;

static void add(const char *what, const void *data, size_t len)
{
	__ASSERT_NO_MSG(secret_count < SECRETS_MAX && len > 0 && len <= SECRET_MAX);
	struct secret *s = &secrets[secret_count++];

	memcpy(s->data, data, len);
	s->len = len;
	strncpy(s->what, what, sizeof(s->what) - 1);
}

void detector_secret(const char *what, const char *text)
{
	add(what, text, strlen(text));
}

void detector_secret_bytes(const char *what, const uint8_t *bytes, size_t len)
{
	static const char lower[] = "0123456789abcdef";
	static const char upper[] = "0123456789ABCDEF";
	char lo[2 * SECRET_PART], up[2 * SECRET_PART], dump[3 * SECRET_PART - 1];
	size_t n = MIN(len, SECRET_PART);

	for (size_t i = 0; i < n; i++) {
		lo[2 * i] = lower[bytes[i] >> 4];
		lo[2 * i + 1] = lower[bytes[i] & 0xf];
		up[2 * i] = upper[bytes[i] >> 4];
		up[2 * i + 1] = upper[bytes[i] & 0xf];
		dump[3 * i] = lower[bytes[i] >> 4];
		dump[3 * i + 1] = lower[bytes[i] & 0xf];
		if (i + 1 < n) {
			dump[3 * i + 2] = ' ';
		}
	}
	add(what, lo, 2 * n);
	add(what, up, 2 * n);
	add(what, dump, 3 * n - 1);
	add(what, bytes, n);
}

/* @return the secret found in @p text (@p len bytes), or NULL. */
static const struct secret *find(const char *text, size_t len)
{
	for (size_t i = 0; i < secret_count; i++) {
		const struct secret *s = &secrets[i];

		for (size_t at = 0; at + s->len <= len; at++) {
			if (memcmp(&text[at], s->data, s->len) == 0) {
				return s;
			}
		}
	}
	return NULL;
}

/* Check a text; the first one with a secret is kept for the report. */
static void check(const char *where, const char *text, size_t len)
{
	const struct secret *s = find(text, len);

	if (s == NULL) {
		return;
	}
	if (hits++ == 0) {
		/* What and where only: the test's secrets are made up, but the report stays short. */
		snprintk(first_hit, sizeof(first_hit), "%s in %s: %.*s", s->what, where,
			 (int)MIN(len, (size_t)200), text);
	}
}

static int out(uint8_t *data, size_t length, void *ctx)
{
	ARG_UNUSED(ctx);
	for (size_t i = 0; i < length; i++) {
		if (data[i] == '\n' || data[i] == '\r') {
			check("the log", line, line_len);
			line_len = 0;
			continue;
		}
		if (line_len == sizeof(line)) {
			/* A very long line: checked, and its end kept so a secret across the cut is still seen. */
			check("the log", line, line_len);
			memmove(line, &line[line_len - SECRET_MAX], SECRET_MAX);
			line_len = SECRET_MAX;
		}
		line[line_len++] = (char)data[i];
	}
	return (int)length;
}

static uint8_t out_buf[256];
LOG_OUTPUT_DEFINE(detector_output, out, out_buf, sizeof(out_buf));

static void process(const struct log_backend *const backend, union log_msg_generic *msg)
{
	ARG_UNUSED(backend);
	log_output_msg_process(&detector_output, &msg->log, LOG_OUTPUT_FLAG_LEVEL);
}

static void on_dropped(const struct log_backend *const backend, uint32_t cnt)
{
	ARG_UNUSED(backend);
	dropped += cnt;
}

static void panic(const struct log_backend *const backend)
{
	ARG_UNUSED(backend);
	log_output_flush(&detector_output);
}

static const struct log_backend_api detector_api = {
	.process = process,
	.dropped = on_dropped,
	.panic = panic,
};

LOG_BACKEND_DEFINE(detector_backend, detector_api, true);

int detector_run(void)
{
	struct implab_event_rec ev;
	char csv[IMPLAB_EVENT_LINE_MAX + 1];
	static char recent[CONFIG_IMPLAB_LOG_BUFFER];

	/* Every waiting log line through the backends (this one and the RAM log for the card). */
	while (log_process()) {
	}
	log_output_flush(&detector_output);
	if (line_len > 0) {
		check("the log", line, line_len);
		line_len = 0;
	}
	/* The events: their details and their line in EVENTS.CSV. */
	while (implab_events_peek(&ev)) {
		check("an event", ev.detail, strlen(ev.detail));
		int n = implab_event_format(&ev, csv, sizeof(csv));

		if (n > 0) {
			check("EVENTS.CSV", csv, (size_t)n);
		}
		implab_events_commit();
	}
	/* The log as it goes to the card (LOG0.LOG). */
	size_t n = implab_log_recent(recent, sizeof(recent));

	check("the log for the card", recent, n);
	/* The security log in flash: every entry still kept. */
	uint32_t next = implab_seclog_next_seq();
	struct implab_seclog_entry e;

	for (uint32_t seq = next > CONFIG_IMPLAB_SECLOG_ENTRIES ? next - CONFIG_IMPLAB_SECLOG_ENTRIES : 1; seq < next;
	     seq++) {
		if (implab_seclog_get(seq, &e) == 0) {
			check("the security log", e.ev.detail, strlen(e.ev.detail));
		}
	}
	return hits;
}

uint32_t detector_dropped(void)
{
	return dropped;
}

const char *detector_first_hit(void)
{
	return first_hit;
}

void detector_reset(void)
{
	(void)detector_run();
	secret_count = 0;
	hits = 0;
	first_hit[0] = '\0';
}
