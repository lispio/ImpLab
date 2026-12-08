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
 * Offline nodes (switched off on purpose) have no warnings.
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
#define MOST 32 /* warnings looked at for the pages */

static size_t add(struct ui_warning *out, size_t max, size_t n, const struct ui_warning *w)
{
	if (out != NULL && n < max) {
		out[n] = *w;
	}
	return n + 1;
}

static bool card_is(enum implab_card_state state)
{
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
	struct implab_storage_status st;

	implab_storage_status(&st);
	return st.card == state;
#else
	ARG_UNUSED(state);
	return false;
#endif
}

size_t ui_warnings_collect(uint16_t node_id, struct ui_warning *out, size_t max)
{
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t n = 0;

	for (int pass = 0; pass < 3; pass++) {
		/* The nexus's own error, first: the card cannot be written, the readings wait in RAM. */
		if (pass == UI_WARNING_ERROR && node_id == 0 && card_is(IMPLAB_CARD_ERROR)) {
			n = add(out, max, n,
				&(struct ui_warning){.node_id = 0, .type = UI_WARNING_CARD_FAILED, .since_ms = -1});
		}
		/* The nexus's own, after the errors: the local page open to everyone in the network (only in a
		 * firmware with it: the setting may be kept from another). */
		if (pass == UI_WARNING_THRESHOLD && node_id == 0 && IS_ENABLED(CONFIG_IMPLAB_UI_WEB) &&
		    implab_config_web() && !implab_pin_is_set()) {
			n = add(out, max, n, &(struct ui_warning){.node_id = 0, .type = UI_WARNING_WEB_OPEN, .since_ms = -1});
		}
		/* The nexus's own: back on an older firmware, which may not know every setting. */
		if (pass == UI_WARNING_THRESHOLD && node_id == 0 && implab_config_format_newer()) {
			n = add(out, max, n,
				&(struct ui_warning){.node_id = 0, .type = UI_WARNING_SETTINGS_NEWER, .since_ms = -1});
		}
		/* The nexus's own: the readings wait in RAM, as without a card. */
		if (pass == UI_WARNING_THRESHOLD && node_id == 0 && card_is(IMPLAB_CARD_NEWER)) {
			n = add(out, max, n,
				&(struct ui_warning){.node_id = 0, .type = UI_WARNING_CARD_NEWER, .since_ms = -1});
		}
		for (size_t i = 0; i < known; i++) {
			struct implab_node_warnings cfg;

			if ((node_id != 0 && ids[i] != node_id) || implab_nodes_warnings_get(ids[i], &cfg) != 0 ||
			    cfg.offline) {
				continue;
			}
			if (pass == UI_WARNING_ERROR) {
				struct implab_node_error e;

				if (implab_nodes_error_get(ids[i], &e) == 0 && e.code != 0) {
					n = add(out, max, n,
						&(struct ui_warning){.node_id = ids[i], .type = UI_WARNING_ERROR, .code = e.code,
								     .since_ms = e.since_ms});
				}
			} else if (pass == UI_WARNING_THRESHOLD) {
				struct implab_node_warning_active a[2 * IMPLAB_IMPTALK_MAX_VALUES];
				size_t k = implab_nodes_warnings_active(ids[i], a, ARRAY_SIZE(a));

				for (size_t j = 0; j < k; j++) {
					n = add(out, max, n,
						&(struct ui_warning){.node_id = ids[i], .type = UI_WARNING_THRESHOLD,
								     .quantity = a[j].quantity, .kind = a[j].kind,
								     .since_ms = a[j].since_ms});
				}
			} else if (pass == UI_WARNING_NO_DATA) {
				struct implab_node_last last;
				bool have = implab_nodes_ble_last(ids[i], &last) == 0;
				/* Not heard since the nexus started: only once it had time to send. */
				bool silent = have ? !implab_nodes_ble_is_active(ids[i])
						   : k_uptime_get() > (int64_t)implab_nodes_silent_ms(ids[i]);

				if (silent) {
					n = add(out, max, n,
						&(struct ui_warning){.node_id = ids[i], .type = UI_WARNING_NO_DATA,
								     .since_ms = have ? last.uptime_ms : -1});
				}
			}
		}
	}
	return out != NULL ? MIN(n, max) : n;
}

