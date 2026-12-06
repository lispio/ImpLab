/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The node's own state in flash (settings "implab/node/..."): its node_uuid, and after joining a nexus
 * its node_id, the key and the message counter (include/implab/imptalk.h).
 *
 * - node_uuid: random (UUID version 4), made on the first start and kept on flashing new firmware; only
 *   a full flash erase gives a new one (a new node for the nexus).
 * - The counter never repeats a value, also across restarts and power loss: the node writes ahead to
 *   flash every IMPLAB_NODE_STATE_COUNTER_STEP messages and starts after that value at the next start
 *   (some numbers are skipped, which the nexus accepts).
 * - Forgetting the nexus (BOOT button held at start) clears node_id and key, never the node_uuid.
 * - Commands from the nexus (include/implab/imptalk.h) are taken only with a growing counter, kept in
 *   flash; joining a nexus again starts it from 0. The report interval set by the nexus is kept too.
 * - The layout of these settings has a format number ("implab/node/format", IMPLAB_NODE_STATE_FORMAT),
 *   written at the first start. It changes only when an older firmware would read them wrong; settings of
 *   a newer firmware (back on an older one) are logged, and the known ones are still used.
 * - The list of quantities sent at joining (imptalk_ble.h) is kept as a CRC-32: the nexus names the
 *   values by that list, so after new firmware with another list the node must join again
 *   (implab_node_state_list_changed()), or the nexus would show and store the values under wrong names.
 */

#ifndef IMPLAB_NODE_STATE_H_
#define IMPLAB_NODE_STATE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/imptalk.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMPLAB_NODE_STATE_COUNTER_STEP 32

/** Layout of the node's settings written by this firmware (see "format" above). */
#define IMPLAB_NODE_STATE_FORMAT 1

/** Load the state from flash and make the node_uuid on the first start. @return 0 or a negative error. */
int implab_node_state_init(void);

/** @return true if the settings were written by a firmware with a newer layout. */
bool implab_node_state_format_newer(void);

/** The node_uuid (IMPLAB_IMPTALK_UUID_LEN bytes). */
void implab_node_state_uuid(uint8_t *uuid);

/** @return true if the node joined a nexus; then @p node_id and @p key (may be NULL) are set. */
bool implab_node_state_joined(uint16_t *node_id, uint8_t *key);

/**
 * The node joined a nexus: keep its node_id, the key and the CRC of the list of quantities it sent
 * (@p list, @p list_len bytes); the counter starts at 1. @return 0 or an error.
 */
int implab_node_state_join(uint16_t node_id, const uint8_t *key, const char *list, size_t list_len);

/** @return true if the node joined with another list of quantities than @p list (new firmware). */
bool implab_node_state_list_changed(const char *list, size_t list_len);

/** The counter for the next message (1, 2, ... after joining). */
uint32_t implab_node_state_next_counter(void);

/**
 * A command with @p counter arrived with a valid signature.
 * @retval 0          New: the counter is kept (in flash), do the command.
 * @retval -EALREADY  The last command again (its answer was lost): answer again, do not do it twice.
 * @retval -ESTALE    Older: ignore it (a replay).
 */
int implab_node_state_command(uint32_t counter);

/** Seconds between readings messages: the one set by the nexus, else @p fallback (the Kconfig default). */
uint16_t implab_node_state_interval(uint16_t fallback);

/** Keep the interval the nexus set. @return 0 or an error. */
int implab_node_state_set_interval(uint16_t seconds);

/** Forget the nexus (node_id, key, counter); the node_uuid stays. @return 0 or an error. */
int implab_node_state_forget(void);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_NODE_STATE_H_ */
