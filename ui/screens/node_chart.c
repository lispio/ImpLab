/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The chart of one reading of a node at a time (the chart icon on the node screen), read from the card:
 *
 *   [ Temp | Hum | MCU ] [ 1 h | 24 h | 7 d ]    the reading to show; with more than 3, on a row of its own
 *   24.0 ------------------------------ max threshold (orange)
 *         avg, min and max in a lighter shade: a colour for each kind of reading (Kconfig)
 *   20.5 ------------------------------ min threshold (orange)
 *   11-25 12:31 - 13:31
 *   min 20.9  avg 22.1  max 23.6 C
 *
 * An overview: 1 h from the data file (1 min points), 24 h and 7 d from the 15 min summaries (.SUM; 15 min
 * and 1 h points), the 15 minutes of now and the days without summaries from the data files; times without
 * data are gaps in the line. Exact charts come from the data files on a PC or the server. The card thread reads the
 * files (implab_storage_read_start()) one after another while the screen keeps running; the chart and the
 * series are in the memory the screens share (ui_screen_mem, request ui_read), so a screen left during a
 * reading leaves nothing behind and the series take nothing from the LVGL pool. 1 h is read again every minute. The uptime is a counter, not a
 * measurement: no chart. The reading and the range chosen are kept while the same node is shown.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/clock.h>
#include <implab/nodes.h>
#include <implab/storage.h>
#include <implab/value.h>

#include "../ui_internal.h"

#define REFRESH_1H_S 60
#define NO_CARD      "No card: the charts are on the SD card"

enum { S_AVG, S_MIN, S_MAX, S_ABOVE, S_BELOW, S_COUNT };

#define ONE_ROW_MAX   3 /* readings that share the row with the ranges */
#define SHORT_MAX     8

static const char *const ranges[] = {"1 h", "24 h", "7 d", ""};

/* The readings of the node that have a chart (by their place in its list). */
static uint8_t chartable[IMPLAB_IMPTALK_MAX_VALUES];
static uint8_t chartable_n;
static char short_names[IMPLAB_IMPTALK_MAX_VALUES][SHORT_MAX];
static const char *quantity_map[IMPLAB_IMPTALK_MAX_VALUES + 1];
static uint16_t chart_node; /* the node the choice below is kept for */

/* In the memory the screens share (ui_internal.h). */
struct chart_mem {
	struct implab_chart chart;                          /* filled in the card thread while a reading runs */
	int32_t series[S_COUNT][IMPLAB_CHART_POINTS_MAX]; /* shown by LVGL (external arrays: nothing in its pool) */
};
BUILD_ASSERT(S_COUNT == UI_CHART_SERIES);
BUILD_ASSERT(sizeof(struct chart_mem) <= sizeof(ui_screen_mem));
static struct chart_mem *const m = (struct chart_mem *)ui_screen_mem;
static char path[40];
static void update(void);
static lv_chart_series_t *chart_series[S_COUNT];
static bool attached; /* the series use m->series (only once the reading of the screen before is done) */

static uint8_t quantity; /* the place in the node's list */
static uint8_t range;
static bool want_read;   /* a new reading (the last one may still run) */
static bool reading;     /* the files of the chart are being read */
static int64_t read_at;
static lv_obj_t *chart_obj;
static lv_obj_t *status_label;
static lv_obj_t *hi_label;
static lv_obj_t *lo_label;
static lv_obj_t *info_label;

/* The colour of a kind of reading (CONFIG_IMPLAB_UI_CHART_COLOR_*). */
static lv_color_t color_of(const char *q)
{
	uint32_t c = CONFIG_IMPLAB_UI_CHART_COLOR_OTHER;

	if (strcmp(q, "temperature") == 0) {
		c = CONFIG_IMPLAB_UI_CHART_COLOR_TEMPERATURE;
	} else if (strcmp(q, "relative_humidity") == 0) {
		c = CONFIG_IMPLAB_UI_CHART_COLOR_HUMIDITY;
	} else if (strcmp(q, "mcu_temperature") == 0) {
		c = CONFIG_IMPLAB_UI_CHART_COLOR_MCU;
	} else if (strcmp(q, "pressure") == 0) {
		c = CONFIG_IMPLAB_UI_CHART_COLOR_PRESSURE;
	}
	return lv_color_hex(c);
}

