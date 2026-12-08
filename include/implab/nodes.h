/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nodes known to the nexus (doc/devices.en.md, "Nodes"): kept in flash (settings, "implab/nodes/...").
 *
 * A node is known by its node_uuid (random, made by the node on its first start) and gets a node_id when
 * it joins: a small number used in its messages and in the data files. A node that joins again (same
 * node_uuid, e.g. after its key was cleared with the BOOT button) keeps its node_id and name; node_ids are
 * never given to another node, also after a node was removed, so the data files stay unambiguous.
 *
 * Messages are accepted only with a higher counter than the last one (no replay of recorded messages); a
 * node counts from 1 after joining.
 * The last counter is written to flash every IMPLAB_NODES_COUNTER_SAVE messages, so flash is not worn
 * out; after a restart of the nexus at most that many old messages could be accepted again.
 *
 * Loaded with the other settings by implab_config_init(). Thread-safe.
 */

#ifndef IMPLAB_NODES_H_
#define IMPLAB_NODES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <implab/events.h>
#include <implab/imptalk.h>
#include <implab/record.h>
#include <implab/warnings.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMPLAB_NODES_COUNTER_SAVE 32

/** One quantity a node measures (its list of sensors, sent when it joins). */
struct implab_node_quantity {
	uint8_t sensor;   /**< as in its messages */
	uint8_t quantity; /**< as in its messages */
	uint8_t decimals; /**< of the scaled integer value */
	char sensor_name[IMPLAB_RECORD_NAME_MAX + 1]; /**< e.g. "sys", "i2c0-38" */
	char name[IMPLAB_RECORD_NAME_MAX + 1];        /**< e.g. "temperature" */
};

/*
 * The type of each sensor of a node ("AHT10"), as the node's configuration names it (most sensors cannot
 * tell their type themselves): sent once when the node joins, at the first quantity of the sensor in its
 * list ("i2c0-38:AHT10/temperature/2"), kept in flash ("implab/nodes/<id>m") and written to NODES.CSV with
 * the list. The data files keep only the sensor id ("i2c0-38"). By sensor number; "" = not given.
 */
#define IMPLAB_NODES_MODEL_MAX 15

struct implab_node_models {
	char name[IMPLAB_IMPTALK_MAX_VALUES][IMPLAB_NODES_MODEL_MAX + 1];
};

struct implab_node {
	uint16_t id;
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN];
	char name[IMPLAB_NODE_NAME_MAX + 1]; /**< default "node-<id>" */
	uint8_t count;
	struct implab_node_quantity quantities[IMPLAB_IMPTALK_MAX_VALUES];
};

/**
 * Add a node that joined, or update one that joined again (same node_uuid: same node_id and name, new
 * key and list, counter from 0).
 * @return 0 with @p node_id set, -EINVAL (bad list), -ENOMEM (CONFIG_IMPLAB_NODES_MAX reached) or a flash
 *         error code.
 */
int implab_nodes_add(const uint8_t *uuid, const uint8_t *key, const struct implab_node_quantity *quantities,
		     uint8_t count, uint16_t *node_id);

/**
 * implab_nodes_add() with the types of the node's sensors (@p models may be NULL: none given), the message types
 * the node named when joining (@p types, @p type_count; NULL: readings and status, what every node sends; only those
 * are taken from it, implab_nodes_sends()) and the node type code from its join request (@p type; NULL: none). The
 * join request is not signed, so the code is a label (also in the "joined" line of NODES.CSV) until the node's own
 * signed information comes, which then decides (implab_nodes_info_set()). A code that is not valid: -EINVAL.
 */
int implab_nodes_add_models(const uint8_t *uuid, const uint8_t *key, const struct implab_node_quantity *quantities,
			    uint8_t count, const struct implab_node_models *models, const uint8_t *types,
			    uint8_t type_count, const char *type, uint16_t *node_id);

/** @return true if the node named @p type (enum implab_imptalk_type) among the messages it sends. */
bool implab_nodes_sends(uint16_t node_id, uint8_t type);

