/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nodes known to the nexus (see include/implab/nodes.h). Keys: "implab/nodes/next" (uint16_t, the next
 * node_id), "implab/nodes/<id>" (struct implab_node), "implab/nodes/<id>c" (uint32_t, last counter),
 * "implab/nodes/<id>x" (struct extra: command counter, report interval, the message types the node sends),
 * "implab/nodes/<id>i" (struct implab_imptalk_node_info: what the node told about itself), "implab/nodes/<id>w" (struct
 * implab_node_warnings), "implab/nodes/order" (uint16_t node_ids: the order on the screen).
 */

/* strnlen() */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <zephyr/sys/crc.h>

#include <implab/clock.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/nodes.h>
#include <implab/reset.h>
#include <implab/value.h>

LOG_MODULE_REGISTER(implab_nodes, LOG_LEVEL_INF);

#define NODES CONFIG_IMPLAB_NODES_MAX

/* Kept in flash next to the node entry ("implab/nodes/<id>x"), so the entry itself keeps its format. */
struct extra {
	uint32_t cmd_counter; /* the last command counter given to the node */
	uint16_t interval_s;  /* the node's report interval, 0 = not known */
	uint8_t type_count;   /* the message types the node named when joining */
	uint8_t types[IMPLAB_IMPTALK_JOIN_TYPES_MAX];
};

/* What every node sends, when it named nothing (implab_nodes_add()). */
static const uint8_t base_types[] = {IMPLAB_IMPTALK_READINGS, IMPLAB_IMPTALK_STATUS};

struct slot {
	bool used;
	struct implab_node node;
	uint32_t counter;
	uint32_t saved_counter;
	struct extra extra;
	struct implab_node_warnings warn;
	struct implab_node_models models;
	/* RAM only */
	struct implab_warning_track tracks[IMPLAB_IMPTALK_MAX_VALUES][2]; /* [quantity][above, below] */
	bool back_online; /* sent while offline: tell the screen once */
	struct implab_node_warning_past past[IMPLAB_NODES_WARNING_HISTORY]; /* newest first */
	uint8_t past_count;
	struct implab_node_error error;
	uint32_t ack_counter; /* the message acknowledged last, and how often */
	uint8_t acks;
	struct implab_imptalk_command cmd; /* waiting while tries > 0 */
	uint8_t tries;
	struct implab_node_command_result last_cmd; /* how the last command ended */
	struct {
		int64_t next_ms; /* the next event node_refused for this code not before (0: the first at once) */
		uint32_t repeats; /* refusals not written since the last event */
	} refused[2];         /* E3901, E3902 */
	bool have_status;
	struct implab_imptalk_status status;
	int64_t status_ms;
	bool have_info;
	struct implab_imptalk_node_info info;
	char join_type[IMPLAB_IMPTALK_NODE_TYPE_MAX + 1]; /* RAM only: from the join request, until the information */
	bool have_link;
	struct implab_node_link_report link; /* RAM only: the last link report */
};

static struct slot slots[NODES];
static uint16_t next_id = 1;
/* The order on the screen (implab_nodes_move()); ids not in it follow, lowest first. */
static uint16_t order[NODES];
static size_t order_n;
/* Values read before their node entry (settings come in any order), applied when the entry arrives. */
static struct {
	uint16_t id;
	bool have_counter;
	uint32_t counter;
	bool have_extra;
	struct extra extra;
	bool have_warn;
	struct implab_node_warnings warn;
	bool have_models;
	struct implab_node_models models;
	bool have_info;
	struct implab_imptalk_node_info info;
} pending[NODES];

/* The node information being put together: one node at a time (another one starting takes the place). */
static struct {
	uint16_t id;
	uint8_t next;
	uint8_t parts;
	size_t len;
	uint8_t data[IMPLAB_IMPTALK_INFO_MAX];
} assembly;

static const struct implab_node_warnings default_warnings = {.no_data_n = IMPLAB_NODES_NO_DATA_DEFAULT};

static bool warnings_valid(const struct implab_node_warnings *w)
{
	if (w->no_data_n < 1 || w->no_data_n > IMPLAB_NODES_NO_DATA_MAX) {
		return false;
	}
	for (int i = 0; i < IMPLAB_IMPTALK_MAX_VALUES; i++) {
		if (!implab_warning_rule_is_valid(&w->rules[i])) {
			return false;
		}
	}
	return true;
}

/* The place for early values of @p id. */
static int pending_of(uint16_t id)
{
	for (int i = 0; i < NODES; i++) {
		if (pending[i].id == id) {
			return i;
		}
	}
	for (int i = 0; i < NODES; i++) {
		if (pending[i].id == 0) {
			pending[i].id = id;
			return i;
		}
	}
	return -1;
}
static K_MUTEX_DEFINE(lock);

/* History lines for NODES.CSV waiting for the card (a few: joins and renames are rare). */
#define HISTORY 4
static struct implab_node_history history[HISTORY];
static uint32_t history_total, history_written, history_lost;

/* The node type code the nexus knows: of the join request until the node's signed information, then of that. */
static const char *type_of(const struct slot *s)
{
	return s->join_type[0] != '\0' ? s->join_type : s->have_info ? s->info.type : "";
}

/* Queue a history line of @p s's node (the lock is held). Never the key. */
static void history_add(const struct slot *s, enum implab_node_event event)
{
	const struct implab_node *n = &s->node;
	struct implab_node_history *h;

	if (history_total - history_written == HISTORY) {
		history_written++; /* the oldest is dropped */
		history_lost++;
	}
	h = &history[history_total % HISTORY];
	*h = (struct implab_node_history){.event = event, .id = n->id};
	if (implab_clock_time_at(k_uptime_get(), &h->time, &h->uncertain) != 0 ||
	    !implab_datetime_is_valid(&h->time)) {
		/* Before the clock started: the start of the uncertain time (as for events). */
		h->time = (struct implab_datetime){2000, 1, 1, 0, 0, 0};
		h->uncertain = true;
	}
	memcpy(h->uuid, n->uuid, sizeof(h->uuid));
	strcpy(h->type, type_of(s));
	strcpy(h->name, n->name);
	if (event == IMPLAB_NODE_JOINED || event == IMPLAB_NODE_KNOWN) {
		h->count = n->count;
		memcpy(h->quantities, n->quantities, sizeof(h->quantities));
		h->models = s->models;
	}
	history_total++;
}

static struct slot *by_id(uint16_t id)
{
	for (int i = 0; i < NODES; i++) {
		if (slots[i].used && slots[i].node.id == id) {
			return &slots[i];
		}
	}
	return NULL;
}

