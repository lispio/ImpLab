# SPDX-License-Identifier: GPL-3.0-or-later

zephyr_library()
zephyr_library_sources(record.c storage.c queue.c reader.c summary.c chart.c)
zephyr_library_sources_ifdef(CONFIG_IMPLAB_STORAGE_CARD card.c)
if(CONFIG_IMPLAB_STORAGE_CARD AND CONFIG_IMPLAB_EVENTS)
  zephyr_library_sources(journal.c)
endif()
# FatFs headers (ff.h) for mounting the card
zephyr_library_link_libraries_ifdef(CONFIG_FAT_FILESYSTEM_ELM ELMFAT)