/**
 * A part of the node information of @p node_id (signed, taken: implab_nodes_accept()). The parts come in order;
 * the last one completes the information, which is then stored (implab_nodes_info_set()).
 * @return 1 when the information is complete and stored, 0 when more parts are due, -EINVAL (a part out of order or
 *         not readable: wait for the next part 0), -ENOENT.
 */
int implab_nodes_info_part(uint16_t node_id, const struct implab_imptalk_info_part *p);

/**
 * Store the information a node gave about itself (in flash, "implab/nodes/<id>i"). Another firmware version than
 * before gives the event node_firmware; the readings interval in it is the node's interval (no need to ask it).
 * @return 0, -ENOENT or a flash error code.
 */
int implab_nodes_info_set(uint16_t node_id, const struct implab_imptalk_node_info *info);

/** The information the node gave about itself. @return 0, or -ENOENT (no such node, or none given yet). */
int implab_nodes_info_get(uint16_t node_id, struct implab_imptalk_node_info *info);

/** A node's last link report (event S0301), kept in RAM. */
struct implab_node_link_report {
	int8_t up;       /**< RSSI of the node at the nexus */
	int8_t down;     /**< RSSI of the nexus at the node */
	uint8_t sent;    /**< messages sent since the report before (at most 255) */
	uint8_t unacked; /**< of them without an answer */
	int64_t at_ms;   /**< uptime of the nexus when it came */
};

/**
 * An event @p e a node sent (signed, taken; @p age_s seconds old): the event node_event, or node_event_cleared for
 * the end of a state, with the code in the code column and readable fields for the codes the nexus knows (the
 * reason of a start, the link report, the temperature, the free RAM); arg=N for others (e.g. a node type's own).
 * A security code (kind 9) also goes to the security log (lib/events).
 */
void implab_nodes_node_event(uint16_t node_id, const struct implab_imptalk_event *e, uint16_t age_s, int64_t now_ms);

/** The node's last link report. @return 0, or -ENOENT (none since the nexus started). */
int implab_nodes_link_report(uint16_t node_id, struct implab_node_link_report *r);

/** The type of sensor number @p sensor of a node into @p buf ("" if not given). @return 0 or -ENOENT. */
int implab_nodes_sensor_model(uint16_t node_id, uint8_t sensor, char *buf, size_t size);

/** @return 0 with @p node filled in, or -ENOENT. */
int implab_nodes_get(uint16_t node_id, struct implab_node *node);

/** @return 0 and the node_id of a known node_uuid, or -ENOENT. */
int implab_nodes_find(const uint8_t *uuid, uint16_t *node_id);

/**
 * A message with @p counter from @p node_id arrived with a valid signature.
 * @return 0 if it is new (the counter is kept), -EALREADY for the last one again (the node repeats its message
 *         until the next: normal), -ESTALE for an older one (a recorded message played again), -ENOENT.
 */
int implab_nodes_accept(uint16_t node_id, uint32_t counter);

/** Most acknowledgements of one message: the first, and again when the node repeats it (an acknowledgement lost). */
#define IMPLAB_NODES_ACKS_MAX 3

/**
 * Whether to acknowledge the message @p counter of @p node_id now, after implab_nodes_accept(): @p fresh is true
 * for a new message (always, the count starts again), false for a repeat heard while no acknowledgement of it is on
 * the air (the node did not get it). @return true at most IMPLAB_NODES_ACKS_MAX times per message.
 */
bool implab_nodes_ack(uint16_t node_id, uint32_t counter, bool fresh);

/** At most one event node_refused per node and code in this time (the same for all repeated events). */
#define IMPLAB_NODES_REFUSED_EVERY_MS IMPLAB_EVENT_REPEAT_EVERY_MS

/**
 * A message of @p node_id was refused for @p code (E3901 bad signature, E3902 replayed): the event
 * node_refused (an audit event), at most once per IMPLAB_NODES_REFUSED_EVERY_MS, with repeats=K the refusals not
 * written since the last one, so a strange transmitter cannot flood the card or the security log.
 */
void implab_nodes_refused(uint16_t node_id, uint16_t code, int64_t now_ms);

/** Rename a node (rules of implab_node_name_is_valid()). @return 0, -EINVAL, -ENOENT or a flash error. */
int implab_nodes_set_name(uint16_t node_id, const char *name);