static struct slot *free_slot(void)
{
	for (int i = 0; i < NODES; i++) {
		if (!slots[i].used) {
			return &slots[i];
		}
	}
	return NULL;
}

static int on_load(const char *key, size_t len, settings_read_cb read, void *arg)
{
	char *end;
	unsigned long id;

	if (strcmp(key, "next") == 0) {
		uint16_t v;

		if (len == sizeof(v) && read(arg, &v, len) == (ssize_t)len && v > 0) {
			next_id = MAX(next_id, v);
		}
		return 0;
	}
	if (strcmp(key, "order") == 0) {
		if (len % sizeof(order[0]) == 0 && len <= sizeof(order) && read(arg, order, len) == (ssize_t)len) {
			order_n = len / sizeof(order[0]);
		}
		return 0;
	}
	id = strtoul(key, &end, 10);
	if (end == key || id == 0 || id > UINT16_MAX) {
		return -ENOENT;
	}
	if (*end == '\0') {
		struct implab_node n;
		struct slot *s = by_id((uint16_t)id);

		if (len != sizeof(n) || read(arg, &n, len) != (ssize_t)len || n.id != id ||
		    n.count > IMPLAB_IMPTALK_MAX_VALUES) {
			LOG_WRN("stored node %lu not valid, ignored", id);
			return 0;
		}
		if (s == NULL) {
			s = free_slot();
			if (s != NULL) {
				s->warn = default_warnings; /* until its own settings arrive */
			}
		}
		if (s != NULL) {
			s->used = true;
			s->node = n;
			next_id = MAX(next_id, (uint16_t)(id + 1));
			for (int i = 0; i < NODES; i++) {
				if (pending[i].id == id) {
					if (pending[i].have_counter) {
						s->counter = pending[i].counter;
						s->saved_counter = pending[i].counter;
					}
					if (pending[i].have_extra) {
						s->extra = pending[i].extra;
					}
					if (pending[i].have_warn) {
						s->warn = pending[i].warn;
					}
					if (pending[i].have_models) {
						s->models = pending[i].models;
					}
					if (pending[i].have_info) {
						s->info = pending[i].info;
						s->have_info = true;
					}
					memset(&pending[i], 0, sizeof(pending[i]));
				}
			}
		}
		return 0;
	}
	if (strcmp(end, "c") == 0) {
		uint32_t c;
		struct slot *s = by_id((uint16_t)id);

		if (len != sizeof(c) || read(arg, &c, len) != (ssize_t)len) {
			return 0;
		}
		if (s != NULL) {
			s->counter = c;
			s->saved_counter = c;
		} else {
			int p = pending_of((uint16_t)id);

			if (p >= 0) {
				pending[p].have_counter = true;
				pending[p].counter = c;
			}
		}
		return 0;
	}
	if (strcmp(end, "m") == 0) {
		struct implab_node_models m;
		struct slot *s = by_id((uint16_t)id);

		if (len != sizeof(m) || read(arg, &m, len) != (ssize_t)len) {
			return 0;
		}
		for (int i = 0; i < IMPLAB_IMPTALK_MAX_VALUES; i++) {
			m.name[i][IMPLAB_NODES_MODEL_MAX] = '\0';
		}
		if (s != NULL) {
			s->models = m;
		} else {
			int p = pending_of((uint16_t)id);

			if (p >= 0) {
				pending[p].have_models = true;
				pending[p].models = m;
			}
		}
		return 0;
	}
	if (strcmp(end, "i") == 0) {
		struct implab_imptalk_node_info info;
		struct slot *s = by_id((uint16_t)id);

		if (len != sizeof(info) || read(arg, &info, len) != (ssize_t)len) {
			return 0;
		}
		info.type[IMPLAB_IMPTALK_NODE_TYPE_MAX] = '\0';
		info.board[IMPLAB_IMPTALK_BOARD_MAX] = '\0';
		info.link[IMPLAB_IMPTALK_LINK_MAX] = '\0';
		info.description[IMPLAB_IMPTALK_DESCRIPTION_MAX] = '\0';
		info.build[IMPLAB_IMPTALK_BUILD_MAX] = '\0';
		if (s != NULL) {
			s->info = info;
			s->have_info = true;
		} else {
			int p = pending_of((uint16_t)id);

			if (p >= 0) {
				pending[p].have_info = true;
				pending[p].info = info;
			}
		}
		return 0;
	}
	if (strcmp(end, "w") == 0) {
		struct implab_node_warnings w;
		struct slot *s = by_id((uint16_t)id);

		if (len != sizeof(w) || read(arg, &w, len) != (ssize_t)len || !warnings_valid(&w)) {
			LOG_WRN("stored warnings of node %lu not valid, defaults used", id);
			return 0;
		}
		if (s != NULL) {
			s->warn = w;
		} else {
			int p = pending_of((uint16_t)id);

			if (p >= 0) {
				pending[p].have_warn = true;
				pending[p].warn = w;
			}
		}
		return 0;
	}
	if (strcmp(end, "x") == 0) {
		struct extra x;
		struct slot *s = by_id((uint16_t)id);

		if (len != sizeof(x) || read(arg, &x, len) != (ssize_t)len) {
			return 0;
		}
		if (s != NULL) {
			s->extra = x;
		} else {
			int p = pending_of((uint16_t)id);

			if (p >= 0) {
				pending[p].have_extra = true;
				pending[p].extra = x;
			}
		}
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(implab_nodes, "implab/nodes", NULL, on_load, NULL, NULL);

static int save_node(const struct slot *s)
{
	char key[24];

	snprintf(key, sizeof(key), "implab/nodes/%u", s->node.id);
	return settings_save_one(key, &s->node, sizeof(s->node));
}

static int save_counter(struct slot *s)
{
	char key[24];

	snprintf(key, sizeof(key), "implab/nodes/%uc", s->node.id);
	s->saved_counter = s->counter;
	return settings_save_one(key, &s->counter, sizeof(s->counter));
}

static int save_extra(const struct slot *s)
{
	char key[24];

	snprintf(key, sizeof(key), "implab/nodes/%ux", s->node.id);
	return settings_save_one(key, &s->extra, sizeof(s->extra));
}

static bool list_valid(const struct implab_node_quantity *q, uint8_t count)
{
	if (count == 0 || count > IMPLAB_IMPTALK_MAX_VALUES || q == NULL) {
		return false;
	}
	for (uint8_t i = 0; i < count; i++) {
		if (q[i].decimals > IMPLAB_RECORD_MAX_DECIMALS || q[i].name[0] == '\0' || q[i].sensor_name[0] == '\0' ||
		    strnlen(q[i].name, sizeof(q[i].name)) == sizeof(q[i].name) ||
		    strnlen(q[i].sensor_name, sizeof(q[i].sensor_name)) == sizeof(q[i].sensor_name)) {
			return false;
		}
	}
	return true;
}

int implab_nodes_add(const uint8_t *uuid, const uint8_t *key, const struct implab_node_quantity *quantities,
		     uint8_t count, uint16_t *node_id)
{
	return implab_nodes_add_models(uuid, key, quantities, count, NULL, NULL, 0, NULL, node_id);
}

int implab_nodes_add_models(const uint8_t *uuid, const uint8_t *key, const struct implab_node_quantity *quantities,
			    uint8_t count, const struct implab_node_models *models, const uint8_t *types,
			    uint8_t type_count, const char *type, uint16_t *node_id)
{
	int err;

	if (types == NULL) {
		types = base_types;
		type_count = ARRAY_SIZE(base_types);
	}
	if (uuid == NULL || key == NULL || !list_valid(quantities, count) || type_count == 0 ||
	    type_count > IMPLAB_IMPTALK_JOIN_TYPES_MAX || (type != NULL && !implab_imptalk_node_type_valid(type))) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = NULL;

	for (int i = 0; i < NODES && s == NULL; i++) {
		if (slots[i].used && memcmp(slots[i].node.uuid, uuid, IMPLAB_IMPTALK_UUID_LEN) == 0) {
			s = &slots[i];
		}
	}
	bool again = s != NULL;

	if (s == NULL) {
		s = free_slot();
		if (s == NULL) {
			k_mutex_unlock(&lock);
			return -ENOMEM;
		}
		*s = (struct slot){.used = true, .warn = default_warnings};
		s->node.id = next_id++;
		memcpy(s->node.uuid, uuid, IMPLAB_IMPTALK_UUID_LEN);
		snprintf(s->node.name, sizeof(s->node.name), "node-%u", s->node.id);
		err = settings_save_one("implab/nodes/next", &next_id, sizeof(next_id));
		if (err != 0) {
			LOG_ERR("next node_id not saved (%d)", err);
		}
	}
	/* Rules are by the place in the list: another list (new firmware) would apply them to other quantities. */
	bool list_changed = again && (s->node.count != count ||
				      memcmp(s->node.quantities, quantities, count * sizeof(quantities[0])) != 0);

	if (list_changed) {
		memset(s->warn.rules, 0, sizeof(s->warn.rules));
	}
	memset(s->tracks, 0, sizeof(s->tracks)); /* warnings start again with the new key */
	s->past_count = 0;
	if (models != NULL) {
		s->models = *models;
	} else {
		memset(&s->models, 0, sizeof(s->models));
	}
	memcpy(s->node.key, key, IMPLAB_IMPTALK_KEY_LEN);
	s->node.count = count;
	memcpy(s->node.quantities, quantities, count * sizeof(quantities[0]));
	s->counter = 0;
	s->error = (struct implab_node_error){0}; /* sensor numbers may mean other sensors now */
	/* A new key: commands count from 1 again; the node tells its interval when asked. */
	s->extra = (struct extra){.type_count = type_count};
	memcpy(s->extra.types, types, type_count);
	s->ack_counter = 0;
	s->acks = 0;
	s->cmd = (struct implab_imptalk_command){0};
	s->tries = 0;
	s->have_status = false;
	/* A label until the node's signed information comes (implab_nodes_info_set()); RAM only. */
	if (type != NULL) {
		strcpy(s->join_type, type);
	} else {
		s->join_type[0] = '\0';
	}
	err = save_node(s);
	if (err == 0) {
		err = save_counter(s);
	}
	if (err == 0) {
		err = save_extra(s);
	}
	if (err == 0) {
		char mkey[24];

		snprintf(mkey, sizeof(mkey), "implab/nodes/%um", s->node.id);
		err = settings_save_one(mkey, &s->models, sizeof(s->models));
	}
	if (err == 0 && (!again || list_changed)) {
		char wkey[24];

		snprintf(wkey, sizeof(wkey), "implab/nodes/%uw", s->node.id);
		err = settings_save_one(wkey, &s->warn, sizeof(s->warn));
	}
	*node_id = s->node.id;
	history_add(s, IMPLAB_NODE_JOINED);
	/* Never the key in an event or the log. */
	implab_event_code(IMPLAB_EVENT_NODE_JOINED, IMPLAB_SUCCESS_NODE_JOINED, "node=%u again=%u", s->node.id,
			  again ? 1 : 0);
	k_mutex_unlock(&lock);
	return err;
}

int implab_nodes_get(uint16_t node_id, struct implab_node *node)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL) {
		*node = s->node;
	}
	k_mutex_unlock(&lock);
	return s != NULL ? 0 : -ENOENT;
}

