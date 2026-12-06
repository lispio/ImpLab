/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SD card thread (see include/implab/storage.h): the only code that uses the card.
 *
 * Hot swap: the display module has no card-detect pin, so presence is checked by polling: a sector read
 * while the card is in use; while there is none, a short probe (CMD0 + CMD8, tens of ms). The full
 * initialisation follows only after two successful probes in a row, so a card is never started while it
 * is being pushed in: such a start (bouncing contacts) left a card in a state where it reported a wrong
 * size (7791 MB instead of 30 GB) until it was removed; a board reset did not help, the card stays
 * powered. Without the probe the SD stack took about 2 s for every check without a card (it assumed an
 * old card and waited for it). A card without FAT is reported and never formatted
 * (CONFIG_FS_FATFS_MOUNT_MKFS=n in the application). A card that is there but cannot be written (opening or
 * a write fails, the sector read still works) is reported once and left alone until it is taken out.
 *
 * Measurements wait in the RAM queue and are written in one batch every
 * CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S, followed by a sync, so the bus is used briefly and rarely.
 *
 * Shared SPI bus: the bus lock (e.g. pausing the display) is taken only while a card is initialised.
 * Until it receives CMD0 with its CS low, a card is in SD bus mode and ignores CS: it takes any traffic
 * on the bus (e.g. display data) as SD commands and may answer on the data line, so initialisation
 * failed while the display was drawing (CMD0, stage 1). Once in SPI mode the card listens only while its
 * CS is low, so reads and writes run alongside the display (CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL brings
 * back the lock for every card use).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ff.h>
#include <zephyr/drivers/sdhc.h>
#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sd/sd_spec.h>
#include <zephyr/storage/disk_access.h>

#include <implab/config.h>
#if defined(CONFIG_IMPLAB_NODES)
#include <implab/nodes.h>
#endif
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/storage.h>

#include "queue.h"
#include "work_buf.h"
#if defined(CONFIG_IMPLAB_EVENTS)
#include "journal.h"
#endif

LOG_MODULE_REGISTER(implab_card, LOG_LEVEL_INF);

#define DISK  CONFIG_IMPLAB_STORAGE_DISK
#define MOUNT "/" CONFIG_IMPLAB_STORAGE_DISK ":"

#define PROBE_TIMEOUT_MS 20 /* a card answers within microseconds */
#define FREE_EVERY_S     300 /* free space on the card is checked this often (and after mounting) */
#define PROBES_TO_START  2  /* successful probes in a row before a card is started */

#if DT_HAS_COMPAT_STATUS_OKAY(zephyr_sdhc_spi_slot)
static const struct device *const sdhc = DEVICE_DT_GET(DT_COMPAT_GET_ANY_STATUS_OKAY(zephyr_sdhc_spi_slot));
#endif

static FATFS fat_fs;
static struct fs_mount_t mp = {
	.type = FS_FATFS,
	.fs_data = &fat_fs,
	.mnt_point = MOUNT,
};

static implab_storage_bus_fn bus_lock;
static implab_storage_bus_fn bus_unlock;
static enum implab_card_state state = IMPLAB_CARD_ABSENT;
static uint32_t card_mb;
static uint32_t free_kb;
static uint32_t reported_lost;
static enum implab_storage_level reported_level = IMPLAB_STORAGE_OK;
/* The presence check reads one sector into the work buffer of lib/storage (work_buf.h). */
BUILD_ASSERT(512 <= STORAGE_WORK_BUF_SIZE);
static uint8_t *const sector = (uint8_t *)storage_work_buf;

static struct k_spinlock status_lock;
static struct implab_storage_status status = {.card = IMPLAB_CARD_ABSENT, .next_seq = 1};

K_THREAD_STACK_DEFINE(card_stack, CONFIG_IMPLAB_STORAGE_THREAD_STACK);

