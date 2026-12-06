/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The common life of a node (see include/implab/node.h): joining, readings, the receive window, commands and
 * status, the LED and the rejoin button. The radio is behind transport.h.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/app_version.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>

#include <implab/errors.h>
#include <implab/imptalk.h>
#include <implab/node.h>
#include <implab/node_events.h>
#include <implab/node_state.h>
#include <implab/reset.h>
#include <implab/sensors.h>

#if defined(CONFIG_SYS_HEAP_RUNTIME_STATS)
#include <zephyr/sys/sys_heap.h>
#if defined(CONFIG_COMMON_LIBC_MALLOC)
/* Zephyr's malloc heap statistics (lib/libc/common/include/sys_malloc.h, not a public header). */
int malloc_runtime_stats_get(struct sys_memory_stats *stats);
#endif
#if K_HEAP_MEM_POOL_SIZE > 0
extern struct k_heap _system_heap; /* the kernel heap (kernel/mempool.c): the radio's buffers */
#endif
#define WATCH_MEMORY 1
#endif

#include "transport.h"

LOG_MODULE_REGISTER(implab_node, LOG_LEVEL_INF);

#define REJOIN_HOLD_S 5
#define TICK_MS       100
/* The nexus's answer when joining: its public key and our node_id. */
#define JOIN_SET_LEN (IMPLAB_IMPTALK_PUBKEY_LEN + 2)
/* Pause between receive windows when the nexus did not answer (random, so two nodes do not stay in step). */
#define LISTEN_PAUSE_MIN_MS 500
#define LISTEN_PAUSE_MAX_MS 2000

/* The messages this node sends, named to the nexus when joining (only those are taken from it). */
static const uint8_t sent_types[] = {IMPLAB_IMPTALK_READINGS, IMPLAB_IMPTALK_STATUS, IMPLAB_IMPTALK_EVENTS,
				      IMPLAB_IMPTALK_NODE_INFO};

/* The same window for every repeated event (include/implab/events.h): E3103 at most once an hour. */
#define REPEAT_EVERY_MS (60 * 60 * 1000)
/* A link report also at once when the RSSI of the nexus here moved this much. */
#define LINK_REPORT_DB 10
/*
 * A link report also once this many messages waited for an answer, so its counts (one byte each) are true: one
 * round of sending before the readings adds at most IMPLAB_IMPTALK_INFO_PARTS_MAX parts of the node information,
 * IMPLAB_NODE_EVENTS_MAX events messages and the readings, so 240 + 15 stays at most 255.
 */
#define LINK_REPORT_SENT 240
/* The chip is "too hot" above CONFIG_IMPLAB_NODE_TEMP_MAX_C, normal again this much below it. */
#define TEMP_HYSTERESIS_C 5
/* Memory is watched every minute; "low" below 3/4 of the free memory after the first contact, normal above 7/8. */
#define MEMORY_CHECK_MS (60 * 1000)

static const char *list;
static size_t list_len;
static char build_id[IMPLAB_IMPTALK_BUILD_MAX + 1]; /* of the application, "" = none */
static uint8_t my_uuid[IMPLAB_IMPTALK_UUID_LEN];
static uint16_t my_node_id;
static uint8_t key[IMPLAB_IMPTALK_KEY_LEN];
static uint16_t default_interval; /* the application's interval, until the nexus sets one */
static uint16_t result;       /* of the last command, for its repeats: S0000 done, else an error code */
static uint16_t sensor_error; /* the first error of the last measurement, for the status */
static atomic_t waiting_to_join;
static uint32_t sent_counter; /* of the last readings message: the acknowledgement must name it */
static uint32_t unacked;      /* readings in a row without an answer of the nexus */
static int8_t nexus_heard;   /* RSSI of our last message at the nexus (from its acknowledgement) */
static int8_t heard_nexus;   /* RSSI of the nexus's last answer here */
static bool link_known;       /* an answer of the nexus came: the two values above are measured */
static bool info_due;         /* the node information is to be sent (after joining and at every start) */
/* The link since the last report (event S0301) */
static uint32_t link_sent;     /* messages that waited for an answer */
static uint32_t link_unacked;  /* of them without one */
static bool link_reported;
static int64_t link_report_ms;
static int8_t link_report_rssi;
/* E3103: readings without an answer, at most once an hour */
static int64_t unacked_next_ms;
static int32_t unacked_repeats;
/* E2504 and E2202: states with a beginning and an end */
static bool too_hot;
static bool memory_low;
static size_t memory_normal; /* free bytes after the first contact, 0 = not taken yet */
static int64_t memory_check_ms;

