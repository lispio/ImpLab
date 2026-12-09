/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Node info (from the node's screen, read only): what rarely changes or helps to find a problem.
 *
 *   Name       Cellar
 *   Type       IL-TH1                                      what the node told about itself (signed): its type code,
 *              temperature and humidity (AHT10)            its description, firmware, board, link and power
 *   Firmware   0.0.1 (0123456789ab-dirty), xiao_esp32c6, BLE, mains   the build only when the node sends it
 *   node_id    1
 *   node_uuid  41e0e09e-1c2d-4e5f-8a9b-0c1d2e3f4a5b
 *   Sensors    AHT10 (i2c0-38): temperature (2), relative_humidity (1)   type as the node's configuration names it
 *              sys: mcu_temperature (1), uptime (0)
 *   Link       BLE, RSSI -45 dBm
 *   Messages   123 since start, last counter 5281
 *              report: up -63, down -60 dBm, 2 of 360 unacked  the node's last link report (S0301)
 *   Status     firmware 0.0.1, up 3d 04:12:09         the node's answer to the last command
 *              interval 10 s, mains, nexus -60 dBm
 *              answered 12:30:01
 *              set_interval 10 done                       how the last command ended (or its error code)
 *   Interval   10 s (silent after 21 s)                   the node's report interval
 *   Warnings   no data after 2 messages                   every warning set (Node settings -> Warnings)
 *              Temperature 18.0 - 25.0 °C (+/- 0.5, delay 60 s)
 *              Humidity max 70.0 %RH (+/- 1.0, delay 0 s)
 *
 * Only information: Ping and the interval are changed in Node settings (ui/screens/node_settings.c).
 * The decimals of each quantity are in brackets. A command reaches the node after its next message
 * (it listens only then): until it answers, Status says "waiting for the next contact".
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/clock.h>
#include <implab/errors.h>
#include <implab/nodes.h>
#include <implab/value.h>
#include <implab/nodes_ble.h>

#include "../ui_internal.h"

static lv_obj_t *link_label;
static lv_obj_t *status_label;
static lv_obj_t *interval_label;
/* The node's answer to the last command, or that a command waits for it. */
static void status_text(char *buf, size_t size)
{
	struct implab_imptalk_status st;
	struct implab_datetime dt;
	int64_t at;
	uint8_t code;
	char up[20];
	char when[16];

	if (implab_nodes_command_waiting(ui_node_selected(), &code)) {
		snprintf(buf, size, "%s sent, waiting for the next contact", implab_imptalk_command_name(code));
		return;
	}
	if (implab_nodes_status_get(ui_node_selected(), &st, &at) != 0) {
		snprintf(buf, size, "not asked since start");
		return;
	}
	implab_value_format_duration((int32_t)MIN(st.uptime_s, INT32_MAX), up, sizeof(up));
	if (implab_clock_at_uptime(at, &dt, NULL)) {
		snprintf(when, sizeof(when), "%02u:%02u:%02u", dt.hour, dt.minute, dt.second);
	} else {
		snprintf(when, sizeof(when), "%u s ago", (unsigned int)((k_uptime_get() - at) / 1000));
	}
	int n = snprintf(buf, size, "firmware %u.%u.%u, up %s\ninterval %u s, %s, Imp Nexus %d dBm\nanswered %s",
			 st.firmware[0], st.firmware[1], st.firmware[2], up, st.interval_s,
			 st.power == IMPLAB_IMPTALK_POWER_BATTERY ? "battery" : "mains", st.rssi, when);
	struct implab_node_command_result r;

	if (n > 0 && n + 1 < (int)size && implab_nodes_command_result(ui_node_selected(), &r) == 0) {
		buf[n++] = '\n';
		ui_command_result_text(&r, &buf[n], size - n);
	}
}

/* "i2c0-38: temperature (2), relative_humidity (1)\nsys: ...": the quantities grouped by sensor. */
static void sensors_text(const struct implab_node *node, char *buf, size_t size)
{
	int n = 0;

	buf[0] = '\0';
	for (uint8_t q = 0; q < node->count && n >= 0 && n < (int)size; q++) {
		const struct implab_node_quantity *nq = &node->quantities[q];
		bool first_of_sensor = q == 0 || node->quantities[q - 1].sensor != nq->sensor;

		if (first_of_sensor) {
			char model[IMPLAB_NODES_MODEL_MAX + 1] = "";

			implab_nodes_sensor_model(node->id, nq->sensor, model, sizeof(model));
			if (model[0] != '\0') {
				n += snprintf(&buf[n], size - n, "%s%s (%s): ", q > 0 ? "\n" : "", model, nq->sensor_name);
			} else {
				n += snprintf(&buf[n], size - n, "%s%s: ", q > 0 ? "\n" : "", nq->sensor_name);
			}
		} else {
			n += snprintf(&buf[n], size - n, ", ");
		}
		if (n >= 0 && n < (int)size) {
			n += snprintf(&buf[n], size - n, "%s (%u)", nq->name, nq->decimals);
		}
	}
}

/* "no data after 2 messages", then every quantity with a warning: range, hysteresis, delay; "offline". */
static void warnings_text(const struct implab_node *node, char *buf, size_t size)
{
	struct implab_node_warnings w;
	int n;

	if (implab_nodes_warnings_get(node->id, &w) != 0) {
		buf[0] = '\0';
		return;
	}
	n = snprintf(buf, size, "no data after %u message%s", w.no_data_n, w.no_data_n == 1 ? "" : "s");
	for (uint8_t q = 0; q < node->count && n > 0 && n < (int)size; q++) {
		const struct implab_node_quantity *nq = &node->quantities[q];
		const struct implab_warning_rule *r = &w.rules[q];
		char name[IMPLAB_RECORD_NAME_MAX + 1];
		char lo[16], hi[16], hyst[16];

		if (!r->above_on && !r->below_on) {
			continue;
		}
		implab_quantity_name(nq->name, name, sizeof(name));
		implab_value_format(r->below, nq->decimals, lo, sizeof(lo));
		implab_value_format(r->above, nq->decimals, hi, sizeof(hi));
		implab_value_format(r->hysteresis, nq->decimals, hyst, sizeof(hyst));
		if (r->above_on && r->below_on) {
			n += snprintf(&buf[n], size - n, "\n%s %s - %s%s", name, lo, hi, implab_quantity_unit(nq->name));
		} else {
			n += snprintf(&buf[n], size - n, "\n%s %s %s%s", name, r->below_on ? "min" : "max",
				      r->below_on ? lo : hi, implab_quantity_unit(nq->name));
		}
		if (n > 0 && n < (int)size) {
			n += snprintf(&buf[n], size - n, " (+/- %s, delay %u s)", hyst, r->delay_s);
		}
	}
	if (w.offline && n > 0 && n < (int)size) {
		snprintf(&buf[n], size - n, "\noffline");
	}
}

static void update(void)
{
	struct implab_node_last last;
	struct implab_node_link_report report;
	char text[128];
	int n;

	if (link_label == NULL) {
		return; /* the node is not known */
	}
	if (implab_nodes_ble_last(ui_node_selected(), &last) == 0) {
		n = snprintf(text, sizeof(text), "BLE, RSSI %d dBm\n%u since start, last counter %u", last.rssi,
			     (unsigned int)last.received, (unsigned int)last.readings.counter);
	} else {
		n = snprintf(text, sizeof(text), "BLE\nnone since start");
	}
	if (n > 0 && (size_t)n < sizeof(text) && implab_nodes_link_report(ui_node_selected(), &report) == 0) {
		snprintf(&text[n], sizeof(text) - n, "\nreport: up %d, down %d dBm, %u of %u unacked", report.up,
			 report.down, report.unacked, report.sent);
	}
	if (strcmp(lv_label_get_text(link_label), text) != 0) {
		lv_label_set_text(link_label, text);
	}
	uint16_t interval = implab_nodes_interval(ui_node_selected());

	if (interval != 0) {
		snprintf(text, sizeof(text), "%u s (silent after %u s)", interval,
			 (unsigned int)(implab_nodes_silent_ms(ui_node_selected()) / 1000));
	} else {
		snprintf(text, sizeof(text), "not known yet");
	}
	if (strcmp(lv_label_get_text(interval_label), text) != 0) {
		lv_label_set_text(interval_label, text);
	}
	char status[160];

	status_text(status, sizeof(status));
	if (strcmp(lv_label_get_text(status_label), status) != 0) {
		lv_label_set_text(status_label, status);
	}
}

/* A row: the field name in a fixed column, its value next to it (may have several lines). */
static lv_obj_t *row(lv_obj_t *parent, const char *field, const char *value)
{
	lv_obj_t *r = lv_obj_create(parent);

	lv_obj_remove_style_all(r);
	lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);

	lv_obj_t *name = lv_label_create(r);

	lv_obj_set_width(name, 90);
	lv_obj_add_style(name, &ui_style_inactive, 0);
	lv_label_set_text(name, field);

	lv_obj_t *v = lv_label_create(r);

	lv_obj_set_flex_grow(v, 1);
	lv_label_set_text(v, value);
	return v;
}

