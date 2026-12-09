/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What needs attention now (doc/devices.md, "Warnings"), from the status bar's warning icon: one row per
 * warning, errors first, e.g.
 *
 *   Cellar: E1201 read error                 since 12:18:48  >
 *   Cellar: Temperature > 25.0 °C (25.31)     since 12:30:01  >
 *   Attic: no data                            last 11:02:10   >
 *
 * Up to ROWS warnings per page; with more, the page buttons (< >) are at the top. Touching a row opens the node
 * (the nexus's own, the local page without a PIN, opens the Web page screen). Nothing is set here: the warnings
 * of a node are set in its Node settings.
 * Offline nodes (switched off on purpose) have no warnings. The list itself: include/implab/attention.h (the same on
 * the local page).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/clock.h>
#include <implab/config.h>
#include <implab/errors.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>
#include <implab/pin.h>
#include <implab/storage.h> /* the card states, also in a build without the card */
#include <implab/value.h>

#include "../ui_internal.h"

#define ROWS 7 /* per page (memory); more in pages, the status bar counts all */

/* ---- the screen ---- */

static size_t shown;
static size_t page;
static struct implab_attention rows[ROWS];

static void on_row(lv_event_t *e)
{
	uintptr_t i = (uintptr_t)lv_event_get_user_data(e);

	if (i >= shown) {
		return; /* the list changed meanwhile: the screen is built again */
	}
	const struct implab_attention *w = &rows[i];

	if (w->type == IMPLAB_ATTENTION_WEB_OPEN) {
		ui_show_later(UI_SCREEN_WEB); /* the nexus's own: the local page */
	} else if (w->type == IMPLAB_ATTENTION_SETTINGS_NEWER || w->type == IMPLAB_ATTENTION_CARD_NEWER ||
		   w->type == IMPLAB_ATTENTION_CARD_FAILED) {
		ui_show_later(UI_SCREEN_INFO); /* the nexus's own: the firmware version, the card */
	} else {
		ui_node_select(w->node_id);
		ui_show_later(UI_SCREEN_NODE);
	}
}

static void on_page(lv_event_t *e)
{
	page = (size_t)((int)page + (int)(intptr_t)lv_event_get_user_data(e));
	ui_show_later(UI_SCREEN_WARNINGS);
}

static void when_text(int64_t uptime_ms, const char *word, char *buf, size_t size)
{
	struct implab_datetime dt;

	if (uptime_ms < 0) {
		snprintf(buf, size, "none since start");
	} else if (implab_clock_at_uptime(uptime_ms, &dt, NULL)) {
		snprintf(buf, size, "%s %02u:%02u:%02u", word, dt.hour, dt.minute, dt.second);
	} else {
		snprintf(buf, size, "%s %u s ago", word, (unsigned int)((k_uptime_get() - uptime_ms) / 1000));
	}
}

static void page_button(lv_obj_t *parent, const char *symbol, int step, bool enabled)
{
	lv_obj_set_state(ui_button(parent, symbol, 60, UI_TOUCH_MIN, on_page, (void *)(intptr_t)step), LV_STATE_DISABLED,
			 !enabled);
}

/* This page of the warnings into rows[] (only this page in memory). @return the number of pages. */
static size_t load_page(void)
{
	size_t n = implab_attention_collect(0, 0, NULL, 0);
	size_t pages = MAX((size_t)1, (n + ROWS - 1) / ROWS);

	page = MIN(page, pages - 1);
	shown = implab_attention_collect(0, page * ROWS, rows, ROWS);
	return pages;
}

static void create(lv_obj_t *scr)
{
	ui_status_bar(scr, "Warnings", UI_SCREEN_HOME);
	lv_obj_t *area = ui_content(scr);
	size_t pages = load_page();

	if (shown == 0) {
		lv_label_set_text(lv_label_create(area), "No warnings");
		return;
	}
	/* The pages first, so they are seen without scrolling. */
	if (pages > 1) {
		lv_obj_t *nav = ui_row(area);

		lv_obj_set_flex_align(nav, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		page_button(nav, LV_SYMBOL_LEFT, -1, page > 0);
		lv_label_set_text_fmt(lv_label_create(nav), "Page %u/%u", (unsigned int)page + 1, (unsigned int)pages);
		page_button(nav, LV_SYMBOL_RIGHT, 1, page + 1 < pages);
	}
	for (size_t i = 0; i < shown; i++) {
		struct implab_node node;
		char what[48];
		char text[IMPLAB_NODE_NAME_MAX + 52];
		char when[24];

		implab_attention_text(&rows[i], what, sizeof(what));
		if (rows[i].node_id == 0) {
			snprintf(text, sizeof(text), "%s", what); /* the nexus's own */
			when[0] = '\0';
		} else if (implab_nodes_get(rows[i].node_id, &node) != 0) {
			continue;
		} else {
			snprintf(text, sizeof(text), "%s: %s", node.name, what);
			when_text(rows[i].since_ms, rows[i].type == IMPLAB_ATTENTION_NO_DATA ? "last" : "since", when,
				  sizeof(when));
		}
		lv_obj_t *value = ui_action_row(area, text, on_row, (void *)(uintptr_t)i);

		lv_label_set_text(value, when);
	}
}

/* The page is built again when it changes (a warning began or ended). */
static void update(void)
{
	struct implab_attention before[ROWS];
	size_t was = shown;

	memcpy(before, rows, sizeof(before));
	load_page();
	bool same = shown == was;

	for (size_t i = 0; i < shown && same; i++) {
		same = before[i].node_id == rows[i].node_id && before[i].type == rows[i].type &&
		       before[i].quantity == rows[i].quantity && before[i].kind == rows[i].kind &&
		       before[i].code == rows[i].code && before[i].since_ms == rows[i].since_ms;
	}
	if (!same) {
		ui_show_later(UI_SCREEN_WARNINGS);
	}
}

const struct ui_screen ui_screen_warnings = {
	.create = create,
	.update = update,
};
