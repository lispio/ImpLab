/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Device state as readings (doc/devices.en.md, "Data storage on the SD card"; the format: doc/card.en.md): every
 * CONFIG_IMPLAB_SYSMON_INTERVAL_S the nexus stores readings of its own sensor "sys" (node 0):
 *
 *   mcu_temperature  chip temperature in degrees C, 1 decimal (devicetree alias die-temp0, if present)
 *   uptime           seconds since start
 *   heap_free        free bytes of the malloc heap (Wi-Fi, TLS and BLE use it later): falling over days
 *                    means a leak (needs CONFIG_SYS_HEAP_RUNTIME_STATS)
 *   heap_peak        most bytes of the malloc heap used since start: to see how much of it is really used
 *                    (RAM budget: whether the mbedTLS heap or the LVGL pool could live in it)
 *   kheap_free       free bytes of the kernel heap (the Wi-Fi and Bluetooth drivers use it)
 *   kheap_peak       most bytes of the kernel heap used since start: to size the heap (node stage)
 *   lvgl_peak        most bytes of LVGL's pool (CONFIG_LV_Z_MEM_POOL_SIZE) used since start, on the board with
 *                    real nodes and data (tests/ui/screens checks the screens on a PC); once LVGL has started
 *   sd_free_mb       free space on the SD card in MB (while a card is in use)
 *
 * They go into the same daily files as the measurements, so the device state can be charted with them.
 */

#ifndef IMPLAB_SYSMON_H_
#define IMPLAB_SYSMON_H_

#ifdef __cplusplus
extern "C" {
#endif

/** Start the periodic readings (system work queue). */
void implab_sysmon_start(void);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_SYSMON_H_ */
