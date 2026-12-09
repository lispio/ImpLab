/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The nexus's side of ImpTalk over BLE (include/implab/imptalk_ble.h): listening for node messages,
 * the join window, the key exchange with a node the user accepted, and checking readings.
 *
 * Readings are accepted only with a valid signature from a known node and a new counter
 * (include/implab/nodes.h); the latest readings of each node are kept for the screen.
 *
 * Without CONFIG_IMPLAB_NODES_BLE (builds without Bluetooth, e.g. the screen preview on a PC) the
 * functions below do nothing, so the screens work the same.
 */

#ifndef IMPLAB_NODES_BLE_H_
#define IMPLAB_NODES_BLE_H_

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/errors.h>
#include <implab/imptalk.h>

#ifdef __cplusplus
extern "C" {
#endif

/** How long the join window stays open. */
#define IMPLAB_NODES_BLE_JOIN_WINDOW_S 120
#define IMPLAB_NODES_BLE_REQUESTS_MAX  4

/** A node asking to join (seen in the join window). */
struct implab_join_request {
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];
	char type[IMPLAB_IMPTALK_NODE_TYPE_MAX + 1]; /**< node type code from the request (not signed: a label only) */
	int8_t rssi;
	bool known; /**< joined before (same node_uuid): joining again keeps its node_id and name */
};

enum implab_join_state {
	IMPLAB_JOIN_CLOSED,
	IMPLAB_JOIN_OPEN,       /**< looking for join requests */
	IMPLAB_JOIN_JOINING,    /**< connected to the accepted node, exchanging keys */
	IMPLAB_JOIN_DONE,       /**< joined: see node_id */
	IMPLAB_JOIN_FAILED,     /**< see implab_nodes_ble_join_error() */
};

/** Latest accepted readings of a node. */
struct implab_node_last {
	struct implab_imptalk_readings readings;
	int64_t uptime_ms; /**< when they arrived (k_uptime_get()) */
	int8_t rssi;
	uint32_t received; /**< messages accepted from this node since the nexus started */
	/**
	 * Start of the uninterrupted contact (k_uptime_get()): the first message after the nexus started,
	 * after the node was silent, or after it restarted (its uptime went down).
	 */
	int64_t contact_since_ms;
};

#if defined(CONFIG_IMPLAB_NODES_BLE)

/** Start Bluetooth and listen for node messages (after implab_config_init()). @return 0 or an error. */
int implab_nodes_ble_start(void);

/** Open the join window for IMPLAB_NODES_BLE_JOIN_WINDOW_S (the list of requests starts empty). */
void implab_nodes_ble_join_open(void);

/** Close the join window. */
void implab_nodes_ble_join_close(void);

/** @return the seconds left of the open join window (rounded up), 0 when it is not open. */
uint32_t implab_nodes_ble_join_left_s(void);

/** The join requests seen in the window, the newest list. @return their number. */
size_t implab_nodes_ble_join_requests(struct implab_join_request *out, size_t max);

/** Accept the request with this node_uuid: connect and exchange the keys. @return 0 or -ENOENT/-EBUSY. */
int implab_nodes_ble_join_accept(const uint8_t *uuid);

/** State of the join window; @p node_id is set when it is IMPLAB_JOIN_DONE (may be NULL). */
enum implab_join_state implab_nodes_ble_join_state(uint16_t *node_id);

/**
 * Why the last joining failed: an error code (include/implab/errors.h; E3xxx link and node, E4xxx nexus),
 * IMPLAB_ERROR_NONE unless the state is IMPLAB_JOIN_FAILED.
 */
uint16_t implab_nodes_ble_join_error(void);

/** Latest readings of a node. @return 0 or -ENOENT (none since start). */
int implab_nodes_ble_last(uint16_t node_id, struct implab_node_last *last);

/** @return how many known nodes are active: data within implab_nodes_silent_ms(). */
size_t implab_nodes_ble_active(void);

/** @return true if the node sent data within implab_nodes_silent_ms() (not silent). */
bool implab_nodes_ble_is_active(uint16_t node_id);

#else

static inline int implab_nodes_ble_start(void)
{
	return -ENODEV;
}
static inline void implab_nodes_ble_join_open(void)
{
}
static inline void implab_nodes_ble_join_close(void)
{
}
static inline uint32_t implab_nodes_ble_join_left_s(void)
{
	return 0;
}
static inline size_t implab_nodes_ble_join_requests(struct implab_join_request *out, size_t max)
{
	(void)out;
	(void)max;
	return 0;
}
static inline int implab_nodes_ble_join_accept(const uint8_t *uuid)
{
	(void)uuid;
	return -ENODEV;
}
static inline enum implab_join_state implab_nodes_ble_join_state(uint16_t *node_id)
{
	(void)node_id;
	return IMPLAB_JOIN_CLOSED;
}
static inline uint16_t implab_nodes_ble_join_error(void)
{
	return IMPLAB_ERROR_NONE;
}
static inline int implab_nodes_ble_last(uint16_t node_id, struct implab_node_last *last)
{
	(void)node_id;
	(void)last;
	return -ENOENT;
}
static inline size_t implab_nodes_ble_active(void)
{
	return 0;
}
static inline bool implab_nodes_ble_is_active(uint16_t node_id)
{
	(void)node_id;
	return false;
}

#endif

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_NODES_BLE_H_ */