/** Remove a node (its node_id is not given again). @return 0, -ENOENT or a flash error. */
int implab_nodes_remove(uint16_t node_id);

/**
 * Read a node's list of quantities ("sensor[:type]/quantity/decimals;...", include/implab/imptalk_ble.h)
 * into @p out: sensor numbers by the order of the distinct sensor names, quantity numbers by the order
 * within a sensor. @return the number of entries, or -EINVAL (form, names, too many).
 */
int implab_nodes_parse_list(const char *text, size_t len, struct implab_node_quantity *out, size_t max);

/** implab_nodes_parse_list() that also gives the sensor types (letters, digits, - and _; @p models may be NULL). */
int implab_nodes_parse_list_models(const char *text, size_t len, struct implab_node_quantity *out, size_t max,
				   struct implab_node_models *models);

/**
 * The values of a readings message as records for the data files (include/implab/record.h): sensor and
 * quantity names and decimals from the node's list; values the list does not know are left out. The seq
 * and the node name are set when the records are written.
 * @return the number of records in @p out.
 */
size_t implab_nodes_records(const struct implab_node *node, const struct implab_imptalk_readings *r,
			    const struct implab_datetime *time, bool uncertain, struct implab_record *out,
			    size_t max);

/*
 * History of the nodes for IMPLAB/NODES.CSV (doc/devices.en.md): one line per join, rename and forget,
 * so readings (which carry only the node_id) can be joined to the node_uuid, the node type code, the names
 * over time and the list of quantities, also by a server that gets data from many nexuss:
 *
 *   time,flags,event,node,node_uuid,node_type,node_name,quantities,crc
 *   2026-11-24T10:00:00+01:00,,joined,1,315caf81-...,IL-TH1,node-1,i2c0-38:AHT10/temperature/2;sys/uptime/0,<crc>
 *   2026-11-24T10:15:00+01:00,,renamed,1,315caf81-...,IL-TH1,Cellar,,<crc>
 *
 * flags "U": time uncertain; crc: CRC-32 of the line up to the comma before it (as in the data files).
 * node_type: in every line; in "joined" the code of the join request (not signed), and a "known" line follows when
 * the node's signed information names another one; empty when the nexus knows none.
 *
 * The lines wait in RAM until the SD card thread writes them. If some were lost (no card for long),
 * "known" lines with the current state of every node follow, so the file still describes all nodes.
 */
#define IMPLAB_NODES_HISTORY_HEADER "time,flags,event,node,node_uuid,node_type,node_name,quantities,crc"
/* With the node type code and its comma. */
#define IMPLAB_NODES_HISTORY_LINE_MAX (240 + IMPLAB_IMPTALK_NODE_TYPE_MAX + 1)

enum implab_node_event {
	IMPLAB_NODE_JOINED,
	IMPLAB_NODE_RENAMED,
	IMPLAB_NODE_FORGOTTEN,
	IMPLAB_NODE_KNOWN,
};

struct implab_node_history {
	struct implab_datetime time;
	bool uncertain;
	uint8_t event; /**< enum implab_node_event */
	uint16_t id;
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];
	char type[IMPLAB_IMPTALK_NODE_TYPE_MAX + 1]; /**< the node type code, "" if not known */
	char name[IMPLAB_NODE_NAME_MAX + 1];
	uint8_t count; /**< quantities, for "joined" and "known" */
	struct implab_node_quantity quantities[IMPLAB_IMPTALK_MAX_VALUES];
	struct implab_node_models models; /**< written as "sensor:type" at the first quantity of each sensor */
};

/** Oldest history line not written yet. @return false if there is none. */
bool implab_nodes_history_peek(struct implab_node_history *h);
/** The line from implab_nodes_history_peek() is on the card. */
void implab_nodes_history_commit(void);
/** History lines dropped because they were not written in time (since start). */
uint32_t implab_nodes_history_lost(void);
/** Queue a "known" line for every node (a new file, or after lost lines). */
void implab_nodes_history_known(void);
/** One NODES.CSV line ending with "\n". @return its length or a negative error. */
int implab_nodes_history_format(const struct implab_node_history *h, char *buf, size_t size);