/* ---- the LED and the rejoin button, every 100 ms in a small thread of their own ---- */

#if DT_HAS_ALIAS(led0)
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
#endif
#if DT_HAS_ALIAS(implab_rejoin_button)
static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(DT_ALIAS(implab_rejoin_button), gpios);
#endif

static void led_set(bool on)
{
#if DT_HAS_ALIAS(led0)
	if (gpio_is_ready_dt(&led)) {
		gpio_pin_configure_dt(&led, on ? GPIO_OUTPUT_ACTIVE : GPIO_OUTPUT_INACTIVE);
	}
#else
	ARG_UNUSED(on);
#endif
}

/*
 * The LED blinks while the node waits to join and is on while the button is held. The button held for
 * REJOIN_HOLD_S at any time: forget the nexus and restart asking to join (node_uuid stays). (On the
 * ESP32, BOOT held during a reset starts the download mode instead: press it after the start.)
 */
static void panel_thread(void *a, void *b, void *c)
{
	int held = 0;
	bool button_ok = false;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
#if DT_HAS_ALIAS(implab_rejoin_button)
	button_ok = gpio_is_ready_dt(&button) && gpio_pin_configure_dt(&button, GPIO_INPUT) == 0;
#endif
	for (int tick = 0;; tick++) {
		bool pressed = false;

#if DT_HAS_ALIAS(implab_rejoin_button)
		pressed = button_ok && gpio_pin_get_dt(&button) == 1;
#endif
		if (pressed && held++ == 0) {
			LOG_INF("BOOT pressed: hold it %d s to forget the nexus", REJOIN_HOLD_S);
		} else if (!pressed && held > 0) {
			LOG_INF("BOOT released, nothing changed");
			held = 0;
		}
		if (held >= REJOIN_HOLD_S * 1000 / TICK_MS) {
			implab_node_state_forget();
			LOG_INF("nexus forgotten: restarting to ask to join again");
			k_msleep(200); /* the log line out */
			sys_reboot(SYS_REBOOT_COLD);
		}
		led_set(held > 0 || (atomic_get(&waiting_to_join) && (tick / 5) % 2 == 0));
		k_msleep(TICK_MS);
	}
}

/* Started by implab_node_start(), once the settings are loaded (forgetting writes them). */
K_THREAD_DEFINE(implab_node_panel, 1536, panel_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(10), 0, SYS_FOREVER_MS);

/* ---- start and joining ---- */

int implab_node_start(const char *build, const char *quantities, size_t len)
{
	int err;

	snprintf(build_id, sizeof(build_id), "%s", build != NULL ? build : "");
	LOG_INF("Imp Lab node %s (build %s)", APP_VERSION_STRING, build_id);
	list = quantities;
	list_len = len;
	err = implab_node_state_init();
	if (err != 0) {
		return err;
	}
	implab_node_state_uuid(my_uuid);
	LOG_INF("node_uuid %02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", my_uuid[0],
		my_uuid[1], my_uuid[2], my_uuid[3], my_uuid[4], my_uuid[5], my_uuid[6], my_uuid[7], my_uuid[8],
		my_uuid[9], my_uuid[10], my_uuid[11], my_uuid[12], my_uuid[13], my_uuid[14], my_uuid[15]);
	LOG_INF("quantities: %.*s", (int)len, quantities);

	/* Why it started, as its first event: a restart by the watchdog, a fault or low voltage is an error. */
	enum implab_reset reason = implab_reset_reason();
	uint16_t code = reason == IMPLAB_RESET_WATCHDOG   ? IMPLAB_ERROR_NODE_RESET_WATCHDOG
			: reason == IMPLAB_RESET_FAULT    ? IMPLAB_ERROR_NODE_RESET_FAULT
			: reason == IMPLAB_RESET_BROWNOUT ? IMPLAB_ERROR_NODE_RESET_BROWNOUT
							  : IMPLAB_SUCCESS_NODE_STARTED;

	LOG_INF("started: %s (" IMPLAB_CODE_FMT ")", implab_reset_name(reason), IMPLAB_CODE_ARG(code));
	implab_node_events_add(code, 0, reason, IMPLAB_IMPTALK_PRIORITY_HIGH, k_uptime_get());
	k_thread_start(implab_node_panel);
	err = node_transport_start();
	if (err != 0) {
		LOG_ERR("radio not started (%d)", err);
		return err;
	}
	if (implab_node_state_list_changed(list, list_len)) {
		/* New firmware with other quantities: the nexus would name the values wrongly. */
		LOG_WRN("the list of quantities changed since joining: the node asks to join again");
		implab_node_state_forget();
	}
	return 0;
}