static void create(lv_obj_t *scr)
{
	struct implab_node node;
	char text[200];

	link_label = NULL; /* update() needs all labels: none for a node that is not known */
	ui_status_bar(scr, "Node info", UI_SCREEN_NODE);
	lv_obj_t *area = ui_content(scr);

	if (implab_nodes_get(ui_node_selected(), &node) != 0) {
		lv_label_set_text(lv_label_create(area), "This node is not known");
		return;
	}
	const uint8_t *u = node.uuid;

	row(area, "Name", node.name);

	struct implab_imptalk_node_info info;

	if (implab_nodes_info_get(node.id, &info) == 0) {
		snprintf(text, sizeof(text), "%s%s%s", info.type, info.description[0] != '\0' ? "\n" : "",
			 info.description);
		row(area, "Type", text);
		snprintf(text, sizeof(text), "%u.%u.%u%s%s%s, %s, %s, %s", info.firmware[0], info.firmware[1],
			 info.firmware[2], info.build[0] != '\0' ? " (" : "", info.build, info.build[0] != '\0' ? ")" : "",
			 info.board[0] != '\0' ? info.board : "?", info.link[0] != '\0' ? info.link : "?",
			 info.power == IMPLAB_IMPTALK_POWER_BATTERY ? "battery" : "mains");
		row(area, "Firmware", text);
	} else {
		row(area, "Type", "not known yet (the node tells it after its next start)");
	}
	snprintf(text, sizeof(text), "%u", node.id);
	row(area, "node_id", text);
	snprintf(text, sizeof(text), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", u[0], u[1],
		 u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
	row(area, "node_uuid", text);
	sensors_text(&node, text, sizeof(text));
	row(area, "Sensors", text);
	char warnings[320];

	warnings_text(&node, warnings, sizeof(warnings));
	row(area, "Warnings", warnings);
	link_label = row(area, "Link\nMessages", "");
	status_label = row(area, "Status", "");
	interval_label = row(area, "Interval", "");
	update();
}

const struct ui_screen ui_screen_node_info = {
	.create = create,
	.update = update,
};
