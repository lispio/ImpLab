/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Imp Lab node: temperature and relative humidity every CONFIG_IMPLAB_NODE_SEND_S seconds (or the interval
 * the nexus set). Only what this node does is here; joining, messages, the receive window and the
 * commands of the nexus are the common ones of lib/node (include/implab/node.h).
 *
 * - Not joined: asks to join and waits until the user accepts the node on the nexus's screen.
 * - Joined: a signed readings message, then the receive window for a command of the nexus:
 *   the node sensor (devicetree alias implab-node-sensor, an AHT10), then the chip temperature and the
 *   uptime (sensor "sys"). A failing sensor sends an error entry (E1101 no sensor, E1201 read error,
 *   E1202 out of range) instead of its values.
 */

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/node.h>
#include <implab/sensors.h>

#include "implab_build_id.h"

#define SENSOR   DT_ALIAS(implab_node_sensor)
#define DIE_TEMP DT_ALIAS(die_temp0)

/*
 * The sensors in the order of the list of quantities (the nexus shows the first quantity large on the
 * node's tile). The sensor id says where it is, as on the nexus: I2C bus 0, address 0x38. Its type comes
 * from this configuration: the AHT10 cannot tell its type itself.
 */
#if DT_NODE_HAS_STATUS_OKAY(SENSOR)
BUILD_ASSERT(DT_REG_ADDR(SENSOR) == 0x38, "change the sensor id below");
#endif

static struct implab_sensor sensors[] = {
#if DT_NODE_HAS_STATUS_OKAY(SENSOR)
	{.dev = DEVICE_DT_GET(SENSOR), .id = "i2c0-38", .model = &implab_sensor_aht10},
#endif
	{.dev = DEVICE_DT_GET_OR_NULL(DIE_TEMP), .id = "sys", .model = &implab_sensor_sys},
};

int main(void)
{
	static char list[160];
	int len = implab_sensors_list(sensors, ARRAY_SIZE(sensors), list, sizeof(list));

	if (len < 0 || implab_node_start(IMPLAB_BUILD_ID, list, len) != 0 || implab_node_join() != 0) {
		return 0;
	}
	for (;;) {
		int64_t start = k_uptime_get();
		struct implab_imptalk_readings r = {0};

		/* Also tells lib/node this node's interval, for the status answers. */
		(void)implab_node_interval(CONFIG_IMPLAB_NODE_SEND_S);
		implab_node_measure(sensors, ARRAY_SIZE(sensors), &r);
		implab_node_send(&r);
		implab_node_listen();

		/* Again: the nexus may have set another one in the receive window. */
		int64_t left = (int64_t)implab_node_interval(CONFIG_IMPLAB_NODE_SEND_S) * 1000 - (k_uptime_get() - start);

		if (left > 0) {
			k_sleep(K_MSEC(left));
		}
	}
	return 0;
}
