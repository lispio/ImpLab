/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The security log in flash (include/implab/seclog.h). Keys: "implab/seclog/format" (uint8_t) and
 * "implab/seclog/<slot>" (struct implab_seclog_entry), slot = seq % CONFIG_IMPLAB_SECLOG_ENTRIES. The
 * next sequence number is the highest one found + 1, so no counter of its own is written.
 *
 * Loaded with all the settings (implab_config_init(): settings_load(), then the commit below), in the same pass
 * as the rest: ZMS walks all the keys for any load, so a load of its own cost a second walk (about 3 s at start).
 * Entries made before (the event "boot") wait in RAM and are written at the commit; without implab_config_init()
 * (some tests) the log loads itself at a reading or when the waiting room is full.
 *
 * A smaller ring than before (CONFIG_IMPLAB_SECLOG_ENTRIES changed): the entries of the slots past the ring are
 * deleted after the load (their numbers still count, so no number is given again).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <implab/errors.h>
#include <implab/seclog.h>

LOG_MODULE_REGISTER(implab_seclog, LOG_LEVEL_INF);

#define ENTRIES CONFIG_IMPLAB_SECLOG_ENTRIES

/* @p len bytes read into @p e: an entry of this format. @return false if not one. */
static bool entry_ok(const struct implab_seclog_entry *e, size_t len)
{
	return len == sizeof(*e) && e->seq != 0;
}
#define WAITING 4    /* entries before the load */
#define SLOT_MAX 1024 /* the largest ring (Kconfig range) */

static K_MUTEX_DEFINE(lock);
static bool loaded;
static uint32_t next_seq = 1;
static uint8_t format; /* the stored layout version, 0 = none yet */
static int stale_last = -1; /* the highest slot past the ring found (a smaller ring now), -1 = none */
static struct implab_event_rec waiting[WAITING];
static size_t waiting_n;

/* The number of a key "<slot>" (also past the ring), or -1. */
static int slot_of(const char *key)
{
	int slot = 0;

	if (key == NULL || *key == '\0') {
		return -1;
	}
	for (; *key != '\0'; key++) {
		if (*key < '0' || *key > '9' || slot >= SLOT_MAX) {
			return -1;
		}
		slot = slot * 10 + (*key - '0');
	}
	return slot < SLOT_MAX ? slot : -1;
}

/* Every stored entry; only its number is kept in RAM (the highest gives the next one). */
static int on_load(const char *key, size_t len, settings_read_cb read, void *arg)
{
	const char *next;

	if (settings_name_steq(key, "format", &next) && next == NULL) {
		uint8_t value;

		if (len == sizeof(value) && read(arg, &value, len) == (ssize_t)len && value != 0) {
			format = value;
		}
		return 0;
	}
	int slot = slot_of(key);
	struct implab_seclog_entry e;

	if (slot < 0 || len != sizeof(e) || read(arg, &e, len) != (ssize_t)len || !entry_ok(&e, len)) {
		return 0;
	}
	/* Every stored number counts (also of a slot past a smaller ring): none is given again. */
	if (e.seq >= next_seq) {
		next_seq = e.seq + 1;
	}
	if (slot >= ENTRIES && slot > stale_last) {
		stale_last = slot;
	}
	return 0;
}

static int write_entry(const struct implab_event_rec *ev);

/* After a load of the settings: the waiting entries are written, the slots past the ring deleted. */
static int on_commit(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	if (!loaded) {
		loaded = true;
		if (format < IMPLAB_SECLOG_FORMAT) {
			/* New: entries of this format from now on. */
			uint8_t value = IMPLAB_SECLOG_FORMAT;

			if (settings_save_one("implab/seclog/format", &value, sizeof(value)) == 0) {
				format = value;
			}
		} else if (format > IMPLAB_SECLOG_FORMAT) {
			LOG_WRN("security log of a newer format (%u): kept, not written by this firmware", format);
		}
		for (size_t i = 0; i < waiting_n; i++) {
			(void)write_entry(&waiting[i]);
		}
		waiting_n = 0;
	}
	if (stale_last >= ENTRIES && format <= IMPLAB_SECLOG_FORMAT) {
		char key[32]; /* "implab/seclog/" and a number */

		for (int slot = ENTRIES; slot <= stale_last; slot++) {
			snprintf(key, sizeof(key), "implab/seclog/%d", slot);
			(void)settings_delete(key);
		}
		LOG_INF("security log: %d entries kept, the older ones past the ring deleted", ENTRIES);
		stale_last = -1;
	}
	k_mutex_unlock(&lock);
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(implab_seclog, "implab/seclog", NULL, on_load, on_commit, NULL);

/* Lock held. Only when the settings were not loaded by implab_config_init() (on_commit() then, also from here). */
static int load(void)
{
	if (loaded) {
		return 0;
	}
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("implab/seclog"); /* its commit: on_commit() */
	}
	if (err != 0) {
		LOG_ERR("security log not available (%d)", err);
		return err;
	}
	return loaded ? 0 : -EIO;
}

/* Lock held, loaded. */
static int write_entry(const struct implab_event_rec *ev)
{
	char key[32]; /* "implab/seclog/" and a number */
	struct implab_seclog_entry e = {.seq = next_seq, .ev = *ev};

	if (format > IMPLAB_SECLOG_FORMAT) {
		return -ENOTSUP;
	}
	snprintf(key, sizeof(key), "implab/seclog/%u", (unsigned int)(e.seq % ENTRIES));
	int err = settings_save_one(key, &e, sizeof(e));

	if (err == 0) {
		next_seq++;
	} else {
		/* Not with the event's own words: they are already in the log, and this must not loop. */
		LOG_ERR("security log entry %u not saved (%d)", (unsigned int)e.seq, err);
	}
	return err;
}

int implab_seclog_add(const struct implab_event_rec *ev)
{
	int err;

	if (ev == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	if (!loaded && waiting_n < WAITING) {
		waiting[waiting_n++] = *ev; /* written when the settings are loaded */
		k_mutex_unlock(&lock);
		return 0;
	}
	err = load();
	if (err == 0) {
		err = write_entry(ev);
	}
	k_mutex_unlock(&lock);
	return err;
}

uint32_t implab_seclog_next_seq(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	(void)load();
	uint32_t n = next_seq;

	k_mutex_unlock(&lock);
	return n;
}

int implab_seclog_get(uint32_t seq, struct implab_seclog_entry *e)
{
	char key[32]; /* "implab/seclog/" and a number */
	int err;

	if (e == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	err = load();
	if (err == 0 && (seq == 0 || seq >= next_seq || next_seq - seq > ENTRIES)) {
		err = -ENOENT; /* not written yet, or overwritten by a newer one */
	}
	if (err == 0) {
		snprintf(key, sizeof(key), "implab/seclog/%u", (unsigned int)(seq % ENTRIES));
		/*
		 * One key by its hash (settings_load_one()), not a walk through all the settings: that took long
		 * enough on the board to block the screen thread.
		 */
		ssize_t n = settings_load_one(key, e, sizeof(*e));

		if (n <= 0 || !entry_ok(e, (size_t)n) || e->seq != seq) {
			err = -ENOENT;
		}
	}
	k_mutex_unlock(&lock);
	return err;
}

bool implab_seclog_format_newer(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	(void)load();
	bool newer = format > IMPLAB_SECLOG_FORMAT;

	k_mutex_unlock(&lock);
	return newer;
}