void ui_warning_text(const struct ui_warning *w, char *buf, size_t size)
{
	struct implab_node node;
	struct implab_node_warnings cfg;

	if (w->type == UI_WARNING_ERROR) {
		snprintf(buf, size, IMPLAB_CODE_FMT " %s", IMPLAB_CODE_ARG(w->code), implab_error_text(w->code));
		return;
	}
	if (w->type == UI_WARNING_NO_DATA) {
		snprintf(buf, size, "no data");
		return;
	}
	if (w->type == UI_WARNING_WEB_OPEN) {
		snprintf(buf, size, "Web page without PIN: open to the network");
		return;
	}
	if (w->type == UI_WARNING_SETTINGS_NEWER) {
		snprintf(buf, size, "Settings from a newer firmware");
		return;
	}
	if (w->type == UI_WARNING_CARD_NEWER) {
		snprintf(buf, size, "SD card from a newer firmware: not written");
		return;
	}
	if (w->type == UI_WARNING_CARD_FAILED) {
		snprintf(buf, size, IMPLAB_CODE_FMT " %s", IMPLAB_CODE_ARG(IMPLAB_ERROR_CARD_FAILED),
			 implab_error_text(IMPLAB_ERROR_CARD_FAILED));
		return;
	}
	if (implab_nodes_get(w->node_id, &node) != 0 || implab_nodes_warnings_get(w->node_id, &cfg) != 0 ||
	    w->quantity >= node.count) {
		buf[0] = '\0';
		return;
	}
	const struct implab_node_quantity *q = &node.quantities[w->quantity];
	const struct implab_warning_rule *r = &cfg.rules[w->quantity];
	char name[IMPLAB_RECORD_NAME_MAX + 1];
	char limit[16];

	implab_quantity_name(q->name, name, sizeof(name));
	implab_value_format(w->kind == IMPLAB_WARNING_ABOVE ? r->above : r->below, q->decimals, limit, sizeof(limit));
	snprintf(buf, size, "%s %s %s%s", name, w->kind == IMPLAB_WARNING_ABOVE ? "> max" : "< min", limit,
		 implab_quantity_unit(q->name));
}

/* ---- the screen ---- */

static size_t shown;
static size_t page;
static struct ui_warning rows[ROWS];

static void on_row(lv_event_t *e)
{
	uintptr_t i = (uintptr_t)lv_event_get_user_data(e);

	if (i >= shown) {
		return; /* the list changed meanwhile: the screen is built again */
	}
	const struct ui_warning *w = &rows[i];

	if (w->type == UI_WARNING_WEB_OPEN) {
		ui_show_later(UI_SCREEN_WEB); /* the nexus's own: the local page */
	} else if (w->type == UI_WARNING_SETTINGS_NEWER || w->type == UI_WARNING_CARD_NEWER ||
		   w->type == UI_WARNING_CARD_FAILED) {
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

/* This page of the warnings into rows[]. @return the number of pages. */
static size_t load_page(void)
{
	static struct ui_warning all[MOST];
	size_t n = ui_warnings_collect(0, all, ARRAY_SIZE(all));
	size_t pages = MAX((size_t)1, (n + ROWS - 1) / ROWS);

	page = MIN(page, pages - 1);
	shown = MIN((size_t)ROWS, n - MIN(n, page * ROWS));
	memcpy(rows, &all[page * ROWS], shown * sizeof(rows[0]));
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

		ui_warning_text(&rows[i], what, sizeof(what));
		if (rows[i].node_id == 0) {
			snprintf(text, sizeof(text), "%s", what); /* the nexus's own */
			when[0] = '\0';
		} else if (implab_nodes_get(rows[i].node_id, &node) != 0) {
			continue;
		} else {
			snprintf(text, sizeof(text), "%s: %s", node.name, what);
			when_text(rows[i].since_ms, rows[i].type == UI_WARNING_NO_DATA ? "last" : "since", when,
				  sizeof(when));
		}
		lv_obj_t *value = ui_action_row(area, text, on_row, (void *)(uintptr_t)i);

		lv_label_set_text(value, when);
	}
}

/* The page is built again when it changes (a warning began or ended). */
static void update(void)
{
	struct ui_warning before[ROWS];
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
