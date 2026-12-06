# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(implab_nexus)

target_sources(app PRIVATE src/main.c)
target_sources_ifdef(CONFIG_IMPLAB_BUDGET_PROBE app PRIVATE src/budget_probe.c)
target_sources_ifdef(CONFIG_IMPLAB_TLS_PROBE app PRIVATE src/tls_probe.c)

# Build identifier from git, refreshed on every build (scripts/build_id.cmake).
set(IMPLAB_BUILD_ID_H ${CMAKE_CURRENT_BINARY_DIR}/include/implab_build_id.h)
add_custom_target(implab_build_id
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${IMPLAB_BUILD_ID_H}
          -DPREFIX=nexus -P ${CMAKE_CURRENT_SOURCE_DIR}/../../scripts/build_id.cmake
  BYPRODUCTS ${IMPLAB_BUILD_ID_H})
add_dependencies(app implab_build_id)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/include)