int implab_node_join(void)
{
	uint8_t my_private[IMPLAB_IMPTALK_KEY_LEN];
	uint8_t my_public[IMPLAB_IMPTALK_PUBKEY_LEN];
	uint8_t request[IMPLAB_IMPTALK_JOIN_LEN];
	uint8_t info[IMPLAB_IMPTALK_JOIN_INFO_MAX];
	uint8_t set[JOIN_SET_LEN];
	uint8_t new_key[IMPLAB_IMPTALK_KEY_LEN];
	struct implab_imptalk_join_info ji = {.type_count = ARRAY_SIZE(sent_types), .list = list, .list_len = list_len};
	int request_len;
	int n;
	int err;

	info_due = true; /* at every start, and after joining below */
	if (implab_node_state_joined(&my_node_id, key)) {
		LOG_INF("node %u (%s), listening %d ms after each message", my_node_id, CONFIG_IMPLAB_NODE_TYPE,
			CONFIG_IMPLAB_NODE_RX_WINDOW_MS);
		return 0;
	}
	if (list_len > IMPLAB_IMPTALK_LIST_MAX) {
		return -ENOSPC;
	}
	err = implab_imptalk_keypair(my_private, my_public);
	/* With the node type code, so the nexus's join list shows what node this is (doc/devices.md). */
	request_len = implab_imptalk_join_encode(my_uuid, CONFIG_IMPLAB_NODE_TYPE, request, sizeof(request));
	if (err == 0 && request_len <= 0) {
		err = -EINVAL;
	}
	if (err != 0) {
		return err;
	}
	/* The join information (include/implab/imptalk.h): version, the types we send, our keys and list. */
	memcpy(ji.types, sent_types, sizeof(sent_types));
	memcpy(ji.public_key, my_public, sizeof(my_public));
	memcpy(ji.node_uuid, my_uuid, sizeof(my_uuid));
	n = implab_imptalk_join_info_encode(&ji, info, sizeof(info));
	if (n < 0) {
		return n;
	}

	atomic_set(&waiting_to_join, 1); /* the LED blinks */
	LOG_INF("waiting to join: accept this node on the nexus (Settings -> Nodes -> Add node)");
	err = node_transport_join(request, (size_t)request_len, info, (size_t)n, set, sizeof(set));
	atomic_set(&waiting_to_join, 0);
	if (err == 0) {
		/* Both sides work out the same key from the exchanged public keys. */
		uint16_t node_id = sys_get_le16(&set[IMPLAB_IMPTALK_PUBKEY_LEN]);

		err = implab_imptalk_derive_key(my_private, set, my_uuid, set, my_public, new_key);
		if (err == 0) {
			err = implab_node_state_join(node_id, new_key, list, list_len);
		}
		if (err == 0) {
			LOG_INF("joined the nexus as node %u", node_id);
		}
	}
	memset(new_key, 0, sizeof(new_key));
	memset(my_private, 0, sizeof(my_private));
	if (err != 0) {
		LOG_ERR("joining failed (%d)", err);
		return err;
	}
	return implab_node_state_joined(&my_node_id, key) ? 0 : -EIO;
}

/* ---- readings ---- */

/* The chip's temperature (scaled by @p decimals) against its safe limit: E2504 at once, and its end. */
static void check_temperature(int32_t value, uint8_t decimals)
{
	int32_t scale = 1;

	if (CONFIG_IMPLAB_NODE_TEMP_MAX_C == 0) {
		return;
	}
	for (uint8_t d = 0; d < decimals; d++) {
		scale *= 10;
	}
	bool hot = too_hot ? value > (CONFIG_IMPLAB_NODE_TEMP_MAX_C - TEMP_HYSTERESIS_C) * scale
			   : value > CONFIG_IMPLAB_NODE_TEMP_MAX_C * scale;

	if (hot != too_hot) {
		too_hot = hot;
		LOG_WRN("chip temperature %d (x%d): %s", value, scale, hot ? "too hot" : "normal again");
		/* The argument in tenths of a degree, whatever the decimals of the reading. */
		implab_node_event(IMPLAB_ERROR_NODE_TOO_HOT, hot ? 0 : IMPLAB_IMPTALK_EVENT_ENDED, value * 10 / scale,
				  IMPLAB_IMPTALK_PRIORITY_HIGH);
	}
}