int implab_nodes_find(const uint8_t *uuid, uint16_t *node_id)
{
	int ret = -ENOENT;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < NODES; i++) {
		if (slots[i].used && memcmp(slots[i].node.uuid, uuid, IMPLAB_IMPTALK_UUID_LEN) == 0) {
			*node_id = slots[i].node.id;
			ret = 0;
			break;
		}
	}
	k_mutex_unlock(&lock);
	return ret;
}

int implab_nodes_accept(uint16_t node_id, uint32_t counter)
{
	int ret = 0;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		ret = -ENOENT;
	} else if (counter == s->counter) {
		ret = -EALREADY; /* the same message again: the node repeats it until the next */
	} else if (counter < s->counter) {
		ret = -ESTALE; /* older than the last one taken: played again (the node counts from 1 after joining) */
	} else {
		s->counter = counter;
		if (s->counter - s->saved_counter >= IMPLAB_NODES_COUNTER_SAVE) {
			save_counter(s);
		}
	}
	k_mutex_unlock(&lock);
	return ret;
}

bool implab_nodes_sends(uint16_t node_id, uint8_t type)
{
	bool yes = false;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	for (uint8_t i = 0; s != NULL && i < s->extra.type_count && i < IMPLAB_IMPTALK_JOIN_TYPES_MAX && !yes; i++) {
		yes = s->extra.types[i] == type;
	}
	k_mutex_unlock(&lock);
	return yes;
}

bool implab_nodes_ack(uint16_t node_id, uint32_t counter, bool fresh)
{
	bool yes = false;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL) {
		if (fresh || counter != s->ack_counter) {
			s->ack_counter = counter;
			s->acks = 0;
		}
		yes = s->acks < IMPLAB_NODES_ACKS_MAX;
		if (yes) {
			s->acks++;
		}
	}
	k_mutex_unlock(&lock);
	return yes;
}

