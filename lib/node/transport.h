/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The transport of a node (internal to lib/node): what node.c needs from a radio. One file per transport
 * (ble.c now; lora.c later), chosen in Kconfig. ImpTalk messages pass through unchanged.
 */

#ifndef IMPLAB_NODE_TRANSPORT_H_
#define IMPLAB_NODE_TRANSPORT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>

/** Start the radio. @return 0 or a negative error. */
int node_transport_start(void);

/**
 * Ask to join: send @p request (the join request message) until the nexus connects, let it read @p info
 * (public key, node_uuid, list of quantities) and write its answer into @p set (@p set_len bytes: its
 * public key and our node_id). Waits until the answer came and the nexus closed the exchange.
 *
 * @return 0 or a negative error.
 */
int node_transport_join(const uint8_t *request, size_t request_len, const uint8_t *info, size_t info_len,
			uint8_t *set, size_t set_len);

/**
 * Send one message (readings or a status), repeated until the next one or until node_transport_stop().
 * @return 0 or a negative error.
 */
int node_transport_send(const uint8_t *msg, size_t len);

/** Stop repeating the current message (the nexus acknowledged it). */
void node_transport_stop(void);

/**
 * Listen for @p window for the nexus's answer for @p node_id: a command or an acknowledgement (the nexus may
 * send answers for several nodes at once). @return true with the message in @p msg (at most @p size bytes), its
 * length in @p len and its signal strength in @p rssi.
 */
bool node_transport_listen(uint16_t node_id, k_timeout_t window, uint8_t *msg, size_t size, size_t *len,
			   int8_t *rssi);

#endif /* IMPLAB_NODE_TRANSPORT_H_ */