/*
 * Sensor errors of the nodes (include/implab/imptalk.h), in RAM only: the current one and the last
 * IMPLAB_NODES_ERROR_HISTORY that ended, since the nexus started; the whole history is in EVENTS.CSV
 * (node_error, node_error_cleared; scripts/check-card.py --node-history). One error per node at a time: the
 * first error entry of its latest readings.
 */
#define IMPLAB_NODES_ERROR_HISTORY 1 /* the last one only; the whole history is read from the card */

struct implab_node_error_entry {
	int32_t code;     /**< 0 = no entry */
	uint8_t sensor;   /**< sensor number */
	int64_t since_ms; /**< k_uptime_get() when it began */
	int64_t end_ms;   /**< when it ended */
};

struct implab_node_error {
	int32_t code;     /**< current error, 0 = none */
	uint8_t sensor;   /**< its sensor number */
	int64_t since_ms; /**< k_uptime_get() when it began */
	struct implab_node_error_entry past[IMPLAB_NODES_ERROR_HISTORY]; /**< errors that ended, newest first */
};

/**
 * Accepted readings of a node arrived at @p now_ms: the error state follows the error entry in them (or
 * its absence), with an event when it changes. @return 0 or -ENOENT.
 */
int implab_nodes_error_update(uint16_t node_id, const struct implab_imptalk_readings *r, int64_t now_ms);

/** @return 0 with @p e filled in (all 0 if the node never had an error), or -ENOENT. */
int implab_nodes_error_get(uint16_t node_id, struct implab_node_error *e);

/** @return true if any node has an error now. */
bool implab_nodes_any_error(void);

/*
 * Commands to the nodes (include/implab/imptalk.h). One command per node waits in RAM; it is sent after
 * every message of the node (its receive window) until the node answers with a status, at most
 * IMPLAB_NODES_COMMAND_TRIES times. Every command ends with the event node_cmd_result and its code: S0000
 * done, or an error (the node's answer, E3101 when it never answered). The nexus's command counter of each
 * node and the node's report interval are kept in flash.
 */
#define IMPLAB_NODES_COMMAND_TRIES 10
/** The report interval the user may set (command set_interval), seconds: the same on the screen and the page. */
#define IMPLAB_NODES_INTERVAL_MIN 2
#define IMPLAB_NODES_INTERVAL_MAX 3600

/**
 * Queue a command for a node (it replaces one still waiting), with the event node_cmd.
 * @return 0, -ENOENT or a flash error.
 */
int implab_nodes_command(uint16_t node_id, uint8_t code, int32_t arg);

/**
 * A message of the node arrived: the command to send in its receive window now.
 * @return 0 with @p cmd set, or -ENOENT (nothing waits).
 */
int implab_nodes_command_next(uint16_t node_id, struct implab_imptalk_command *cmd);

/** @return true and the code of the command that waits for the node's answer. */
bool implab_nodes_command_waiting(uint16_t node_id, uint8_t *code);

/** How the last command of a node ended (RAM, since the nexus started). */
struct implab_node_command_result {
	uint8_t code;    /**< the command (enum implab_imptalk_command_code) */
	uint16_t result; /**< S0000 (0) done, else an error code (include/implab/errors.h) */
	bool valid;
};

/** @return 0 with the last ended command of @p node_id in @p r, or -ENOENT (none since start). */
int implab_nodes_command_result(uint16_t node_id, struct implab_node_command_result *r);

/**
 * An accepted status message of the node arrived at @p now_ms: it answers the waiting command (which then
 * stops waiting), and gives the node's interval. A node that confirmed "forget" is removed.
 * @return 0 or -ENOENT.
 */
int implab_nodes_status(uint16_t node_id, const struct implab_imptalk_status *st, int64_t now_ms);

/** The latest status of the node since start and when it came. @return 0 or -ENOENT (none). */
int implab_nodes_status_get(uint16_t node_id, struct implab_imptalk_status *st, int64_t *at_ms);

/** @return the node's report interval in seconds, 0 if not known yet. */
uint16_t implab_nodes_interval(uint16_t node_id);

