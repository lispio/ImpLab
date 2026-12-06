/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The node's queue of events waiting for the nexus (doc/devices.en.md, "ImpTalk in Imp Lab"): kept in RAM until an
 * events message with them is acknowledged. The highest priority goes first, at most IMPLAB_IMPTALK_MAX_EVENTS of one
 * priority in a message, the oldest first. With a full queue the oldest event of the lowest priority makes room for
 * a new one of the same or a higher priority; critical events are never pushed out by another one.
 * Pure logic, no radio: lib/node sends what implab_node_events_peek() gives. Not thread safe: one thread uses it.
 */

#ifndef IMPLAB_NODE_EVENTS_H_
#define IMPLAB_NODE_EVENTS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/imptalk.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Events kept at most. */
#define IMPLAB_NODE_EVENTS_MAX 8

/** Empty the queue. */
void implab_node_events_clear(void);

/**
 * Queue an event that happened at @p now_ms (uptime).
 * @return true if it is queued, false if the queue is full of events of a higher priority (or critical ones).
 */
bool implab_node_events_add(uint16_t code, uint8_t flags, int32_t arg, uint8_t priority, int64_t now_ms);

/**
 * The next message: up to IMPLAB_IMPTALK_MAX_EVENTS of the highest priority waiting, the oldest first, with its
 * priority, count and age (seconds since the oldest of them). node_id and counter are left to the caller.
 * @return the number of events in @p out (0: none waiting).
 */
size_t implab_node_events_peek(struct implab_imptalk_events *out, int64_t now_ms);

/** The events of the last implab_node_events_peek() were acknowledged: take them out of the queue. */
void implab_node_events_commit(void);

/** @return the number of events waiting. */
size_t implab_node_events_count(void);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_NODE_EVENTS_H_ */
