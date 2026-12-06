/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The node's own state (see include/implab/node_state.h). Keys: "implab/node/format" (uint8_t),
 * "implab/node/uuid" (16 B),
 * "implab/node/join" (struct joined; a shorter one from before the list CRC counts as not joined),
 * "implab/node/cmd" (uint32_t, the last command counter taken), "implab/node/interval" (uint16_t seconds), "implab/node/counter" (uint32_t: counters below it may be used).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/crc.h>

#include <implab/node_state.h>

LOG_MODULE_REGISTER(implab_node_state, LOG_LEVEL_INF);

struct joined {
	uint16_t node_id;
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN];
	uint32_t list_crc; /* CRC-32 (IEEE) of the list of quantities sent at joining */
};

static uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN];
static bool have_uuid;
static struct joined join;
static bool is_joined;
static uint32_t next;        /* next counter to give */
static uint32_t reserved;    /* counters below this value are reserved in flash */
static uint32_t last_command; /* counter of the last command taken */
static uint16_t interval;     /* set by the nexus, 0 = not set */
static uint8_t format;        /* the stored layout version, 0 = none yet */
static K_MUTEX_DEFINE(lock);

static int on_load(const char *key, size_t len, settings_read_cb read, void *arg)
{
	if (strcmp(key, "format") == 0) {
		if (len != sizeof(format) || read(arg, &format, len) != (ssize_t)len) {
			format = 0;
		}
		return 0;
	}
	if (strcmp(key, "uuid") == 0) {
		have_uuid = len == sizeof(uuid) && read(arg, uuid, len) == (ssize_t)len;
		return 0;
	}
	if (strcmp(key, "join") == 0) {
		is_joined = len == sizeof(join) && read(arg, &join, len) == (ssize_t)len && join.node_id != 0;
		return 0;
	}
	if (strcmp(key, "cmd") == 0) {
		if (len != sizeof(last_command) || read(arg, &last_command, len) != (ssize_t)len) {
			last_command = 0;
		}
		return 0;
	}
	if (strcmp(key, "interval") == 0) {
		if (len != sizeof(interval) || read(arg, &interval, len) != (ssize_t)len) {
			interval = 0;
		}
		return 0;
	}
	if (strcmp(key, "counter") == 0) {
		if (len == sizeof(reserved) && read(arg, &reserved, len) == (ssize_t)len) {
			next = reserved; /* after a restart: after everything that may have been used */
		}
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(implab_node_state, "implab/node", NULL, on_load, NULL, NULL);

static int reserve(uint32_t up_to)
{
	reserved = up_to;
	return settings_save_one("implab/node/counter", &reserved, sizeof(reserved));
}

int implab_node_state_init(void)
{
	int err = settings_subsys_init();

	format = 0;
	if (err == 0) {
		err = settings_load_subtree("implab/node");
	}
	if (err != 0) {
		LOG_ERR("settings not available (%d)", err);
		return err;
	}
	k_mutex_lock(&lock, K_FOREVER);
	if (format == 0) {
		/* A new node, or settings from before the version: they have this layout. */
		uint8_t value = IMPLAB_NODE_STATE_FORMAT;

		if (settings_save_one("implab/node/format", &value, sizeof(value)) == 0) {
			format = value;
		}
	} else if (format > IMPLAB_NODE_STATE_FORMAT) {
		LOG_WRN("settings of a newer firmware (format %u, this one %u)", format, IMPLAB_NODE_STATE_FORMAT);
	}
	/* An older format would be brought to this one here (none yet: this is the first). */
	if (!have_uuid) {
		/* UUID version 4 (random), RFC 9562. */
		sys_csrand_get(uuid, sizeof(uuid));
		uuid[6] = (uuid[6] & 0x0f) | 0x40;
		uuid[8] = (uuid[8] & 0x3f) | 0x80;
		err = settings_save_one("implab/node/uuid", uuid, sizeof(uuid));
		have_uuid = err == 0;
		LOG_INF("new node_uuid");
	}
	if (next == 0) {
		next = 1;
	}
	k_mutex_unlock(&lock);
	return err;
}

bool implab_node_state_format_newer(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool newer = format > IMPLAB_NODE_STATE_FORMAT;

	k_mutex_unlock(&lock);
	return newer;
}

void implab_node_state_uuid(uint8_t *out)
{
	k_mutex_lock(&lock, K_FOREVER);
	memcpy(out, uuid, sizeof(uuid));
	k_mutex_unlock(&lock);
}

bool implab_node_state_joined(uint16_t *node_id, uint8_t *key)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool j = is_joined;

	if (j && node_id != NULL) {
		*node_id = join.node_id;
	}
	if (j && key != NULL) {
		memcpy(key, join.key, sizeof(join.key));
	}
	k_mutex_unlock(&lock);
	return j;
}

int implab_node_state_join(uint16_t node_id, const uint8_t *key, const char *list, size_t list_len)
{
	int err;

	if (node_id == 0 || key == NULL || list == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	join.node_id = node_id;
	memcpy(join.key, key, sizeof(join.key));
	join.list_crc = crc32_ieee((const uint8_t *)list, list_len);
	err = settings_save_one("implab/node/join", &join, sizeof(join));
	is_joined = err == 0;
	next = 1;
	if (err == 0) {
		err = reserve(1);
	}
	/* A new key: the nexus's commands count from 1 again. */
	last_command = 0;
	settings_delete("implab/node/cmd");
	k_mutex_unlock(&lock);
	return err;
}

bool implab_node_state_list_changed(const char *list, size_t list_len)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool changed = is_joined && join.list_crc != crc32_ieee((const uint8_t *)list, list_len);

	k_mutex_unlock(&lock);
	return changed;
}

uint32_t implab_node_state_next_counter(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	if (next >= reserved) {
		/* Write ahead before using it, so a restart never gives a counter again. */
		if (reserve(next + IMPLAB_NODE_STATE_COUNTER_STEP) != 0) {
			LOG_ERR("counter not saved");
		}
	}
	uint32_t c = next++;

	k_mutex_unlock(&lock);
	return c;
}

int implab_node_state_command(uint32_t counter)
{
	int ret;

	k_mutex_lock(&lock, K_FOREVER);
	if (counter > last_command) {
		last_command = counter;
		ret = settings_save_one("implab/node/cmd", &last_command, sizeof(last_command));
		if (ret != 0) {
			LOG_ERR("command counter not saved (%d)", ret);
		}
		ret = 0; /* taken also when not saved: refusing it would not make flash work */
	} else {
		ret = counter == last_command ? -EALREADY : -ESTALE;
	}
	k_mutex_unlock(&lock);
	return ret;
}

uint16_t implab_node_state_interval(uint16_t fallback)
{
	k_mutex_lock(&lock, K_FOREVER);
	uint16_t s = interval != 0 ? interval : fallback;

	k_mutex_unlock(&lock);
	return s;
}

int implab_node_state_set_interval(uint16_t seconds)
{
	k_mutex_lock(&lock, K_FOREVER);
	interval = seconds;
	int err = settings_save_one("implab/node/interval", &interval, sizeof(interval));

	k_mutex_unlock(&lock);
	return err;
}

int implab_node_state_forget(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	int err = settings_delete("implab/node/join");

	settings_delete("implab/node/counter");
	settings_delete("implab/node/cmd");
	memset(&join, 0, sizeof(join));
	last_command = 0;
	is_joined = false;
	next = 1;
	reserved = 0;
	k_mutex_unlock(&lock);
	return err;
}