bool ui_chart_has_chart(const char *q)
{
	return strcmp(q, "uptime") != 0;
}

static int32_t avg_of(int64_t sum, uint32_t count)
{
	return (int32_t)((sum + (sum >= 0 ? 1 : -1) * (int64_t)(count / 2)) / (int64_t)count);
}

void ui_chart_fill(const struct implab_chart *c, const struct implab_warning_rule *rule, struct ui_chart_view *v)
{
	int64_t sum = 0;
	bool first = true;

	memset(v, 0, sizeof(*v));
	for (uint16_t i = 0; i < IMPLAB_CHART_POINTS_MAX; i++) {
		const struct implab_chart_point *p = &c->p[i];
		bool have = i < c->points && p->count > 0;

		m->series[S_AVG][i] = have ? avg_of(p->sum, p->count) : LV_CHART_POINT_NONE;
		m->series[S_MIN][i] = have ? p->min : LV_CHART_POINT_NONE;
		m->series[S_MAX][i] = have ? p->max : LV_CHART_POINT_NONE;
		if (!have) {
			continue;
		}
		/* A point without neighbours draws no line: the chart shows dots then. */
		if ((i == 0 || c->p[i - 1].count == 0) && (i + 1 >= c->points || c->p[i + 1].count == 0)) {
			v->isolated = true;
		}
		v->min = first ? p->min : MIN(v->min, p->min);
		v->max = first ? p->max : MAX(v->max, p->max);
		first = false;
		v->count += p->count;
		sum += p->sum;
	}
	if (v->count > 0) {
		v->avg = avg_of(sum, v->count);
	}
	/* The scale: the data and the thresholds that are on, with a little room. */
	int32_t lo = v->min, hi = v->max;
	bool any = v->count > 0;

	if (rule != NULL && rule->above_on) {
		lo = any ? MIN(lo, rule->above) : rule->above;
		hi = any ? MAX(hi, rule->above) : rule->above;
		any = true;
	}
	if (rule != NULL && rule->below_on) {
		lo = any ? MIN(lo, rule->below) : rule->below;
		hi = any ? MAX(hi, rule->below) : rule->below;
		any = true;
	}
	int32_t pad = MAX((hi - lo) / 10, 1);

	v->lo = lo - pad;
	v->hi = hi + pad;
	for (uint16_t i = 0; i < IMPLAB_CHART_POINTS_MAX; i++) {
		m->series[S_ABOVE][i] = rule != NULL && rule->above_on && i < c->points ? rule->above : LV_CHART_POINT_NONE;
		m->series[S_BELOW][i] = rule != NULL && rule->below_on && i < c->points ? rule->below : LV_CHART_POINT_NONE;
	}
}

/* "11-25 12:31" */
static void local_text(int64_t local_s, char *buf, size_t size)
{
	struct implab_datetime t;

	implab_datetime_from_seconds(local_s, &t);
	snprintf(buf, size, "%02u-%02u %02u:%02u", t.month, t.day, t.hour, t.minute);
}

/* "23.6 C": a value of this chart with its unit. */
static void value_text(const char *q, int32_t value, uint8_t decimals, char *buf, size_t size)
{
	implab_value_format(value, decimals, buf, size);
	strncat(buf, implab_quantity_unit(q), size - strlen(buf) - 1);
}

