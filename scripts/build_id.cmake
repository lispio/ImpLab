# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build identifier from git (doc/firmware.md, "Numer wersji firmware").
# Run on every build: cmake -DSRC=<source dir> -DOUT=<header> -DPREFIX=<part> -P build_id.cmake
#
# PREFIX is the part whose release tags count: nexus (tags nexus/v...) or the node type code, e.g. IL-TH1 (tags
# IL-TH1/v...) (doc/architecture.md). Writes #define IMPLAB_BUILD_ID "<git describe --always --dirty --abbrev=12
# --match '<PREFIX>/v*'>" with "<PREFIX>/" cut off to OUT, e.g. "0123456789ab" (no tag of the part yet),
# "0123456789ab-dirty" (uncommitted changes), "v0.1.0" or "v0.1.0-3-g0123456789ab". Sent in the node information
# (include/implab/imptalk.h, at most IMPLAB_IMPTALK_BUILD_MAX characters).
# The header is only rewritten when the identifier changes, so nothing is recompiled needlessly.

execute_process(
  COMMAND git describe --always --dirty --abbrev=12 --match "${PREFIX}/v*"
  WORKING_DIRECTORY ${SRC}
  OUTPUT_VARIABLE id
  OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE ret
  ERROR_QUIET
)
if(NOT ret EQUAL 0 OR id STREQUAL "")
  set(id "unknown")
endif()
string(REGEX REPLACE "^${PREFIX}/" "" id "${id}")

set(content "#define IMPLAB_BUILD_ID \"${id}\"\n")
set(old "")
if(EXISTS ${OUT})
  file(READ ${OUT} old)
endif()
if(NOT old STREQUAL content)
  file(WRITE ${OUT} "${content}")
endif()