int implab_nodes_info_part(uint16_t node_id, const struct implab_imptalk_info_part *p)
{
	if (p == NULL || p->len == 0 || p->len > IMPLAB_IMPTALK_INFO_PART_DATA || p->parts == 0 ||
	    p->parts > IMPLAB_IMPTALK_INFO_PARTS_MAX || p->part >= p->parts || by_id(node_id) == NULL) {
		return p == NULL || by_id(node_id) != NULL ? -EINVAL : -ENOENT;
	}
	if (p->part == 0) {
		assembly.id = node_id;
		assembly.parts = p->parts;
		assembly.next = 0;
		assembly.len = 0;
	}
	/* Parts of another node, of another count, or one missing between: start again at the next part 0. */
	if (assembly.id != node_id || p->parts != assembly.parts || p->part != assembly.next) {
		assembly.id = 0;
		return -EINVAL;
	}
	memcpy(&assembly.data[assembly.len], p->data, p->len);
	assembly.len += p->len;
	assembly.next++;
	if (assembly.next < assembly.parts) {
		return 0;
	}
	struct implab_imptalk_node_info info;
	int err = implab_imptalk_node_info_read(assembly.data, assembly.len, &info);

	assembly.id = 0;
	if (err != 0) {
		LOG_WRN("node %u: its information is not valid, not taken", node_id);
		return -EINVAL;
	}
	err = implab_nodes_info_set(node_id, &info);
	return err == 0 ? 1 : err;
}

/* Field by field (not memcmp: the bytes between the fields are not defined). */
static bool info_same(const struct implab_imptalk_node_info *a, const struct implab_imptalk_node_info *b)
{
	return memcmp(a->firmware, b->firmware, 4) == 0 && strcmp(a->type, b->type) == 0 &&
	       strcmp(a->board, b->board) == 0 && strcmp(a->link, b->link) == 0 && a->power == b->power &&
	       a->battery_mv == b->battery_mv && a->interval_s == b->interval_s &&
	       strcmp(a->description, b->description) == 0 && strcmp(a->build, b->build) == 0;
}

int implab_nodes_info_set(uint16_t node_id, const struct implab_imptalk_node_info *info)
{
	int err = 0;

	if (info == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return -ENOENT;
	}
	/* Another code than the last line of NODES.CSV has: a "known" line with this one (below). */
	bool type_changed = strcmp(type_of(s), info->type) != 0;

	/* The join request is not signed, the information is: the information decides. */
	if (s->join_type[0] != '\0' && strcmp(s->join_type, info->type) != 0) {
		LOG_WRN("node %u: type %s in its signed information, %s in its join request", node_id, info->type,
			s->join_type);
	}
	s->join_type[0] = '\0';
	if (s->have_info && strcmp(s->info.type, info->type) != 0) {
		LOG_WRN("node %u: type %s now, %s before (another node type: join it again?)", node_id, info->type,
			s->info.type);
	}
	if (s->have_info && memcmp(s->info.firmware, info->firmware, 4) != 0) {
		implab_event(IMPLAB_EVENT_NODE_FIRMWARE, "node=%u from=%u.%u.%u to=%u.%u.%u", node_id, s->info.firmware[0],
			     s->info.firmware[1], s->info.firmware[2], info->firmware[0], info->firmware[1],
			     info->firmware[2]);
	}
	bool changed = !s->have_info || !info_same(&s->info, info);

	/* Copied field by field into a cleared record, so what is written to flash is fully defined. */
	memset(&s->info, 0, sizeof(s->info));
	memcpy(s->info.firmware, info->firmware, 4);
	strcpy(s->info.type, info->type);
	strcpy(s->info.board, info->board);
	strcpy(s->info.link, info->link);
	s->info.power = info->power;
	s->info.battery_mv = info->battery_mv;
	s->info.interval_s = info->interval_s;
	strcpy(s->info.description, info->description);
	strcpy(s->info.build, info->build);
	s->have_info = true;
	if (type_changed) {
		history_add(s, IMPLAB_NODE_KNOWN);
	}
	if (changed) {
		char key[24];

		snprintf(key, sizeof(key), "implab/nodes/%ui", node_id);
		err = settings_save_one(key, &s->info, sizeof(s->info));
	}
	/* The node's interval is in it: no need to ask the node (as the status after a command). */
	if (err == 0 && info->interval_s != 0 && info->interval_s != s->extra.interval_s) {
		s->extra.interval_s = info->interval_s;
		err = save_extra(s);
	}
	k_mutex_unlock(&lock);
	return err;
}

int implab_nodes_info_get(uint16_t node_id, struct implab_imptalk_node_info *info)
{
	int err = -ENOENT;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL && s->have_info) {
		*info = s->info;
		err = 0;
	}
	k_mutex_unlock(&lock);
	return err;
}

void implab_nodes_node_event(uint16_t node_id, const struct implab_imptalk_event *e, uint16_t age_s, int64_t now_ms)
{
	/* Room for the longest fields; the event keeps IMPLAB_EVENT_DETAIL_MAX of it (node_ids are small). */
	char detail[64];
	int n;

	if (e == NULL) {
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return;
	}
	switch (e->code) {
	case IMPLAB_SUCCESS_NODE_STARTED:
	case IMPLAB_ERROR_NODE_RESET_WATCHDOG:
	case IMPLAB_ERROR_NODE_RESET_FAULT:
	case IMPLAB_ERROR_NODE_RESET_BROWNOUT:
		n = snprintf(detail, sizeof(detail), "node=%u reason=%s", node_id, implab_reset_name(e->arg));
		break;
	case IMPLAB_SUCCESS_LINK_REPORT: {
		/* The bytes of the argument (lib/node): RSSI here at the node, RSSI at the nexus, sent, unacked. */
		uint32_t a = (uint32_t)e->arg;

		s->link = (struct implab_node_link_report){.down = (int8_t)(a & 0xff),
							   .up = (int8_t)((a >> 8) & 0xff),
							   .sent = (uint8_t)((a >> 16) & 0xff),
							   .unacked = (uint8_t)(a >> 24),
							   .at_ms = now_ms};
		s->have_link = true;
		n = snprintf(detail, sizeof(detail), "node=%u up=%d down=%d sent=%u unacked=%u", node_id, s->link.up,
			     s->link.down, s->link.sent, s->link.unacked);
		break;
	}
	case IMPLAB_ERROR_READINGS_UNACKED:
		n = e->arg > 0 ? snprintf(detail, sizeof(detail), "node=%u repeats=%d", node_id, e->arg)
			       : snprintf(detail, sizeof(detail), "node=%u", node_id);
		break;
	case IMPLAB_ERROR_NODE_TOO_HOT:
		/* Tenths of a degree. */
		n = snprintf(detail, sizeof(detail), "node=%u temp=%s%d.%d", node_id, e->arg < 0 ? "-" : "",
			     abs(e->arg) / 10, abs(e->arg) % 10);
		break;
	case IMPLAB_ERROR_NODE_MEMORY_LOW:
		n = snprintf(detail, sizeof(detail), "node=%u free=%d", node_id, e->arg);
		break;
	default:
		n = snprintf(detail, sizeof(detail), "node=%u arg=%d", node_id, e->arg);
		break;
	}
	/* How long ago it happened at the node, when it is not now (and there is room). */
	if (age_s > 0 && n > 0 && (size_t)n < sizeof(detail)) {
		snprintf(&detail[n], sizeof(detail) - n, " age_s=%u", age_s);
	}
	k_mutex_unlock(&lock);
	implab_event_code((e->flags & IMPLAB_IMPTALK_EVENT_ENDED) ? IMPLAB_EVENT_NODE_EVENT_CLEARED : IMPLAB_EVENT_NODE_EVENT,
			  e->code, "%s", detail);
}