static void show(void)
{
	struct implab_node node;
	struct implab_node_warnings w;
	struct ui_chart_view v;
	const struct implab_warning_rule *rule = NULL;
	char a[24], b[24], c[24], text[160];

	if (implab_nodes_get(ui_node_selected(), &node) != 0 || quantity >= node.count) {
		return;
	}
	if (implab_nodes_warnings_get(ui_node_selected(), &w) == 0) {
		rule = &w.rules[quantity];
	}
	uint8_t dec = m->chart.any ? m->chart.decimals : node.quantities[quantity].decimals;
	const char *q = node.quantities[quantity].name;

	ui_chart_fill(&m->chart, rule, &v);
	if (!attached) {
		for (int s = 0; s < S_COUNT; s++) {
			if (chart_series[s] != NULL) {
				lv_chart_set_series_ext_y_array(chart_obj, chart_series[s], m->series[s]);
			}
		}
		attached = true;
	}
	lv_chart_set_point_count(chart_obj, m->chart.points);
	lv_chart_set_axis_range(chart_obj, LV_CHART_AXIS_PRIMARY_Y, v.lo, v.hi);
	lv_obj_set_style_size(chart_obj, v.isolated ? 4 : 0, 0, LV_PART_INDICATOR);
	lv_chart_refresh(chart_obj);
	bool scale = v.count > 0 || (rule != NULL && (rule->above_on || rule->below_on));

	implab_value_format(v.hi, dec, a, sizeof(a));
	lv_label_set_text(hi_label, scale ? a : "");
	implab_value_format(v.lo, dec, a, sizeof(a));
	lv_label_set_text(lo_label, scale ? a : "");

	local_text(m->chart.local_s, a, sizeof(a));
	local_text(m->chart.local_s + (int64_t)m->chart.points * m->chart.step_s, b, sizeof(b));
	if (v.count == 0) {
		snprintf(text, sizeof(text), "%s - %s\nNo data in this time", a, b);
	} else {
		char lo[24], avg[24], hi[24];

		value_text(q, v.min, dec, lo, sizeof(lo));
		value_text(q, v.avg, dec, avg, sizeof(avg));
		value_text(q, v.max, dec, hi, sizeof(hi));
		snprintf(c, sizeof(c), "%s", strchr(b, ' ') != NULL && strncmp(a, b, 5) == 0 ? strchr(b, ' ') + 1 : b);
		snprintf(text, sizeof(text), "%s - %s\nmin %s  avg %s  max %s", a, c, lo, avg, hi);
	}
	lv_label_set_text(info_label, text);
	lv_label_set_text(status_label, "");
}

/* Start the reading of the next file of the chart. @return false when there is none. */
static bool next_file(void)
{
	if (!IS_ENABLED(CONFIG_IMPLAB_STORAGE_CARD) || !implab_chart_next_file(&m->chart, path, sizeof(path))) {
		return false;
	}
	ui_read.path = path;
	ui_read.line = implab_chart_line;
	ui_read.user = &m->chart;
	ui_read.pos = -1;
	return implab_storage_read_start(&ui_read) == 0;
}

static void start_if_wanted(void)
{
	struct implab_node node;
	struct implab_datetime now;

	if (!want_read || !implab_storage_read_done(&ui_read)) {
		return; /* nothing to do, or the last reading still runs (it writes the chart) */
	}
	want_read = false;
	if (implab_nodes_get(ui_node_selected(), &node) != 0 || quantity >= node.count) {
		lv_label_set_text(status_label, "This reading is not known");
		return;
	}
	if (!IS_ENABLED(CONFIG_IMPLAB_STORAGE_CARD)) {
		lv_label_set_text(status_label, NO_CARD); /* a build without the card (the screen test) */
		return;
	}
	if (!implab_clock_is_set() || implab_clock_get(&now) != 0 || !now.zoned) {
		lv_label_set_text(status_label, "Set the time first");
		return;
	}
	const struct implab_node_quantity *nq = &node.quantities[quantity];

	implab_chart_begin(&m->chart, node.id, nq->sensor_name, nq->name, range, &now);
	read_at = k_uptime_get();
	reading = next_file();
	if (reading) {
		lv_label_set_text(status_label, "Reading the card...");
	}
}

