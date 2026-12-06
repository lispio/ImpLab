# SPDX-License-Identifier: GPL-3.0-or-later

zephyr_library()
zephyr_library_sources(config.c)
zephyr_library_sources_ifdef(CONFIG_IMPLAB_PIN pin.c)
