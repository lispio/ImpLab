# SPDX-License-Identifier: GPL-3.0-or-later

# The node type code (doc/devices.md, "Typy węzłów i ich nazwy"): AUTHOR-REST, the author 2-6 capital letters, the
# rest capital letters, digits, - and _, at most 16 characters. A wrong code stops the build here, before it can be
# sent to a nexus (which refuses it too, implab_imptalk_node_type_valid()).
if(NOT CONFIG_IMPLAB_NODE_TYPE MATCHES "^[A-Z][A-Z]([A-Z]?[A-Z]?[A-Z]?[A-Z]?)-[A-Z0-9_-]+$")
  message(FATAL_ERROR "CONFIG_IMPLAB_NODE_TYPE \"${CONFIG_IMPLAB_NODE_TYPE}\" is not a node type code "
    "(e.g. IL-TH1: the author, 2-6 capital letters, then - and capital letters, digits, - or _)")
endif()
string(LENGTH "${CONFIG_IMPLAB_NODE_TYPE}" implab_node_type_len)
if(implab_node_type_len GREATER 16)
  message(FATAL_ERROR "CONFIG_IMPLAB_NODE_TYPE \"${CONFIG_IMPLAB_NODE_TYPE}\" is longer than 16 characters")
endif()

if(NOT CONFIG_IMPLAB_NODE_DESCRIPTION MATCHES "^[A-Za-z0-9 _./+()%-]*$")
  message(FATAL_ERROR "CONFIG_IMPLAB_NODE_DESCRIPTION has a character that is not allowed "
    "(letters, digits, space and _ . - / + ( ) %)")
endif()
string(LENGTH "${CONFIG_IMPLAB_NODE_DESCRIPTION}" implab_node_description_len)
if(implab_node_description_len GREATER 64)
  message(FATAL_ERROR "CONFIG_IMPLAB_NODE_DESCRIPTION is longer than 64 characters")
endif()

zephyr_library()
zephyr_library_sources(node.c)
# The transport (lib/node/transport.h): one of them.
zephyr_library_sources_ifdef(CONFIG_IMPLAB_NODE_BLE ble.c)
