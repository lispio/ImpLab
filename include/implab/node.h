/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The common life of a node: a set of functions an application calls from its own main loop (the
 * recommended way; a node may also be written from scratch, it only has to speak ImpTalk with the nexus,
 * include/implab/imptalk.h). The transport (BLE now, LoRa later) is chosen in Kconfig (CONFIG_IMPLAB_NODE_BLE),
 * not here.
 *
 *   implab_node_start()    the state in flash, the version, build and node_uuid in the log, the radio, the LED and
 *                          the button
 *   implab_node_join()     ask to join until the user accepts the node on the nexus (if not joined yet)
 *   implab_node_measure()  sensors (include/implab/sensors.h) into a readings message
 *   implab_node_send()     sign and send a readings message
 *   implab_node_listen()   the receive window: the nexus's acknowledgement, or a command answered with a status
 *
 * A periodic node:
 *
 *   implab_node_start(IMPLAB_BUILD_ID, list, len); implab_node_join();
 *   for (;;) { implab_node_measure(...); implab_node_send(&r); implab_node_listen(); sleep the rest; }
 *
 * The LED blinks while the node waits to join and is on while the rejoin button is held; the button
 * (devicetree alias implab-rejoin-button) held for 5 s forgets the nexus and restarts asking to join.
 */

#ifndef IMPLAB_NODE_H_
#define IMPLAB_NODE_H_

#include <stddef.h>
#include <stdint.h>

#include <implab/imptalk.h>
#include <implab/sensors.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Start the node. @p build is the application's build identifier (IMPLAB_BUILD_ID, the git identifier of
 * scripts/build_id.cmake; "" = none): in the start log and in the node information, cut to
 * IMPLAB_IMPTALK_BUILD_MAX characters. @p list is its list of quantities (implab_sensors_list()), from the
 * build configuration: when it differs from the one sent at joining, the node forgets the nexus and asks to
 * join again (the nexus would name the values wrongly).
 *
 * @return 0, or a negative error (no flash, no radio).
 */
int implab_node_start(const char *build, const char *list, size_t len);

/** Join a nexus if not joined yet (waits until the user accepts the node). @return 0 when joined. */
int implab_node_join(void);

/**
 * Read @p count sensors into @p r: for each sensor its values, or one error entry while it fails (sensor
 * numbers in the order of the list). The first error is also given in the status answers.
 *
 * @return the number of values in @p r.
 */
uint8_t implab_node_measure(struct implab_sensor *sensors, size_t count, struct implab_imptalk_readings *r);

/** Sign and send @p r (node_id and counter are set here; age_s by the caller). @return 0 or an error. */
int implab_node_send(struct implab_imptalk_readings *r);

/**
 * Listen for the nexus's answer to the last readings message (CONFIG_IMPLAB_NODE_RX_WINDOW_MS), up to
 * IMPLAB_NODE_LISTENS times with a short random pause between: an acknowledgement (the message stops being
 * repeated) or a command, answered with a status (a command also acknowledges the message).
 * @return true if the nexus answered.
 */
bool implab_node_listen(void);

/**
 * An event of the node for the nexus (doc/devices.en.md, "ImpTalk in Imp Lab"): @p code from
 * include/implab/errors.h (also a node type's own codes), @p flags IMPLAB_IMPTALK_EVENT_ENDED for the end of a
 * state, @p arg by the code, @p priority enum implab_imptalk_priority. Queued and sent before the next readings
 * with an acknowledgement; a critical one at once. lib/node itself sends the start, E3103, the link report, too hot
 * and memory low. @return 0, or -ENOMEM (the queue is full of more urgent events).
 */
int implab_node_event(uint16_t code, uint8_t flags, int32_t arg, uint8_t priority);

/** Receive windows after a message without an answer before it counts as not acknowledged. */
#define IMPLAB_NODE_LISTENS 3

/** Seconds between readings messages: the interval the nexus set, else @p fallback. */
uint16_t implab_node_interval(uint16_t fallback);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_NODE_H_ */
