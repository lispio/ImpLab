# SPDX-License-Identifier: GPL-3.0-or-later

zephyr_library()
zephyr_library_sources(imptalk.c)
# The BLE entry (include/implab/imptalk_ble.h): plain bytes, no Bluetooth needed, so it is tested on native_sim too.
zephyr_library_sources(imptalk_ble.c)
