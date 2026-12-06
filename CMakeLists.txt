# SPDX-License-Identifier: GPL-3.0-or-later
# Imp Lab Zephyr module (see zephyr/module.yml).

zephyr_include_directories(include)
add_subdirectory(lib)
add_subdirectory_ifdef(CONFIG_IMPLAB_UI ui)