/* Work waiting for the card thread: a reading request (implab_storage_read_start()) or a job. */
struct job {
	implab_storage_job_fn run;
	void *arg;
	int result;
	struct k_sem done;
};
struct request {
	struct implab_storage_read *read;
	struct job *job;
};
K_MSGQ_DEFINE(read_queue, sizeof(struct request), 4, 4);
static struct k_thread card_thread;

static void lock_bus(void)
{
	if (bus_lock != NULL) {
		bus_lock();
	}
}

static void unlock_bus(void)
{
	if (bus_unlock != NULL) {
		bus_unlock();
	}
}

/* Duration of card operations (CONFIG_IMPLAB_STORAGE_TIMING), to find what stops the screen. */
static int64_t timing_start(void)
{
	return k_uptime_get();
}

static void timing_end(int64_t start, const char *what)
{
	if (IS_ENABLED(CONFIG_IMPLAB_STORAGE_TIMING)) {
		LOG_INF("%s: %d ms", what, (int)(k_uptime_get() - start));
	}
}

/* Initialise a card under the bus lock (see above). */
static void try_insert(void);

/*
 * Is there a card that answers like an SD card (v2 or later, 3.3 V)? Power-up clocks, CMD0, CMD8 over
 * the SD host controller, then powered down again for the full start. Boards without an SD card on SPI:
 * always true (the full start decides).
 */
static bool probe(void)
{
#if DT_HAS_COMPAT_STATUS_OKAY(zephyr_sdhc_spi_slot)
	struct sdhc_io io = {
		.clock = SDMMC_CLOCK_400KHZ,
		.bus_mode = SDHC_BUSMODE_PUSHPULL,
		.power_mode = SDHC_POWER_OFF,
		.bus_width = SDHC_BUS_WIDTH1BIT,
		.timing = SDHC_TIMING_LEGACY,
		.signal_voltage = SD_VOL_3_3_V,
	};
	struct sdhc_command cmd = {
		.opcode = SD_GO_IDLE_STATE,
		.response_type = SD_SPI_RSP_TYPE_R1,
		.timeout_ms = PROBE_TIMEOUT_MS,
	};
	bool answered = false;

	if (!device_is_ready(sdhc) || sdhc_set_io(sdhc, &io) != 0) {
		return false;
	}
	io.power_mode = SDHC_POWER_ON; /* sends the power-up clocks */
	if (sdhc_set_io(sdhc, &io) == 0 && sdhc_request(sdhc, &cmd, NULL) == 0 &&
	    (cmd.response[0] & 0xFF) == SD_SPI_R1IDLE_STATE) {
		cmd = (struct sdhc_command){
			.opcode = SD_SEND_IF_COND,
			.arg = SD_IF_COND_VHS_3V3 | SD_IF_COND_CHECK,
			.response_type = SD_SPI_RSP_TYPE_R7,
			.timeout_ms = PROBE_TIMEOUT_MS,
		};
		answered = sdhc_request(sdhc, &cmd, NULL) == 0 && (cmd.response[1] & 0xFF) == SD_IF_COND_CHECK;
	}
	io.power_mode = SDHC_POWER_OFF;
	(void)sdhc_set_io(sdhc, &io);
	return answered;
#else
	return true;
#endif
}

static bool probe_locked(void)
{
	int64_t t = timing_start();

	lock_bus();
	bool answered = probe();

	unlock_bus();
	timing_end(t, answered ? "probe: card answers" : "probe: no card");
	return answered;
}

static void try_insert_locked(void)
{
	int64_t t = timing_start();

	lock_bus();
	try_insert();
	unlock_bus();
	timing_end(t, state == IMPLAB_CARD_ABSENT ? "check for a card" : "card start");
}