int implab_nodes_link_report(uint16_t node_id, struct implab_node_link_report *r)
{
	int err = -ENOENT;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL && s->have_link) {
		*r = s->link;
		err = 0;
	}
	k_mutex_unlock(&lock);
	return err;
}

void implab_nodes_refused(uint16_t node_id, uint16_t code, int64_t now_ms)
{
	int which = code == IMPLAB_ERROR_NODE_REPLAYED ? 1 : 0;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL) {
		if (now_ms < s->refused[which].next_ms) {
			s->refused[which].repeats++;
		} else {
			/* Never anything of the message itself. */
			if (s->refused[which].repeats > 0) {
				implab_event_code(IMPLAB_EVENT_NODE_REFUSED, code, "node=%u repeats=%u", node_id,
						  (unsigned int)s->refused[which].repeats);
			} else {
				implab_event_code(IMPLAB_EVENT_NODE_REFUSED, code, "node=%u", node_id);
			}
			s->refused[which].next_ms = now_ms + IMPLAB_NODES_REFUSED_EVERY_MS;
			s->refused[which].repeats = 0;
		}
	}
	k_mutex_unlock(&lock);
}

int implab_nodes_set_name(uint16_t node_id, const char *name)
{
	int err;

	if (!implab_node_name_is_valid(name)) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		err = -ENOENT;
	} else {
		strcpy(s->node.name, name);
		err = save_node(s);
		history_add(s, IMPLAB_NODE_RENAMED);
	}
	k_mutex_unlock(&lock);
	return err;
}

int implab_nodes_remove(uint16_t node_id)
{
	char key[24];
	int err;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return -ENOENT;
	}
	snprintf(key, sizeof(key), "implab/nodes/%u", node_id);
	err = settings_delete(key);
	snprintf(key, sizeof(key), "implab/nodes/%uc", node_id);
	settings_delete(key);
	snprintf(key, sizeof(key), "implab/nodes/%ux", node_id);
	settings_delete(key);
	snprintf(key, sizeof(key), "implab/nodes/%uw", node_id);
	settings_delete(key);
	snprintf(key, sizeof(key), "implab/nodes/%um", node_id);
	settings_delete(key);
	snprintf(key, sizeof(key), "implab/nodes/%ui", node_id);
	settings_delete(key);
	history_add(s, IMPLAB_NODE_FORGOTTEN);
	memset(s, 0, sizeof(*s));
	implab_event_code(IMPLAB_EVENT_NODE_REMOVED, IMPLAB_SUCCESS_NODE_REMOVED, "node=%u", node_id);
	k_mutex_unlock(&lock);
	return err;
}

/* The sensor's name from the node's list, for the event. */
static const char *sensor_name(const struct implab_node *node, uint8_t sensor)
{
	for (uint8_t i = 0; i < node->count; i++) {
		if (node->quantities[i].sensor == sensor) {
			return node->quantities[i].sensor_name;
		}
	}
	return "?";
}

int implab_nodes_error_update(uint16_t node_id, const struct implab_imptalk_readings *r, int64_t now_ms)
{
	int32_t code = 0;
	uint8_t sensor = 0;

	for (uint8_t i = 0; i < r->count && code == 0; i++) {
		if (r->values[i].quantity == IMPLAB_IMPTALK_ERROR_QUANTITY && r->values[i].value != 0) {
			code = r->values[i].value;
			sensor = r->values[i].sensor;
		}
	}
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return -ENOENT;
	}
	struct implab_node_error *e = &s->error;

	if (code != e->code || (code != 0 && sensor != e->sensor)) {
		if (e->code != 0) {
			/* The error ended (or became another one): newest first, the oldest falls out. */
			memmove(&e->past[1], &e->past[0], sizeof(e->past) - sizeof(e->past[0]));
			e->past[0] = (struct implab_node_error_entry){
				.code = e->code, .sensor = e->sensor, .since_ms = e->since_ms, .end_ms = now_ms};
		}
		if (code != 0) {
			implab_event_code(IMPLAB_EVENT_NODE_ERROR, (uint16_t)code, "node=%u sensor=%s", node_id,
					  sensor_name(&s->node, sensor));
		} else {
			implab_event_code(IMPLAB_EVENT_NODE_ERROR_CLEARED, (uint16_t)e->code, "node=%u", node_id); /* the code that ended */
		}
		e->code = code;
		e->sensor = sensor;
		e->since_ms = now_ms;
	}
	k_mutex_unlock(&lock);
	return 0;
}

int implab_nodes_error_get(uint16_t node_id, struct implab_node_error *e)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL) {
		*e = s->error;
	}
	k_mutex_unlock(&lock);
	return s != NULL ? 0 : -ENOENT;
}

bool implab_nodes_any_error(void)
{
	bool any = false;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < NODES && !any; i++) {
		any = slots[i].used && slots[i].error.code != 0;
	}
	k_mutex_unlock(&lock);
	return any;
}

/*
 * How a command ended, always with the event node_cmd_result and its code (lock held): S0000 done, or an
 * error (the node's answer, E3101 without one, E3403 replaced). Never anything but the number argument.
 */