static void update(void)
{
	if (chart_obj == NULL) {
		return;
	}
	if (!reading && range == IMPLAB_CHART_1H && read_at != 0 && k_uptime_get() - read_at >= REFRESH_1H_S * 1000) {
		want_read = true; /* the newest minutes */
	}
	start_if_wanted();
	if (!reading || !implab_storage_read_done(&ui_read)) {
		return; /* waiting for the card thread */
	}
	if (ui_read.result == -ENODEV) {
		reading = false;
		read_at = 0; /* nothing to refresh */
		lv_label_set_text(status_label, NO_CARD);
		return;
	}
	if (ui_read.result < 0 && ui_read.result != -ENOENT) {
		reading = false;
		lv_label_set_text_fmt(status_label, LV_SYMBOL_WARNING " Card error %d", ui_read.result);
		return;
	}
	/* A file read (or missing: no data that day, or a day without summaries): the next older one. */
	if (ui_read.result == -ENOENT && IS_ENABLED(CONFIG_IMPLAB_STORAGE_CARD)) {
		implab_chart_missing(&m->chart); /* the card thread is done with the chart */
	}
	if (!m->chart.done && next_file()) {
		return;
	}
	reading = false;
	show();
}

static void on_quantity(lv_event_t *e)
{
	uint32_t i = lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e));

	if (i < chartable_n && chartable[i] != quantity) {
		quantity = chartable[i];
		ui_show_later(UI_SCREEN_NODE_CHART); /* built again: its title and colours */
	}
}

static lv_obj_t *choice(lv_obj_t *parent, const char *const *map, uint32_t checked, lv_event_cb_t cb)
{
	lv_obj_t *m = lv_buttonmatrix_create(parent);

	lv_buttonmatrix_set_map(m, map);
	lv_buttonmatrix_set_button_ctrl_all(m, LV_BUTTONMATRIX_CTRL_CHECKABLE);
	lv_buttonmatrix_set_one_checked(m, true);
	lv_buttonmatrix_set_button_ctrl(m, checked, LV_BUTTONMATRIX_CTRL_CHECKED);
	lv_obj_set_height(m, 44);
	lv_obj_set_flex_grow(m, 1);
	lv_obj_add_event_cb(m, cb, LV_EVENT_VALUE_CHANGED, NULL);
	return m;
}

static void on_range(lv_event_t *e)
{
	range = (uint8_t)MIN(lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e)), IMPLAB_CHART_7D);
	want_read = true;
	update(); /* at once, not at the next second */
}

static lv_obj_t *corner_label(lv_obj_t *parent, lv_align_t align)
{
	lv_obj_t *label = lv_label_create(parent);

	lv_label_set_text(label, "");
	lv_obj_align(label, align, 0, 0);
	return label;
}