static void publish(void)
{
	struct implab_storage_status s = {
		.card = state,
		.card_mb = card_mb,
		.free_kb = free_kb,
		.next_seq = implab_storage_next_seq(),
		.queued_values = queue_count(),
		.lost_values = queue_lost(),
	};

	if (state == IMPLAB_CARD_OK) {
		implab_storage_usage(&s.usage);
		if (s.usage.level > reported_level) {
			unsigned int pct = (unsigned int)(s.usage.used_bytes * 100 / MAX(s.usage.limit_bytes, 1));

			bool critical = s.usage.level == IMPLAB_STORAGE_CRITICAL;

			implab_event_code(critical ? IMPLAB_EVENT_DATA_CRITICAL : IMPLAB_EVENT_DATA_WARNING,
					  critical ? IMPLAB_ERROR_DATA_90 : IMPLAB_ERROR_DATA_80, "used_pct=%u", pct);
		}
		reported_level = s.usage.level;
	}
	K_SPINLOCK(&status_lock) {
		status = s;
	}
}

/* Free space from the file system (FAT32 keeps it in its FSInfo sector, so this is quick). */
static void update_free(void)
{
	struct fs_statvfs st;
	int64_t t = timing_start();

	if (fs_statvfs(MOUNT, &st) == 0) {
		free_kb = (uint32_t)(((uint64_t)st.f_frsize * st.f_bfree) >> 10);
	}
	timing_end(t, "free space");
}

static void release_card(void)
{
	bool force = true;

	(void)disk_access_ioctl(DISK, DISK_IOCTL_CTRL_DEINIT, &force);
}

/*
 * The card is there but cannot be written (e.g. worn out and read-only): reported once, and not used again
 * until it is taken out (no start, fail, start again loop). The readings wait in RAM as without a card.
 */
static void failed(int err)
{
	LOG_ERR("card %u MB: cannot be written (%d), take it out", card_mb, err);
	implab_event_code(IMPLAB_EVENT_CARD_FAILED, IMPLAB_ERROR_CARD_FAILED, "size_mb=%u", card_mb);
	state = IMPLAB_CARD_ERROR;
}

/* No card in use: try to start one. */
static void try_insert(void)
{
	uint32_t sectors = 0;
	uint32_t sector_size = 0;
	int ret = disk_access_ioctl(DISK, DISK_IOCTL_CTRL_INIT, NULL);

	if (ret == 0) {
		ret = disk_access_ioctl(DISK, DISK_IOCTL_GET_SECTOR_COUNT, &sectors);
	}
	if (ret == 0) {
		ret = disk_access_ioctl(DISK, DISK_IOCTL_GET_SECTOR_SIZE, &sector_size);
	}
	if (ret != 0) {
		release_card(); /* still no card */
		return;
	}
	card_mb = (uint32_t)(((uint64_t)sectors * sector_size) >> 20);

	ret = fs_mount(&mp);
	if (ret != 0) {
		LOG_WRN("card %u MB: no FAT file system (%d), not formatted", card_mb, ret);
		implab_event_code(IMPLAB_EVENT_CARD_UNREADABLE, IMPLAB_ERROR_CARD_UNREADABLE, "size_mb=%u", card_mb);
		state = IMPLAB_CARD_NO_FAT;
		return;
	}
	ret = implab_storage_open(MOUNT);
	if (ret == -ENOTSUP) {
		/* Its data stays as it is: the event waits in RAM for a card this firmware may write. */
		implab_event_code(IMPLAB_EVENT_CARD_NEWER, IMPLAB_ERROR_CARD_NEWER, "size_mb=%u", card_mb);
		(void)fs_unmount(&mp);
		state = IMPLAB_CARD_NEWER;
		return;
	}
	if (ret != 0) {
		(void)fs_unmount(&mp);
		failed(ret);
		return;
	}
	state = IMPLAB_CARD_OK;
	update_free();
	LOG_INF("card %u MB in use, %u MB free", card_mb, free_kb >> 10);
	implab_event(IMPLAB_EVENT_CARD_INSERTED, "size_mb=%u", card_mb);
}

