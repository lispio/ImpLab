/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Info screen: nexus name, firmware version and build, hardware identifier, SD card and stored data,
 * uptime.
 */

#include <zephyr/kernel.h>

#include <zephyr/sys/util.h>

#include <implab/config.h>
#include <implab/value.h>
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
#include <implab/storage.h>
#endif

#include "../ui_internal.h"

static lv_obj_t *sd_label;
static lv_obj_t *uptime_label;

static void create(lv_obj_t *scr)
{
	const struct implab_ui_info *info = ui_info();

	ui_status_bar(scr, "Info", UI_SCREEN_SETTINGS_DEVICE);

	lv_obj_t *area = ui_content(scr);

	lv_obj_set_flex_flow(area, LV_FLEX_FLOW_COLUMN);

	lv_obj_t *device = lv_label_create(area);
	char name[IMPLAB_NODE_NAME_MAX + 1];

	implab_config_name(name, sizeof(name));
	lv_label_set_text_fmt(device, "Name       %s\nVersion   %s\nBuild       %s\nhw_id      %s", name,
			      info->version, info->build, info->hw_id);
	sd_label = lv_label_create(area);
	uptime_label = lv_label_create(area);
}

static void update(void)
{
#if defined(CONFIG_IMPLAB_STORAGE_CARD)
	static const char *const state[] = {
		[IMPLAB_CARD_NONE] = "not supported", [IMPLAB_CARD_ABSENT] = "no card",
		[IMPLAB_CARD_OK] = "OK",
		[IMPLAB_CARD_NO_FAT] = "cannot be read: take it out and insert it again;\n"
				       "          if this stays, format it as FAT32 on a computer",
		[IMPLAB_CARD_ERROR] = "cannot be written: take it out and insert it again;\n"
				      "          if this stays, replace the card",
		[IMPLAB_CARD_NEWER] = "from a newer firmware: not written",
	};
	struct implab_storage_status st;

	implab_storage_status(&st);
	if (st.card == IMPLAB_CARD_OK) {
		lv_label_set_text_fmt(sd_label,
				      "SD card   OK, %u MB\nData       %u KB of %u MB\nNext seq  %u, queued %u, lost %u",
				      st.card_mb, (unsigned int)(st.usage.used_bytes / 1024),
				      (unsigned int)(st.usage.limit_bytes >> 20), st.next_seq, st.queued_values,
				      st.lost_values);
	} else {
		lv_label_set_text_fmt(sd_label, "SD card   %s\nQueued    %u, lost %u", state[st.card],
				      st.queued_values, st.lost_values);
	}
#else
	lv_label_set_text(sd_label, "SD card   not supported");
#endif
	char uptime[20];

	implab_value_format_duration((int32_t)MIN(k_uptime_get() / 1000, INT32_MAX), uptime, sizeof(uptime));
	lv_label_set_text_fmt(uptime_label, "Uptime %s", uptime);
}

const struct ui_screen ui_screen_info = {
	.create = create,
	.update = update,
};