static void end_command(struct slot *s, uint16_t result)
{
	uint16_t id = s->node.id;
	const char *name = implab_imptalk_command_name(s->cmd.code);

	implab_event_code(IMPLAB_EVENT_NODE_COMMAND_RESULT, result, "node=%u cmd=%s arg=%d", id, name, (int)s->cmd.arg);
	if (result != IMPLAB_SUCCESS) {
		LOG_WRN("node %u: %s %d: " IMPLAB_CODE_FMT " %s", id, name, (int)s->cmd.arg, IMPLAB_CODE_ARG(result),
			implab_error_text(result));
	}
	s->last_cmd = (struct implab_node_command_result){.code = s->cmd.code, .result = result, .valid = true};
	s->cmd.code = 0;
	s->tries = 0;
}

int implab_nodes_command(uint16_t node_id, uint8_t code, int32_t arg)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return -ENOENT;
	}
	if (s->cmd.code != 0) {
		end_command(s, IMPLAB_ERROR_CMD_REPLACED); /* the one still waiting ends here */
	}
	/* A new counter for every command (not for its repeats), kept before it is sent. */
	s->extra.cmd_counter++;
	int err = save_extra(s);

	s->cmd = (struct implab_imptalk_command){
		.node_id = node_id, .counter = s->extra.cmd_counter, .code = code, .arg = arg};
	s->tries = IMPLAB_NODES_COMMAND_TRIES;
	implab_event(IMPLAB_EVENT_NODE_COMMAND, "node=%u cmd=%s arg=%d", node_id, implab_imptalk_command_name(code),
		     (int)arg);
	k_mutex_unlock(&lock);
	return err;
}

int implab_nodes_command_next(uint16_t node_id, struct implab_imptalk_command *cmd)
{
	int ret = -ENOENT;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL && s->tries > 0) {
		*cmd = s->cmd;
		s->tries--;
		ret = 0;
	} else if (s != NULL && s->cmd.code != 0) {
		/* All tries used and still no answer: the node is out of reach (E3101). */
		end_command(s, IMPLAB_ERROR_NODE_NOT_REACHED);
	}
	k_mutex_unlock(&lock);
	return ret;
}

int implab_nodes_command_result(uint16_t node_id, struct implab_node_command_result *r)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);
	bool have = s != NULL && s->last_cmd.valid;

	if (have) {
		*r = s->last_cmd;
	}
	k_mutex_unlock(&lock);
	return have ? 0 : -ENOENT;
}

bool implab_nodes_command_waiting(uint16_t node_id, uint8_t *code)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);
	bool waiting = s != NULL && s->cmd.code != 0;

	if (waiting && code != NULL) {
		*code = s->cmd.code;
	}
	k_mutex_unlock(&lock);
	return waiting;
}

int implab_nodes_status(uint16_t node_id, const struct implab_imptalk_status *st, int64_t now_ms)
{
	bool forgotten = false;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return -ENOENT;
	}
	s->status = *st;
	s->status_ms = now_ms;
	s->have_status = true;
	if (s->cmd.code != 0 && st->cmd_counter == s->cmd.counter) {
		forgotten = s->cmd.code == IMPLAB_IMPTALK_CMD_FORGET && st->result == IMPLAB_SUCCESS;
		end_command(s, st->result); /* answered */
	}
	if (st->interval_s != 0 && st->interval_s != s->extra.interval_s) {
		s->extra.interval_s = st->interval_s;
		if (save_extra(s) != 0) {
			LOG_ERR("node %u: interval not saved", node_id);
		}
	}
	k_mutex_unlock(&lock);
	/* The node cleared its key and asks to join again. */
	return forgotten ? implab_nodes_remove(node_id) : 0;
}

int implab_nodes_status_get(uint16_t node_id, struct implab_imptalk_status *st, int64_t *at_ms)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);
	bool have = s != NULL && s->have_status;

	if (have) {
		*st = s->status;
		*at_ms = s->status_ms;
	}
	k_mutex_unlock(&lock);
	return have ? 0 : -ENOENT;
}

uint16_t implab_nodes_interval(uint16_t node_id)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);
	uint16_t v = s != NULL ? s->extra.interval_s : 0;

	k_mutex_unlock(&lock);
	return v;
}

uint32_t implab_nodes_silent_ms(uint16_t node_id)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *sl = by_id(node_id);
	uint16_t s = sl != NULL ? sl->extra.interval_s : 0;
	uint32_t n = sl != NULL ? sl->warn.no_data_n : IMPLAB_NODES_NO_DATA_DEFAULT;

	k_mutex_unlock(&lock);
	return s != 0 ? n * s * 1000U + 1000U : (uint32_t)CONFIG_IMPLAB_NODES_ACTIVE_S * 1000U;
}

int implab_nodes_warnings_get(uint16_t node_id, struct implab_node_warnings *w)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL) {
		*w = s->warn;
	}
	k_mutex_unlock(&lock);
	return s != NULL ? 0 : -ENOENT;
}

int implab_nodes_warnings_set(uint16_t node_id, const struct implab_node_warnings *w)
{
	char key[24];

	if (w == NULL || !warnings_valid(w)) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return -ENOENT;
	}
	bool was_offline = s->warn.offline;

	s->warn = *w;
	if (w->offline != was_offline) {
		if (w->offline) {
			memset(s->tracks, 0, sizeof(s->tracks)); /* offline: no warnings */
			implab_event(IMPLAB_EVENT_NODE_OFFLINE, "node=%u", node_id);
		} else {
			implab_event(IMPLAB_EVENT_NODE_ONLINE, "node=%u by=user", node_id);
		}
	}
	snprintf(key, sizeof(key), "implab/nodes/%uw", node_id);
	int err = settings_save_one(key, &s->warn, sizeof(s->warn));

	implab_event(IMPLAB_EVENT_SETTING_CHANGED, "setting=warnings node=%u", node_id);
	k_mutex_unlock(&lock);
	return err;
}