static void removed(void)
{
	if (state == IMPLAB_CARD_OK) {
		(void)implab_storage_close();
	}
	if (state == IMPLAB_CARD_OK) {
		(void)fs_unmount(&mp);
	}
	release_card();
	state = IMPLAB_CARD_ABSENT;
	card_mb = 0;
	free_kb = 0;
	reported_level = IMPLAB_STORAGE_OK;
	implab_event(IMPLAB_EVENT_CARD_REMOVED, NULL);
}

/* The card is considered removed when a sector can no longer be read. */
static bool still_present(void)
{
	return disk_access_read(DISK, sector, 0, 1) == 0;
}

/*
 * The name at the time of writing: the nexus's from the settings (lib/config), a node's from the known
 * nodes (lib/nodes); "node-<id>" for a node that was forgotten meanwhile.
 */
static void node_name(uint16_t node, char *name, size_t len)
{
	if (node == 0) {
#if defined(CONFIG_IMPLAB_CONFIG)
		implab_config_name(name, len);
#else
		snprintf(name, len, "Imp Nexus");
#endif
		return;
	}
#if defined(CONFIG_IMPLAB_NODES)
	static struct implab_node n; /* static: off the card thread stack */

	if (implab_nodes_get(node, &n) == 0) {
		snprintf(name, len, "%s", n.name);
		return;
	}
#endif
	snprintf(name, len, "node-%u", node);
}

/* Write all queued measurements. @return false if the card failed. */
static bool write_queue(void)
{
	/* Static: off the card thread stack (only this thread writes). */
	static struct implab_record values[IMPLAB_STORAGE_MAX_VALUES];
	uint32_t id;
	size_t n;

	while ((n = queue_peek(values, ARRAY_SIZE(values), &id)) > 0) {
		for (size_t i = 0; i < n; i++) {
			node_name(values[i].node, values[i].node_name, sizeof(values[i].node_name));
		}
		int64_t ret = implab_storage_append(values, n);

		if (ret == -EINVAL) {
			LOG_ERR("invalid measurement dropped (%s/%s)", values[0].sensor, values[0].quantity);
		} else if (ret < 0) {
			LOG_WRN("writing failed (%d)", (int)ret);
			return false;
		}
		queue_pop(id);
	}
	if (queue_lost() != reported_lost) {
		implab_event_code(IMPLAB_EVENT_VALUES_LOST, IMPLAB_ERROR_VALUES_LOST, "count=%u", queue_lost() - reported_lost);
		reported_lost = queue_lost();
	}
	if (implab_storage_tick() != 0) {
		return false;
	}
#if defined(CONFIG_IMPLAB_EVENTS)
	if (journal_write(MOUNT) != 0) {
		return false;
	}
#endif
	return true;
}

/* Serve one reading request (the card thread). */
static void serve_read(struct implab_storage_read *req)
{
	if (state != IMPLAB_CARD_OK) {
		req->result = -ENODEV;
	} else {
		if (IS_ENABLED(CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL)) {
			lock_bus();
		}
		implab_storage_read_run(req, MOUNT);
		if (IS_ENABLED(CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL)) {
			unlock_bus();
		}
	}
	atomic_clear(&req->busy);
}

/* Run one job (the card thread); its caller waits for it. */
static void serve_job(struct job *job)
{
	if (state != IMPLAB_CARD_OK) {
		job->result = -ENODEV;
	} else {
		if (IS_ENABLED(CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL)) {
			lock_bus();
		}
		job->result = job->run(MOUNT, job->arg);
		if (IS_ENABLED(CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL)) {
			unlock_bus();
		}
	}
	k_sem_give(&job->done);
}

/* Wait until @p until_ms, serving reading requests and jobs meanwhile. */
static void wait_serving(int64_t until_ms)
{
	struct request r;

	for (;;) {
		int64_t left = until_ms - k_uptime_get();

		if (left <= 0 || k_msgq_get(&read_queue, &r, K_MSEC(left)) != 0) {
			return;
		}
		if (r.read != NULL) {
			serve_read(r.read);
		} else {
			serve_job(r.job);
		}
	}
}

