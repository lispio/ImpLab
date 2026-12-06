/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Imp Lab user interface (doc/devices.en.md, "User interface"): nexus screens and navigation.
 *
 * LVGL runs on its own work queue; these functions take the LVGL lock themselves and may be called from
 * any thread except LVGL callbacks. Only one screen exists in memory at a time.
 */

#ifndef IMPLAB_UI_H_
#define IMPLAB_UI_H_

#ifdef __cplusplus
extern "C" {
#endif

/** Device information shown on the Info screen. The strings must stay valid. */
struct implab_ui_info {
	const char *version;
	const char *build;
	const char *hw_id;
};

/**
 * Start LVGL and show the home screen.
 *
 * @retval 0       Success.
 * @retval -ENODEV No display.
 * @retval <0      LVGL start failed.
 */
int implab_ui_init(const struct implab_ui_info *info);

/**
 * Refresh the current screen (clock, status). Call about four times per second, so the seconds of the
 * clock change on time; screens refresh their own content once per second.
 */
void implab_ui_tick(void);

/** Pause drawing (e.g. while the SD card uses the shared SPI bus) and resume it. */
void implab_ui_pause(void);
void implab_ui_resume(void);

/** Log LVGL memory and thread stack usage, if the measurement tools are enabled for the board. */
void implab_ui_log_memory(void);

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_UI_H_ */