void implab_nodes_warnings_readings(uint16_t node_id, const struct implab_imptalk_readings *r, int64_t now_ms)
{
	static const char *const kinds[] = {"max", "min"}; /* above the max, below the min */

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s == NULL) {
		k_mutex_unlock(&lock);
		return;
	}
	if (s->warn.offline) {
		/* It sends: online again by itself (doc/devices.en.md, "Node state"). */
		char key[24];

		s->warn.offline = false;
		s->back_online = true;
		snprintf(key, sizeof(key), "implab/nodes/%uw", node_id);
		if (settings_save_one(key, &s->warn, sizeof(s->warn)) != 0) {
			LOG_ERR("node %u: online state not saved", node_id);
		}
		implab_event(IMPLAB_EVENT_NODE_ONLINE, "node=%u by=messages", node_id);
	}
	for (uint8_t q = 0; q < s->node.count; q++) {
		const struct implab_node_quantity *nq = &s->node.quantities[q];

		for (uint8_t i = 0; i < r->count; i++) {
			if (r->values[i].sensor != nq->sensor || r->values[i].quantity != nq->quantity) {
				continue;
			}
			/* When the warnings began (the check resets the track when one ends). */
			int64_t began[2] = {s->tracks[q][0].since_ms, s->tracks[q][1].since_ms};

			for (int k = IMPLAB_WARNING_ABOVE; k <= IMPLAB_WARNING_BELOW; k++) {
				enum implab_warning_change ch = implab_warning_check(&s->warn.rules[q], k, r->values[i].value,
										     now_ms, &s->tracks[q][k]);
				char value[16];

				if (ch == IMPLAB_WARNING_BEGAN) {
					implab_value_format(r->values[i].value, nq->decimals, value, sizeof(value));
					implab_event_code(IMPLAB_EVENT_WARNING,
							  k == IMPLAB_WARNING_ABOVE ? IMPLAB_ERROR_ABOVE_MAX : IMPLAB_ERROR_BELOW_MIN,
							  "node=%u q=%s limit=%s value=%s", node_id, nq->name, kinds[k], value);
				} else if (ch == IMPLAB_WARNING_ENDED) {
					implab_event_code(IMPLAB_EVENT_WARNING_CLEARED,
							  k == IMPLAB_WARNING_ABOVE ? IMPLAB_ERROR_ABOVE_MAX : IMPLAB_ERROR_BELOW_MIN,
							  "node=%u q=%s limit=%s", node_id, nq->name, kinds[k]);
					memmove(&s->past[1], &s->past[0], sizeof(s->past) - sizeof(s->past[0]));
					s->past[0] = (struct implab_node_warning_past){
						.quantity = q, .kind = (uint8_t)k, .since_ms = began[k], .end_ms = now_ms,
						.limit = k == IMPLAB_WARNING_ABOVE ? s->warn.rules[q].above
										   : s->warn.rules[q].below};
					s->past_count = MIN(s->past_count + 1, IMPLAB_NODES_WARNING_HISTORY);
				}
			}
		}
	}
	k_mutex_unlock(&lock);
}

size_t implab_nodes_warnings_active(uint16_t node_id, struct implab_node_warning_active *out, size_t max)
{
	size_t n = 0;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < NODES; i++) {
		const struct slot *s = &slots[i];

		if (!s->used || (node_id != 0 && s->node.id != node_id) || s->warn.offline) {
			continue;
		}
		for (uint8_t q = 0; q < s->node.count; q++) {
			for (int k = IMPLAB_WARNING_ABOVE; k <= IMPLAB_WARNING_BELOW && n < max; k++) {
				if (implab_warning_active(&s->tracks[q][k])) {
					out[n++] = (struct implab_node_warning_active){
						.node_id = s->node.id, .quantity = q, .kind = (uint8_t)k,
						.since_ms = s->tracks[q][k].since_ms};
				}
			}
		}
	}
	k_mutex_unlock(&lock);
	return n;
}

size_t implab_nodes_warnings_past(uint16_t node_id, struct implab_node_warning_past *out, size_t max)
{
	size_t n = 0;

	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL) {
		n = MIN((size_t)s->past_count, max);
		memcpy(out, s->past, n * sizeof(out[0]));
	}
	k_mutex_unlock(&lock);
	return n;
}

bool implab_nodes_back_online(uint16_t *node_id)
{
	bool found = false;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < NODES && !found; i++) {
		if (slots[i].used && slots[i].back_online) {
			slots[i].back_online = false;
			*node_id = slots[i].node.id;
			found = true;
		}
	}
	k_mutex_unlock(&lock);
	return found;
}

/* All known nodes in the screen order; with the lock held. */
static size_t list_locked(uint16_t *ids, size_t max)
{
	size_t n = 0;

	for (size_t i = 0; i < order_n && n < max; i++) {
		bool twice = false;

		for (size_t k = 0; k < n; k++) {
			twice |= ids[k] == order[i];
		}
		if (!twice && by_id(order[i]) != NULL) {
			ids[n++] = order[i]; /* removed nodes are left out */
		}
	}
	for (uint32_t id = 1; id < next_id && n < max; id++) {
		bool listed = false;

		for (size_t k = 0; k < n; k++) {
			listed |= ids[k] == id;
		}
		if (!listed && by_id((uint16_t)id) != NULL) {
			ids[n++] = (uint16_t)id; /* new nodes at the end */
		}
	}
	return n;
}

size_t implab_nodes_list(uint16_t *ids, size_t max)
{
	k_mutex_lock(&lock, K_FOREVER);
	size_t n = list_locked(ids, max);

	k_mutex_unlock(&lock);
	return n;
}

int implab_nodes_move(uint16_t node_id, int dir)
{
	uint16_t ids[NODES];
	int err = -ENOENT;

	if (dir != -1 && dir != 1) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	size_t n = list_locked(ids, ARRAY_SIZE(ids));

	for (size_t i = 0; i < n; i++) {
		if (ids[i] != node_id) {
			continue;
		}
		if ((dir < 0 && i == 0) || (dir > 0 && i + 1 == n)) {
			err = -EINVAL; /* already the first or the last */
			break;
		}
		ids[i] = ids[i + dir];
		ids[i + dir] = node_id;
		err = settings_save_one("implab/nodes/order", ids, n * sizeof(ids[0]));
		if (err == 0) {
			memcpy(order, ids, n * sizeof(ids[0]));
			order_n = n;
		}
		break;
	}
	k_mutex_unlock(&lock);
	return err;
}

/* a-z 0-9 _ - . only, as sensor ids and quantity names in the data files (include/implab/record.h). */
static bool copy_name(const char *s, size_t len, char *out)
{
	if (len == 0 || len > IMPLAB_RECORD_NAME_MAX) {
		return false;
	}
	for (size_t i = 0; i < len; i++) {
		char c = s[i];

		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) {
			return false;
		}
	}
	memcpy(out, s, len);
	out[len] = '\0';
	return true;
}

/* A sensor type: A-Z a-z 0-9 - _, 1 to IMPLAB_NODES_MODEL_MAX characters. */
static bool copy_model(const char *s, size_t len, char *out)
{
	if (len == 0 || len > IMPLAB_NODES_MODEL_MAX) {
		return false;
	}
	for (size_t i = 0; i < len; i++) {
		char c = s[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
			return false;
		}
	}
	memcpy(out, s, len);
	out[len] = '\0';
	return true;
}