uint8_t implab_node_measure(struct implab_sensor *sensors, size_t count, struct implab_imptalk_readings *r)
{
	uint8_t n = 0;
	uint16_t first = IMPLAB_SENSOR_OK;

	for (size_t i = 0; i < count; i++) {
		int32_t values[IMPLAB_SENSOR_MAX_QUANTITIES];
		int err = implab_sensor_read(&sensors[i], values);
		uint8_t need = err == IMPLAB_SENSOR_OK ? sensors[i].model->count : 1;

		if (n + need > IMPLAB_IMPTALK_MAX_VALUES) {
			LOG_ERR("more values than fit in one message: sensor %s left out", sensors[i].id);
			break;
		}
		if (err != IMPLAB_SENSOR_OK) {
			/* Sent in every message while it lasts (include/implab/imptalk.h). */
			r->values[n++] = (struct implab_imptalk_value){
				.sensor = (uint8_t)i, .quantity = IMPLAB_IMPTALK_ERROR_QUANTITY, .value = err};
			if (first == IMPLAB_SENSOR_OK) {
				first = (uint16_t)err;
			}
			continue;
		}
		/*
		 * q stays below ARRAY_SIZE(values): implab_sensor_read() fails for a model with more quantities, and
		 * the loop checks it again. GCC's analyzer loses this bound in loops (it reports a read after the end
		 * of values[] even so), so only that false finding is switched off, only here.
		 */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wanalyzer-out-of-bounds"
		for (uint8_t q = 0; q < need && q < ARRAY_SIZE(values); q++) {
			r->values[n++] = (struct implab_imptalk_value){
				.sensor = (uint8_t)i, .quantity = q, .value = values[q]};
			if (strcmp(sensors[i].model->quantities[q].name, "mcu_temperature") == 0) {
				check_temperature(values[q], sensors[i].model->quantities[q].decimals);
			}
		}
#pragma GCC diagnostic pop
	}
	sensor_error = first;
	r->count = n;
	return n;
}

/*
 * The node information (include/implab/imptalk.h), part after part, each acknowledged before the next. Without an
 * answer it is due again before the next readings, so the nexus has it once it hears the node.
 */
static void send_info(void)
{
	struct implab_imptalk_node_info info = {
		.firmware = {APP_VERSION_MAJOR, APP_VERSION_MINOR, APP_PATCHLEVEL, APP_TWEAK},
		.type = CONFIG_IMPLAB_NODE_TYPE,
#if defined(CONFIG_IMPLAB_NODE_BLE)
		.link = "BLE",
#endif
		.power = IMPLAB_IMPTALK_POWER_MAINS,
		.interval_s = implab_node_state_interval(default_interval),
		.description = CONFIG_IMPLAB_NODE_DESCRIPTION,
	};
	uint8_t stream[IMPLAB_IMPTALK_INFO_MAX];
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];

	snprintf(info.board, sizeof(info.board), "%s", CONFIG_BOARD);
	strcpy(info.build, build_id);
	int len = implab_imptalk_node_info_write(&info, stream, sizeof(stream));

	if (len == -EINVAL && info.build[0] != '\0') {
		/* A build identifier with a character ImpTalk texts do not allow (e.g. of a tag): sent without it. */
		LOG_WRN("build %s not sent: a character not allowed in the node information", info.build);
		info.build[0] = '\0';
		len = implab_imptalk_node_info_write(&info, stream, sizeof(stream));
	}
	if (len <= 0) {
		LOG_ERR("node information not made (%d)", len);
		info_due = false;
		return;
	}
	uint8_t parts = (uint8_t)DIV_ROUND_UP(len, IMPLAB_IMPTALK_INFO_PART_DATA);

	for (uint8_t i = 0; i < parts; i++) {
		struct implab_imptalk_info_part p = {.node_id = my_node_id, .part = i, .parts = parts};
		size_t at = (size_t)i * IMPLAB_IMPTALK_INFO_PART_DATA;

		p.len = (uint8_t)MIN((size_t)len - at, IMPLAB_IMPTALK_INFO_PART_DATA);
		memcpy(p.data, &stream[at], p.len);
		p.counter = implab_node_state_next_counter();
		sent_counter = p.counter;
		int n = implab_imptalk_info_part_encode(&p, key, msg, sizeof(msg));

		if (n <= 0 || node_transport_send(msg, n) != 0 || !implab_node_listen()) {
			return; /* again before the next readings */
		}
	}
	info_due = false;
	LOG_INF("node information sent: %s, firmware %u.%u.%u (build %s), %s (%u parts)", info.type, info.firmware[0],
		info.firmware[1], info.firmware[2], info.build, info.board, parts);
}

