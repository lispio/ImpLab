/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The secret detector of the security tests (src/detector.c).
 */

#ifndef IMPLAB_TEST_DETECTOR_H_
#define IMPLAB_TEST_DETECTOR_H_

#include <stddef.h>
#include <stdint.h>

/** Look for @p text (a PIN, a password, a network name, a token); @p what names it in the report. */
void detector_secret(const char *what, const char *text);

/** Look for a key: its first bytes as hex (lower, upper case), as a hex dump and raw. */
void detector_secret_bytes(const char *what, const uint8_t *bytes, size_t len);

/**
 * Process every waiting log line, then check the events, their EVENTS.CSV lines and the log for the card.
 * @return how many times a secret was found since the last detector_reset().
 */
int detector_run(void);

/** @return log messages lost since the start (a full log buffer): the detector did not see them. */
uint32_t detector_dropped(void);

/** The first finding: which secret, where, and the line. */
const char *detector_first_hit(void);

/** Process what waits, then forget the secrets and the findings (between tests). */
void detector_reset(void);

#endif /* IMPLAB_TEST_DETECTOR_H_ */