/**
 * How long a node may stay quiet before it counts as silent ("late": no messages): no_data_n missed
 * reports (N x its interval, plus 1 s for radio delays; N = 2 by default), or CONFIG_IMPLAB_NODES_ACTIVE_S
 * while its interval is not known. @return milliseconds.
 */
uint32_t implab_nodes_silent_ms(uint16_t node_id);

/*
 * Warnings of a node (doc/devices.en.md, "Warnings"), set by the user for each node, kept in flash
 * ("implab/nodes/<id>w"): the rule of each quantity of the node's list (include/implab/warnings.h), after
 * how many missed reports it counts as silent, and whether it is offline (switched off on purpose: no
 * tile on Home, no warnings).
 */
#define IMPLAB_NODES_NO_DATA_DEFAULT 2
#define IMPLAB_NODES_NO_DATA_MAX     10

struct implab_node_warnings {
	uint8_t no_data_n; /**< missed reports before "no data", 1..IMPLAB_NODES_NO_DATA_MAX */
	bool offline;
	struct implab_warning_rule rules[IMPLAB_IMPTALK_MAX_VALUES]; /**< by the place in the node's list */
};

/** The node's warning settings (the defaults if never set). @return 0 or -ENOENT. */
int implab_nodes_warnings_get(uint16_t node_id, struct implab_node_warnings *w);

/**
 * Keep the node's warning settings, with the event setting_changed (and node_offline / node_online when
 * offline changes; a node set offline has no active warnings any more).
 * @return 0, -EINVAL (N out of range or an invalid rule), -ENOENT or a flash error.
 */
int implab_nodes_warnings_set(uint16_t node_id, const struct implab_node_warnings *w);

/**
 * Accepted readings of a node arrived at @p now_ms: check its warning rules (events warning and
 * warning_cleared). An offline node that sends is online again by itself (event node_online, and
 * implab_nodes_back_online() tells the screen once).
 */
void implab_nodes_warnings_readings(uint16_t node_id, const struct implab_imptalk_readings *r, int64_t now_ms);

/** An active threshold warning. */
struct implab_node_warning_active {
	uint16_t node_id;
	uint8_t quantity; /**< the place in the node's list */
	uint8_t kind;     /**< enum implab_warning_kind */
	int64_t since_ms; /**< k_uptime_get() when it began */
};

/** The active threshold warnings of all nodes (of @p node_id only, if not 0). @return their number. */
size_t implab_nodes_warnings_active(uint16_t node_id, struct implab_node_warning_active *out, size_t max);

/** A threshold warning that ended (the history of a node since the nexus started; all in EVENTS.CSV). */
struct implab_node_warning_past {
	uint8_t quantity; /**< the place in the node's list */
	uint8_t kind;     /**< enum implab_warning_kind */
	int32_t limit;    /**< the threshold it had (it may be changed later) */
	int64_t since_ms; /**< k_uptime_get() when it began */
	int64_t end_ms;   /**< when it ended */
};

#define IMPLAB_NODES_WARNING_HISTORY 1 /* the last one only; the whole history is read from the card */

/** The last IMPLAB_NODES_WARNING_HISTORY warnings of a node that ended, newest first. @return their number. */
size_t implab_nodes_warnings_past(uint16_t node_id, struct implab_node_warning_past *out, size_t max);

/** @return true once with @p node_id for each offline node that sent again (for a notice on the screen). */
bool implab_nodes_back_online(uint16_t *node_id);

/**
 * The node_ids of all known nodes in the screen order (Home, All nodes, Warnings, Settings -> Nodes): as
 * set with implab_nodes_move(), nodes added since then at the end, lowest first. @return their number.
 */
size_t implab_nodes_list(uint16_t *ids, size_t max);

/**
 * Move a node one place earlier (@p dir -1) or later (+1) in the screen order, kept in flash
 * ("implab/nodes/order"). @return 0, -ENOENT (not known), -EINVAL (already first / last, or a bad @p dir)
 * or a flash error code.
 */
int implab_nodes_move(uint16_t node_id, int dir);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_NODES_H_ */