static void create(lv_obj_t *scr)
{
	struct implab_node node;
	char title[IMPLAB_NODE_NAME_MAX + IMPLAB_RECORD_NAME_MAX + 4] = "Chart";
	uint32_t checked = 0;
	bool known = implab_nodes_get(ui_node_selected(), &node) == 0;

	chart_obj = NULL;
	reading = false;
	read_at = 0;
	/* Another node: its first reading, 1 h. */
	if (!known || node.id != chart_node) {
		chart_node = known ? node.id : 0;
		quantity = UINT8_MAX;
		range = IMPLAB_CHART_1H;
	}
	chartable_n = 0;
	for (uint8_t q = 0; known && q < node.count; q++) {
		if (ui_chart_has_chart(node.quantities[q].name)) {
			implab_quantity_short(node.quantities[q].name, short_names[chartable_n], SHORT_MAX);
			quantity_map[chartable_n] = short_names[chartable_n];
			chartable[chartable_n++] = q;
		}
	}
	quantity_map[chartable_n] = "";
	bool found = false;

	for (uint8_t i = 0; i < chartable_n; i++) {
		if (chartable[i] == quantity) {
			checked = i;
			found = true;
		}
	}
	if (!found) {
		quantity = chartable_n > 0 ? chartable[0] : UINT8_MAX; /* none: "not known" below */
	}
	if (quantity != UINT8_MAX) {
		char name[IMPLAB_RECORD_NAME_MAX + 1];

		implab_quantity_name(node.quantities[quantity].name, name, sizeof(name));
		snprintf(title, sizeof(title), "%s: %s", node.name, name);
	}
	ui_status_bar(scr, title, UI_SCREEN_NODE);
	lv_obj_t *area = ui_content(scr);

	lv_obj_set_flex_flow(area, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scrollable(area, false);
	/* [readings] [ranges] in one row, or in two with more readings. */
	lv_obj_t *top = chartable_n > ONE_ROW_MAX ? ui_column(area) : ui_row(area);

	if (chartable_n > 0) {
		lv_obj_t *qm = choice(top, quantity_map, checked, on_quantity);

		if (chartable_n > ONE_ROW_MAX) {
			lv_obj_set_width(qm, LV_PCT(100));
		}
	}
	lv_obj_t *rm = choice(top, ranges, range, on_range);

	if (chartable_n > ONE_ROW_MAX) {
		lv_obj_set_width(rm, LV_PCT(100));
	}
	lv_color_t line = quantity != UINT8_MAX ? color_of(node.quantities[quantity].name)
					       : lv_color_hex(CONFIG_IMPLAB_UI_CHART_COLOR_OTHER);

	/*
	 * The series get their arrays in the shared memory when the first data is shown (show()): until then the
	 * reading of the screen before may still write into it. The 2 points LVGL gives each new series meanwhile
	 * are freed then.
	 */
	lv_obj_t *ch = lv_chart_create(area);

	lv_obj_set_width(ch, LV_PCT(100));
	lv_obj_set_flex_grow(ch, 1);
	lv_chart_set_type(ch, LV_CHART_TYPE_LINE);
	lv_chart_set_point_count(ch, 2);
	lv_chart_set_div_line_count(ch, 3, 0);
	lv_obj_set_style_line_width(ch, 2, LV_PART_ITEMS);
	lv_obj_set_style_size(ch, 0, 0, LV_PART_INDICATOR);
	const lv_color_t colors[S_COUNT] = {
		[S_AVG] = line,
		[S_MIN] = lv_color_mix(line, lv_color_white(), 110), /* lighter: 110/255 of the colour */
		[S_MAX] = lv_color_mix(line, lv_color_white(), 110),
		[S_ABOVE] = lv_color_hex(CONFIG_IMPLAB_UI_CHART_COLOR_THRESHOLD),
		[S_BELOW] = lv_color_hex(CONFIG_IMPLAB_UI_CHART_COLOR_THRESHOLD),
	};

	/* LVGL draws the last added first: the average added first is on top. */
	attached = false;
	for (int s = 0; s < S_COUNT; s++) {
		chart_series[s] = lv_chart_add_series(ch, colors[s], LV_CHART_AXIS_PRIMARY_Y);
	}
	hi_label = corner_label(ch, LV_ALIGN_TOP_LEFT);
	lo_label = corner_label(ch, LV_ALIGN_BOTTOM_LEFT);
	status_label = corner_label(ch, LV_ALIGN_CENTER);
	lv_label_set_text(status_label, "Reading the card...");

	info_label = lv_label_create(area);
	lv_obj_set_width(info_label, LV_PCT(100));
	lv_label_set_text(info_label, "");
	chart_obj = ch;
	want_read = true;
	update();
}

const struct ui_screen ui_screen_node_chart = {
	.create = create,
	.update = update,
};