/*
 * The events waiting (lib/node_events), the highest priority first, each message acknowledged before the next.
 * @return false if one got no answer: the rest waits for the next chance.
 */
static bool send_events(void)
{
	struct implab_imptalk_events e;
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];

	while (my_node_id != 0 && implab_node_events_peek(&e, k_uptime_get()) > 0) {
		e.node_id = my_node_id;
		e.counter = implab_node_state_next_counter();
		sent_counter = e.counter;
		int n = implab_imptalk_events_encode(&e, key, msg, sizeof(msg));

		if (n <= 0) {
			LOG_ERR("events not made (%d): dropped", n);
			implab_node_events_commit();
			continue;
		}
		if (node_transport_send(msg, n) != 0 || !implab_node_listen()) {
			return false;
		}
		implab_node_events_commit();
	}
	return true;
}

int implab_node_event(uint16_t code, uint8_t flags, int32_t arg, uint8_t priority)
{
	if (!implab_node_events_add(code, flags, arg, priority, k_uptime_get())) {
		LOG_WRN("event " IMPLAB_CODE_FMT " not kept: the queue is full of more urgent ones", IMPLAB_CODE_ARG(code));
		return -ENOMEM;
	}
	/* A critical one at once, not at the next readings. */
	if (priority == IMPLAB_IMPTALK_PRIORITY_CRITICAL) {
		send_events();
	}
	return 0;
}

/*
 * The link report (S0301) when it is due: after the first answer of the nexus, then every
 * CONFIG_IMPLAB_NODE_LINK_REPORT_S, at once when the nexus's RSSI here moved by more than LINK_REPORT_DB, and
 * after LINK_REPORT_SENT messages (before the counts outgrow their byte).
 * Argument: the RSSI of the nexus here, the RSSI of the node at the nexus, messages sent and of them without an
 * answer since the last report (one byte each, the counts at most 255; MIN only as a guard).
 */
static void check_link(int64_t now)
{
	if (!link_known) {
		return;
	}
	bool due = !link_reported || now - link_report_ms >= (int64_t)CONFIG_IMPLAB_NODE_LINK_REPORT_S * 1000 ||
		   heard_nexus - link_report_rssi > LINK_REPORT_DB || link_report_rssi - heard_nexus > LINK_REPORT_DB ||
		   link_sent >= LINK_REPORT_SENT;

	if (!due) {
		return;
	}
	uint32_t arg = (uint8_t)heard_nexus | ((uint32_t)(uint8_t)nexus_heard << 8) |
		       ((uint32_t)MIN(link_sent, 255) << 16) | ((uint32_t)MIN(link_unacked, 255) << 24);

	implab_node_events_add(IMPLAB_SUCCESS_LINK_REPORT, 0, (int32_t)arg, IMPLAB_IMPTALK_PRIORITY_NORMAL, now);
	link_reported = true;
	link_report_ms = now;
	link_report_rssi = heard_nexus;
	link_sent = 0;
	link_unacked = 0;
}

/*
 * Free RAM (the libc heap: the crypto; the kernel heap: the radio) against what was free after the first contact:
 * E2202 when less than 3/4 of it is left (memory taken and not given back: a leak?), its end above 7/8.
 */