int implab_storage_read_start(struct implab_storage_read *req)
{
	if (req == NULL || req->path == NULL || req->line == NULL || !atomic_cas(&req->busy, 0, 1)) {
		return -EBUSY;
	}
	atomic_clear(&req->cancel);

	struct request r = {.read = req};

	if (k_msgq_put(&read_queue, &r, K_NO_WAIT) != 0) {
		atomic_clear(&req->busy);
		return -EBUSY;
	}
	return 0;
}

int implab_storage_job(implab_storage_job_fn run, void *arg)
{
	/* On the caller's stack: the caller waits until the card thread is done with it. */
	struct job job = {.run = run, .arg = arg};
	struct request r = {.job = &job};

	if (run == NULL) {
		return -EINVAL;
	}
	k_sem_init(&job.done, 0, 1);
	k_msgq_put(&read_queue, &r, K_FOREVER);
	k_sem_take(&job.done, K_FOREVER);
	return job.result;
}

bool implab_storage_read_done(const struct implab_storage_read *req)
{
	return atomic_get(&req->busy) == 0;
}

void implab_storage_read_cancel(struct implab_storage_read *req)
{
	if (atomic_get(&req->busy) != 0) {
		atomic_set(&req->cancel, 1);
	}
}

static void card_main(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	int answers = 0; /* successful probes in a row */
	int64_t next = k_uptime_get();

	for (uint32_t s = 1;; s++) {
		/* A second between the card's chores; reading requests are served meanwhile. */
		next += 1000;
		wait_serving(next);

		bool poll = s % CONFIG_IMPLAB_STORAGE_POLL_S == 0;
		bool write = s % CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S == 0;

		if (!poll && !(write && state == IMPLAB_CARD_OK)) {
			continue;
		}
		if (poll && state == IMPLAB_CARD_ABSENT) {
			answers = probe_locked() ? answers + 1 : 0;
			if (answers >= PROBES_TO_START) {
				answers = 0;
				try_insert_locked();
			}
			publish();
			continue;
		}

		bool lock_all = IS_ENABLED(CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL);
		int64_t t = timing_start();

		if (lock_all) {
			lock_bus();
		}
		if (state == IMPLAB_CARD_OK && write) {
			if (!write_queue()) {
				if (still_present()) {
					(void)implab_storage_close();
					(void)fs_unmount(&mp);
					failed(-EIO);
				} else {
					removed();
				}
			} else if (s % FREE_EVERY_S == 0) {
				update_free();
			}
			timing_end(t, "write and sync");
		} else if (poll && !still_present()) {
			removed();
			timing_end(t, "card removed");
		} else if (poll) {
			timing_end(t, "presence check");
		}
		if (lock_all) {
			unlock_bus();
		}
		publish();
	}
}

int implab_storage_start(implab_storage_bus_fn lock, implab_storage_bus_fn unlock)
{
	bus_lock = lock;
	bus_unlock = unlock;
	queue_reset();

	/* At start a card is already in place: one probe is enough. */
	if (probe_locked()) {
		try_insert_locked();
	}
	if (state != IMPLAB_CARD_OK) {
		LOG_INF("no card at start");
	}
	publish();

	k_thread_create(&card_thread, card_stack, K_THREAD_STACK_SIZEOF(card_stack), card_main, NULL, NULL,
			NULL, CONFIG_IMPLAB_STORAGE_THREAD_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&card_thread, "implab_card");
	return 0;
}

int implab_storage_submit(const struct implab_record *values, size_t n)
{
	if (values == NULL || n == 0 || n > IMPLAB_STORAGE_MAX_VALUES) {
		return -EINVAL;
	}
	int ret = queue_put(values, n);

	if (ret == 0) {
		K_SPINLOCK(&status_lock) {
			status.queued_values = queue_count();
			status.lost_values = queue_lost();
		}
	}
	return ret;
}

void implab_storage_status(struct implab_storage_status *out)
{
	K_SPINLOCK(&status_lock) {
		*out = status;
	}
}
