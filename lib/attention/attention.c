/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The list of what needs attention (include/implab/attention.h), for the screen's Warnings and the local page.
 */

#include <stdio.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <implab/attention.h>
#include <implab/config.h>
#include <implab/errors.h>
#include <implab/nodes.h>
#include <implab/nodes_ble.h>
#include <implab/pin.h>
#include <implab/storage.h> /* the card states, also in a build without the card */
#include <implab/value.h>

/* Entry @p n of the list: kept when it is from @p skip on and there is room. @return the next n. */
static size_t add(struct implab_attention *out, size_t skip, size_t max, size_t n, const struct implab_attention *a)
{
	if (out != NULL && n >= skip && n - skip < max) {
		out[n - skip] = *a;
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

/*
 * The local page is on: always without a screen, else when it is switched on (only in a firmware with it: the setting
 * may be kept from another; the screens' preview on a PC has the screens of the page without the page).
 */
static bool web_on(void)
{
	if (IS_ENABLED(CONFIG_IMPLAB_WEB_ALWAYS_ON)) {
		return true;
	}
	return (IS_ENABLED(CONFIG_IMPLAB_WEB) || IS_ENABLED(CONFIG_IMPLAB_UI_WEB)) && implab_config_web();
}

size_t implab_attention_collect(uint16_t node_id, size_t skip, struct implab_attention *out, size_t max)
{
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];
	size_t known = implab_nodes_list(ids, ARRAY_SIZE(ids));
	size_t n = 0;

	for (int pass = 0; pass < 3; pass++) {
		/* The nexus's own error, first: the card cannot be written, the readings wait in RAM. */
		if (pass == IMPLAB_ATTENTION_ERROR && node_id == 0 && card_is(IMPLAB_CARD_ERROR)) {
			n = add(out, skip, max, n,
				&(struct implab_attention){.type = IMPLAB_ATTENTION_CARD_FAILED, .since_ms = -1});
		}
		/* The nexus's own, after the errors: the local page open to everyone in the network. */
		if (pass == IMPLAB_ATTENTION_THRESHOLD && node_id == 0 && web_on() && !implab_pin_is_set()) {
			n = add(out, skip, max, n, &(struct implab_attention){.type = IMPLAB_ATTENTION_WEB_OPEN, .since_ms = -1});
		}
		/* The nexus's own: back on an older firmware, which may not know every setting. */
		if (pass == IMPLAB_ATTENTION_THRESHOLD && node_id == 0 && implab_config_format_newer()) {
			n = add(out, skip, max, n,
				&(struct implab_attention){.type = IMPLAB_ATTENTION_SETTINGS_NEWER, .since_ms = -1});
		}
		/* The nexus's own: the readings wait in RAM, as without a card. */
		if (pass == IMPLAB_ATTENTION_THRESHOLD && node_id == 0 && card_is(IMPLAB_CARD_NEWER)) {
			n = add(out, skip, max, n,
				&(struct implab_attention){.type = IMPLAB_ATTENTION_CARD_NEWER, .since_ms = -1});
		}
		for (size_t i = 0; i < known; i++) {
			struct implab_node_warnings cfg;

			if ((node_id != 0 && ids[i] != node_id) || implab_nodes_warnings_get(ids[i], &cfg) != 0 ||
			    cfg.offline) {
				continue;
			}
			if (pass == IMPLAB_ATTENTION_ERROR) {
				struct implab_node_error e;

				if (implab_nodes_error_get(ids[i], &e) == 0 && e.code != 0) {
					n = add(out, skip, max, n,
						&(struct implab_attention){.node_id = ids[i], .type = IMPLAB_ATTENTION_ERROR,
									   .code = e.code, .since_ms = e.since_ms});
				}
			} else if (pass == IMPLAB_ATTENTION_THRESHOLD) {
				struct implab_node_warning_active a[2 * IMPLAB_IMPTALK_MAX_VALUES];
				size_t k = implab_nodes_warnings_active(ids[i], a, ARRAY_SIZE(a));

				for (size_t j = 0; j < k; j++) {
					n = add(out, skip, max, n,
						&(struct implab_attention){.node_id = ids[i], .type = IMPLAB_ATTENTION_THRESHOLD,
									   .quantity = a[j].quantity, .kind = a[j].kind,
									   .since_ms = a[j].since_ms});
				}
			} else {
				struct implab_node_last last;
				bool have = implab_nodes_ble_last(ids[i], &last) == 0;
				/* Not heard since the nexus started: only once it had time to send. */
				bool silent = have ? !implab_nodes_ble_is_active(ids[i])
						   : k_uptime_get() > (int64_t)implab_nodes_silent_ms(ids[i]);

				if (silent) {
					n = add(out, skip, max, n,
						&(struct implab_attention){.node_id = ids[i], .type = IMPLAB_ATTENTION_NO_DATA,
									   .since_ms = have ? last.uptime_ms : -1});
				}
			}
		}
	}
	return out != NULL ? MIN(n - MIN(n, skip), max) : n;
}

void implab_attention_text(const struct implab_attention *a, char *buf, size_t size)
{
	struct implab_node node;
	struct implab_node_warnings cfg;

	switch (a->type) {
	case IMPLAB_ATTENTION_ERROR:
		snprintf(buf, size, IMPLAB_CODE_FMT " %s", IMPLAB_CODE_ARG(a->code), implab_error_text(a->code));
		return;
	case IMPLAB_ATTENTION_NO_DATA:
		snprintf(buf, size, "no data");
		return;
	case IMPLAB_ATTENTION_WEB_OPEN:
		snprintf(buf, size, "Web page without PIN: open to the network");
		return;
	case IMPLAB_ATTENTION_SETTINGS_NEWER:
		snprintf(buf, size, "Settings from a newer firmware");
		return;
	case IMPLAB_ATTENTION_CARD_NEWER:
		snprintf(buf, size, "SD card from a newer firmware: not written");
		return;
	case IMPLAB_ATTENTION_CARD_FAILED:
		snprintf(buf, size, IMPLAB_CODE_FMT " %s", IMPLAB_CODE_ARG(IMPLAB_ERROR_CARD_FAILED),
			 implab_error_text(IMPLAB_ERROR_CARD_FAILED));
		return;
	default:
		break;
	}
	if (implab_nodes_get(a->node_id, &node) != 0 || implab_nodes_warnings_get(a->node_id, &cfg) != 0 ||
	    a->quantity >= node.count) {
		buf[0] = '\0';
		return;
	}
	const struct implab_node_quantity *q = &node.quantities[a->quantity];
	const struct implab_warning_rule *r = &cfg.rules[a->quantity];
	char name[IMPLAB_RECORD_NAME_MAX + 1];
	char limit[16];

	implab_quantity_name(q->name, name, sizeof(name));
	implab_value_format(a->kind == IMPLAB_WARNING_ABOVE ? r->above : r->below, q->decimals, limit, sizeof(limit));
	snprintf(buf, size, "%s %s %s%s", name, a->kind == IMPLAB_WARNING_ABOVE ? "> max" : "< min", limit,
		 implab_quantity_unit(q->name));
}