static void check_memory(int64_t now)
{
#if defined(WATCH_MEMORY)
	struct sys_memory_stats st;
	size_t free_now = 0;

	if (!link_known || now - memory_check_ms < MEMORY_CHECK_MS) {
		return;
	}
	memory_check_ms = now;
#if defined(CONFIG_COMMON_LIBC_MALLOC)
	if (malloc_runtime_stats_get(&st) == 0) {
		free_now += st.free_bytes;
	}
#endif
#if K_HEAP_MEM_POOL_SIZE > 0
	if (sys_heap_runtime_stats_get(&_system_heap.heap, &st) == 0) {
		free_now += st.free_bytes;
	}
#endif
	if (memory_normal == 0) {
		memory_normal = free_now;
		return;
	}
	bool low = memory_low ? free_now < memory_normal / 8 * 7 : free_now < memory_normal / 4 * 3;

	if (low != memory_low) {
		memory_low = low;
		LOG_WRN("free RAM %u B (%u B after the first contact): %s", (unsigned int)free_now,
			(unsigned int)memory_normal, low ? "low" : "normal again");
		implab_node_event(IMPLAB_ERROR_NODE_MEMORY_LOW, low ? 0 : IMPLAB_IMPTALK_EVENT_ENDED,
				  (int32_t)MIN(free_now, INT32_MAX), IMPLAB_IMPTALK_PRIORITY_HIGH);
	}
#else
	ARG_UNUSED(now);
#endif
}

int implab_node_send(struct implab_imptalk_readings *r)
{
	int64_t now = k_uptime_get();

	if (info_due) {
		send_info();
	}
	check_link(now);
	check_memory(now);
	send_events();
	uint8_t msg[IMPLAB_IMPTALK_READINGS_MAX];
	int len;

	r->node_id = my_node_id;
	r->counter = implab_node_state_next_counter();
	sent_counter = r->counter;
	static int last_err;
	static bool first = true;

	len = implab_imptalk_readings_encode(r, key, msg, sizeof(msg));
	if (len <= 0) {
		return len < 0 ? len : -EINVAL;
	}
	int err = node_transport_send(msg, len);

	/* A failure once per change (not every message), so a radio that does not send shows in the log. */
	if (err != 0 && err != last_err) {
		LOG_ERR("message %u (%d B) not sent (%d)", r->counter, len, err);
	} else if (err == 0 && (first || last_err != 0 || r->counter % 30 == 1)) {
		/* The first after the start, then every 30th; with the link as the nexus's answers tell it. */
		if (link_known) {
			LOG_INF("message %u sent (%d B); RSSI at the nexus %d, of the nexus here %d", r->counter, len,
				nexus_heard, heard_nexus);
		} else {
			LOG_INF("message %u sent (%d B); RSSI not known yet (no answer of the nexus)", r->counter, len);
		}
	}
	last_err = err;
	first = false;
	return err;
}

uint16_t implab_node_interval(uint16_t fallback)
{
	default_interval = fallback; /* also told to the nexus in the status */
	return implab_node_state_interval(fallback);
}

/* ---- commands of the nexus ---- */

/* Do a command (the first time it comes). @return the result for the status: S0000 done, else an error. */
static uint16_t do_command(const struct implab_imptalk_command *c)
{
	switch (c->code) {
	case IMPLAB_IMPTALK_CMD_PING:
		return IMPLAB_SUCCESS;
	case IMPLAB_IMPTALK_CMD_SET_INTERVAL:
		if (c->arg < 2 || c->arg > 3600) {
			return IMPLAB_ERROR_CMD_INVALID;
		}
		if (implab_node_state_set_interval((uint16_t)c->arg) != 0) {
			return IMPLAB_ERROR_NODE_SAVE;
		}
		LOG_INF("readings every %u s (set by the nexus)", (unsigned int)c->arg);
		return IMPLAB_SUCCESS;
	case IMPLAB_IMPTALK_CMD_FORGET:
		return IMPLAB_SUCCESS; /* after the answer is sent */
	default:
		return IMPLAB_ERROR_CMD_UNSUPPORTED;
	}
}

/*
 * A command heard: check it, do it once, answer with the status. The same command again (the answer was
 * lost) is answered again without doing it twice.
 */
