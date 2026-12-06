/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Device state as readings of the sensor "sys" (see include/implab/sysmon.h).
 */

#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <implab/clock.h>
#include <implab/storage.h>
#include <implab/sysmon.h>
#include <implab/value.h>

#if defined(CONFIG_SYS_HEAP_RUNTIME_STATS) && K_HEAP_MEM_POOL_SIZE > 0
#include <zephyr/sys/sys_heap.h>
/* The kernel heap: the Wi-Fi and Bluetooth drivers allocate from it (kernel/mempool.c). */
extern struct k_heap _system_heap;
#define HAS_KHEAP_STATS 1
#endif

#if defined(CONFIG_COMMON_LIBC_MALLOC) && defined(CONFIG_SYS_HEAP_RUNTIME_STATS)
#include <zephyr/sys/sys_heap.h>
/* Zephyr's malloc heap statistics (lib/libc/common/include/sys_malloc.h, not a public header). */
int malloc_runtime_stats_get(struct sys_memory_stats *stats);
#define HAS_HEAP_STATS 1
#endif

#if defined(CONFIG_LV_Z_MEM_POOL_SYS_HEAP) && defined(CONFIG_SYS_HEAP_RUNTIME_STATS)
#include <lvgl_mem.h>
/* LVGL's own pool (CONFIG_LV_Z_MEM_POOL_SIZE); before LVGL starts it is not set up and gives nothing. */
#define HAS_LVGL_STATS 1
#endif

LOG_MODULE_REGISTER(implab_sysmon, LOG_LEVEL_INF);

#define DIE_TEMP DT_ALIAS(die_temp0)

static struct k_work_delayable work;

static void add(struct implab_record *values, size_t *n, const char *quantity, int32_t value, uint8_t decimals)
{
	struct implab_record *r = &values[(*n)++];

	strcpy(r->sensor, "sys");
	strcpy(r->quantity, quantity);
	r->value = value;
	r->decimals = decimals;
}

static void measure(struct k_work *w)
{
	/*
	 * Static, not on the stack: about 780 B, and this runs in the system work queue (1 KB stack, filled up to
	 * 100% in the stack measurement of step O1). The work item never runs twice at once. Up to
	 * IMPLAB_STORAGE_MAX_VALUES (8) values: one measurement.
	 */
	static struct implab_record values[IMPLAB_STORAGE_MAX_VALUES];
	struct implab_datetime now;
	size_t n = 0;

	ARG_UNUSED(w);
	memset(values, 0, sizeof(values));
#if DT_NODE_HAS_STATUS_OKAY(DIE_TEMP)
	const struct device *die = DEVICE_DT_GET(DIE_TEMP);
	struct sensor_value temp;
	int32_t scaled;

	if (device_is_ready(die) && sensor_sample_fetch(die) == 0 &&
	    sensor_channel_get(die, SENSOR_CHAN_DIE_TEMP, &temp) == 0 &&
	    implab_value_from_sensor(&temp, 1, &scaled) == 0) {
		add(values, &n, "mcu_temperature", scaled, 1);
	}
#endif
	add(values, &n, "uptime", (int32_t)(k_uptime_get() / 1000), 0);
#if defined(HAS_HEAP_STATS)
	struct sys_memory_stats heap;

	if (malloc_runtime_stats_get(&heap) == 0) {
		add(values, &n, "heap_free", (int32_t)MIN(heap.free_bytes, INT32_MAX), 0);
		add(values, &n, "heap_peak", (int32_t)MIN(heap.max_allocated_bytes, INT32_MAX), 0);
	}
#endif
#if defined(HAS_KHEAP_STATS)
	struct sys_memory_stats kheap;

	if (sys_heap_runtime_stats_get(&_system_heap.heap, &kheap) == 0) {
		add(values, &n, "kheap_free", (int32_t)MIN(kheap.free_bytes, INT32_MAX), 0);
		add(values, &n, "kheap_peak", (int32_t)MIN(kheap.max_allocated_bytes, INT32_MAX), 0);
	}
#endif
#if defined(HAS_LVGL_STATS)
	struct sys_memory_stats lvgl = {0};

	lvgl_heap_stats(&lvgl);
	if (lvgl.max_allocated_bytes > 0) {
		add(values, &n, "lvgl_peak", (int32_t)MIN(lvgl.max_allocated_bytes, INT32_MAX), 0);
	}
#endif
	struct implab_storage_status st;

	implab_storage_status(&st);
	if (st.card == IMPLAB_CARD_OK) {
		add(values, &n, "sd_free_mb", (int32_t)(st.free_kb >> 10), 0);
	}

	implab_clock_get(&now);
	for (size_t i = 0; i < n; i++) {
		values[i].time = now;
		values[i].time_uncertain = !implab_clock_is_set();
		values[i].node = 0;
	}
	if (implab_storage_submit(values, n) != 0) {
		LOG_ERR("device state not stored");
	}
	k_work_reschedule(&work, K_SECONDS(CONFIG_IMPLAB_SYSMON_INTERVAL_S));
}

void implab_sysmon_start(void)
{
	k_work_init_delayable(&work, measure);
	k_work_reschedule(&work, K_SECONDS(CONFIG_IMPLAB_SYSMON_INTERVAL_S));
}