int implab_nodes_sensor_model(uint16_t node_id, uint8_t sensor, char *buf, size_t size)
{
	k_mutex_lock(&lock, K_FOREVER);
	struct slot *s = by_id(node_id);

	if (s != NULL) {
		snprintf(buf, size, "%s", sensor < IMPLAB_IMPTALK_MAX_VALUES ? s->models.name[sensor] : "");
	}
	k_mutex_unlock(&lock);
	return s != NULL ? 0 : -ENOENT;
}

int implab_nodes_parse_list(const char *text, size_t len, struct implab_node_quantity *out, size_t max)
{
	return implab_nodes_parse_list_models(text, len, out, max, NULL);
}

int implab_nodes_parse_list_models(const char *text, size_t len, struct implab_node_quantity *out, size_t max,
				   struct implab_node_models *models)
{
	size_t n = 0;
	const char *p = text;
	const char *end = text + len;

	if (text == NULL || len == 0) {
		return -EINVAL;
	}
	if (models != NULL) {
		memset(models, 0, sizeof(*models));
	}
	while (p < end) {
		const char *entry_end = memchr(p, ';', end - p);
		const char *slash1, *slash2;

		entry_end = entry_end != NULL ? entry_end : end;
		slash1 = memchr(p, '/', entry_end - p);
		slash2 = slash1 != NULL ? memchr(slash1 + 1, '/', entry_end - slash1 - 1) : NULL;
		if (n == max || slash2 == NULL || entry_end - slash2 != 2 || slash2[1] < '0' || slash2[1] > '6') {
			return -EINVAL;
		}
		struct implab_node_quantity *q = &out[n];
		/* "sensor:type": the type is optional. */
		const char *colon = memchr(p, ':', slash1 - p);
		const char *sensor_end = colon != NULL ? colon : slash1;
		char model[IMPLAB_NODES_MODEL_MAX + 1] = "";

		if (!copy_name(p, sensor_end - p, q->sensor_name) || !copy_name(slash1 + 1, slash2 - slash1 - 1, q->name) ||
		    (colon != NULL && !copy_model(colon + 1, slash1 - colon - 1, model))) {
			return -EINVAL;
		}
		q->decimals = (uint8_t)(slash2[1] - '0');
		/* Numbers: the place of the sensor name, and of the quantity within its sensor. */
		uint8_t sensor = 0, quantity = 0, sensors = 0;
		bool found = false;

		for (size_t i = 0; i < n && !found; i++) {
			if (strcmp(out[i].sensor_name, q->sensor_name) == 0) {
				sensor = out[i].sensor;
				found = true;
			}
		}
		for (size_t i = 0; i < n; i++) {
			sensors = MAX(sensors, (uint8_t)(out[i].sensor + 1));
			if (found && out[i].sensor == sensor) {
				quantity++;
			}
		}
		q->sensor = found ? sensor : sensors;
		q->quantity = quantity;
		if (models != NULL && model[0] != '\0' && models->name[q->sensor][0] == '\0') {
			strcpy(models->name[q->sensor], model); /* the first type given for the sensor */
		}
		n++;
		if (entry_end == end) {
			break;
		}
		p = entry_end + 1;
		if (p == end) {
			return -EINVAL; /* ";" at the end */
		}
	}
	return (int)n;
}

size_t implab_nodes_records(const struct implab_node *node, const struct implab_imptalk_readings *r,
			    const struct implab_datetime *time, bool uncertain, struct implab_record *out,
			    size_t max)
{
	size_t n = 0;

	for (uint8_t i = 0; i < r->count && n < max; i++) {
		const struct implab_imptalk_value *v = &r->values[i];

		for (uint8_t q = 0; q < node->count; q++) {
			const struct implab_node_quantity *nq = &node->quantities[q];

			if (nq->sensor == v->sensor && nq->quantity == v->quantity) {
				out[n] = (struct implab_record){
					.time = *time,
					.time_uncertain = uncertain,
					.node = node->id,
					.value = v->value,
					.decimals = nq->decimals,
				};
				strcpy(out[n].sensor, nq->sensor_name);
				strcpy(out[n].quantity, nq->name);
				n++;
				break;
			}
		}
	}
	return n;
}

bool implab_nodes_history_peek(struct implab_node_history *h)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool any = history_written != history_total;

	if (any) {
		*h = history[history_written % HISTORY];
	}
	k_mutex_unlock(&lock);
	return any;
}

void implab_nodes_history_commit(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	if (history_written != history_total) {
		history_written++;
	}
	k_mutex_unlock(&lock);
}

uint32_t implab_nodes_history_lost(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	uint32_t n = history_lost;

	k_mutex_unlock(&lock);
	return n;
}

void implab_nodes_history_known(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < NODES; i++) {
		if (slots[i].used) {
			history_add(&slots[i], IMPLAB_NODE_KNOWN);
		}
	}
	k_mutex_unlock(&lock);
}

int implab_nodes_history_format(const struct implab_node_history *h, char *buf, size_t size)
{
	static const char *const names[] = {"joined", "renamed", "forgotten", "known"};
	char time[IMPLAB_DATETIME_TEXT_MAX + 1];
	const uint8_t *u = h->uuid;
	int n;

	if (h->event > IMPLAB_NODE_KNOWN || implab_datetime_format(&h->time, time, sizeof(time)) < 0) {
		return -EINVAL;
	}
	n = snprintf(buf, size,
		     "%s,%s,%s,%u,%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x,%s,%s,", time,
		     h->uncertain ? "U" : "", names[h->event], h->id, u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
		     u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15], h->type, h->name);
	for (uint8_t i = 0; i < h->count && n > 0 && (size_t)n < size; i++) {
		const struct implab_node_quantity *q = &h->quantities[i];
		/* The type at the first quantity of its sensor, as the node sent it. */
		bool first = q->quantity == 0 && q->sensor < IMPLAB_IMPTALK_MAX_VALUES &&
			     h->models.name[q->sensor][0] != '\0';

		n += snprintf(&buf[n], size - n, "%s%s%s%s/%s/%u", i > 0 ? ";" : "", q->sensor_name, first ? ":" : "",
			      first ? h->models.name[q->sensor] : "", q->name, q->decimals);
	}
	if (n < 0 || (size_t)n + 9 + IMPLAB_LINE_END_LEN + 1 > size) {
		return -ENOSPC;
	}
	n += snprintf(&buf[n], size - n, ",%08x" IMPLAB_LINE_END, crc32_ieee((const uint8_t *)buf, n));
	return n;
}
