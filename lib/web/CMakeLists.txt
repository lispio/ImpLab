# SPDX-License-Identifier: GPL-3.0-or-later

zephyr_library()
zephyr_library_sources_ifdef(CONFIG_IMPLAB_WEBCERT webcert.c)
zephyr_library_sources_ifdef(CONFIG_IMPLAB_WEB_SESSION session.c)
zephyr_library_sources_ifdef(CONFIG_IMPLAB_WEB_FILES files.c)
if(CONFIG_IMPLAB_WEB)
  zephyr_library_sources(web.c)
  # The page (page.html) built into the firmware as it is: web.c includes it as bytes.
  generate_inc_file_for_target(${ZEPHYR_CURRENT_LIBRARY} ${CMAKE_CURRENT_SOURCE_DIR}/page.html
    ${ZEPHYR_BINARY_DIR}/include/generated/implab_web_page.html.inc)
  zephyr_library_sources_ifdef(CONFIG_IMPLAB_WEB_FILES api.c)
  # The page's resources: an iterable section of the HTTP server.
  zephyr_linker_sources(SECTIONS sections-rom.ld)
  zephyr_linker_section(NAME http_resource_desc_implab_web_service KVMA RAM_REGION GROUP RODATA_REGION)
endif()
