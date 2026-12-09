/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What needs attention now (doc/devices.en.md, "Warnings"): the list of the screen's Warnings and of the local page,
 * the same for both. Errors first (a node's sensor error, the card that cannot be written), then the threshold
 * warnings and the nexus's own (the local page open without a PIN, settings or a card from a newer firmware), then
 * the nodes without data. Offline nodes (switched off on purpose) have none. Only read: nothing is set here.
 */

#ifndef IMPLAB_ATTENTION_H_
#define IMPLAB_ATTENTION_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The first three are also the order of the list. */
enum implab_attention_type {
	IMPLAB_ATTENTION_ERROR,          /**< sensor error of a node (red) */
	IMPLAB_ATTENTION_THRESHOLD,      /**< a value above or below its threshold (orange) */
	IMPLAB_ATTENTION_NO_DATA,        /**< no messages for N report intervals (grey) */
	IMPLAB_ATTENTION_WEB_OPEN,       /**< the local page is on without a PIN: open to the network (the nexus's own) */
	IMPLAB_ATTENTION_SETTINGS_NEWER, /**< settings written by a newer firmware (the nexus's own) */
	IMPLAB_ATTENTION_CARD_NEWER,     /**< a card of a newer format, not written (the nexus's own) */
	IMPLAB_ATTENTION_CARD_FAILED,    /**< the card cannot be written, E4101 (the nexus's own, red) */
};

struct implab_attention {
	uint16_t node_id; /**< 0: the nexus's own */
	uint8_t type;     /**< enum implab_attention_type */
	uint8_t quantity; /**< threshold: the place in the node's list */
	uint8_t kind;     /**< threshold: enum implab_warning_kind */
	int32_t code;     /**< error: its code */
	int64_t since_ms; /**< k_uptime_get() when it began (no data: the last message), -1 none */
};

/**
 * The list (of @p node_id only, if not 0; with 0 also the nexus's own), in its order, from entry @p skip on.
 * @return with @p out: the entries written (at most @p max); with @p out NULL: how many there are in all.
 */
size_t implab_attention_collect(uint16_t node_id, size_t skip, struct implab_attention *out, size_t max);

/** @return true if it is red: a node's sensor error or the card that cannot be written. */
static inline bool implab_attention_is_error(const struct implab_attention *a)
{
	return a->type == IMPLAB_ATTENTION_ERROR || a->type == IMPLAB_ATTENTION_CARD_FAILED;
}

/** What it is, without the node's name: "E1201 read error", "Temperature > max 25.0 °C", "no data". */
void implab_attention_text(const struct implab_attention *a, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_ATTENTION_H_ */