static bool handle_command(const uint8_t *cmd, size_t len, int8_t rssi)
{
	struct implab_imptalk_command c;
	uint8_t msg[IMPLAB_IMPTALK_STATUS_LEN];

	if (implab_imptalk_command_decode(cmd, len, key, &c) != 0) {
		return false; /* not from our nexus */
	}
	int fresh = implab_node_state_command(c.counter);

	if (fresh == -ESTALE) {
		return false; /* a replay */
	}
	if (fresh == 0) {
		result = do_command(&c);
		LOG_INF("command %s %d from the nexus, RSSI %d: " IMPLAB_CODE_FMT " %s",
			implab_imptalk_command_name(c.code), (int)c.arg, rssi, IMPLAB_CODE_ARG(result),
			implab_error_text(result));
	}
	struct implab_imptalk_status st = {
		.node_id = my_node_id,
		.counter = implab_node_state_next_counter(),
		.cmd_counter = c.counter,
		.result = result,
		.firmware = {APP_VERSION_MAJOR, APP_VERSION_MINOR, APP_PATCHLEVEL, APP_TWEAK},
		.uptime_s = (uint32_t)(k_uptime_get() / 1000),
		.interval_s = implab_node_state_interval(default_interval),
		.power = IMPLAB_IMPTALK_POWER_MAINS,
		.rssi = rssi,
		.error = sensor_error,
	};
	int n = implab_imptalk_status_encode(&st, key, msg, sizeof(msg));

	if (n > 0) {
		node_transport_send(msg, n);
	}
	if (c.code == IMPLAB_IMPTALK_CMD_FORGET && result == IMPLAB_SUCCESS) {
		/* Time for the nexus to hear the answer, then ask to join again. */
		k_sleep(K_SECONDS(3));
		implab_node_state_forget();
		LOG_INF("forgotten by the nexus: restarting to ask to join again");
		sys_reboot(SYS_REBOOT_COLD);
	}
	return true;
}

/* An acknowledgement of our last readings message: signed by our nexus, naming that message. */
static bool acknowledged(const uint8_t *msg, size_t len, int8_t rssi)
{
	struct implab_imptalk_ack a;

	if (implab_imptalk_ack_decode(msg, len, key, &a) != 0 || a.node_id != my_node_id || a.counter != sent_counter) {
		return false; /* not ours, or of an older message */
	}
	nexus_heard = a.rssi;
	heard_nexus = rssi;
	link_known = true;
	node_transport_stop(); /* it arrived: no need to repeat it */
	return true;
}

bool implab_node_listen(void)
{
	uint8_t msg[IMPLAB_IMPTALK_COMMAND_LEN];
	size_t len;
	int8_t rssi;

	link_sent++;
	for (int i = 0; i < IMPLAB_NODE_LISTENS; i++) {
		if (i > 0) {
			k_msleep(LISTEN_PAUSE_MIN_MS + sys_rand32_get() % (LISTEN_PAUSE_MAX_MS - LISTEN_PAUSE_MIN_MS));
		}
		if (!node_transport_listen(my_node_id, K_MSEC(CONFIG_IMPLAB_NODE_RX_WINDOW_MS), msg, sizeof(msg), &len,
					   &rssi)) {
			continue;
		}
		int type = implab_imptalk_type(msg, len);
		bool answered = type == IMPLAB_IMPTALK_ACK ? acknowledged(msg, len, rssi)
							   : type == IMPLAB_IMPTALK_COMMAND && handle_command(msg, len, rssi);

		if (answered) {
			if (unacked > 0) {
				LOG_INF("the nexus answers again (after %u messages without an answer)", unacked);
			}
			unacked = 0;
			if (type == IMPLAB_IMPTALK_COMMAND) {
				heard_nexus = rssi;
			}
			return true;
		}
	}
	/* Still repeated until the next message: the nexus may hear it later. Logged once, not per message. */
	link_unacked++;
	if (++unacked == 1) {
		LOG_WRN("message %u: no answer of the nexus after %d receive windows", sent_counter, IMPLAB_NODE_LISTENS);
	}
	/*
	 * Three in a row: E3103 waits in the queue and goes when the link works again, so the nexus learns that the
	 * readings did not get through. At most once an hour; the cases between are counted (argument: repeats).
	 */
	if (unacked == IMPLAB_NODE_LISTENS) {
		int64_t now = k_uptime_get();

		if (now >= unacked_next_ms) {
			implab_node_events_add(IMPLAB_ERROR_READINGS_UNACKED, 0, unacked_repeats, IMPLAB_IMPTALK_PRIORITY_HIGH,
					       now);
			unacked_next_ms = now + REPEAT_EVERY_MS;
			unacked_repeats = 0;
		} else {
			unacked_repeats++;
		}
	}
	return false;
}
