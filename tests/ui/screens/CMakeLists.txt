# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.20.0)
# Same screen and LVGL configuration as the nexus application, plus the test settings.
set(CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/../../../app/nexus/prj.conf;${CMAKE_CURRENT_LIST_DIR}/prj.conf")
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(implab_test_ui_screens)

target_sources(app PRIVATE src/main.c)
# Internal screen interface (ui_show, screen ids)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../../ui)
