#!/usr/bin/env bash
# Select a connected Espressif board (USB JTAG/serial) by its stable /dev/serial/by-id/ name.
#
#   select-board.sh          print the selected port on stdout; ask when more than one board is connected
#   select-board.sh --list   list connected boards
#
# Menus and messages go to stderr, so the script can be used as: port=$(select-board.sh)
# Used by .vscode/tasks.json. Guide: doc/getting-started.md

set -euo pipefail
shopt -s nullglob

ports=(/dev/serial/by-id/usb-Espressif_*)

if [[ ${1:-} == --list ]]; then
  if (( ${#ports[@]} == 0 )); then
    echo "No Espressif board connected."
    exit 0
  fi
  for p in "${ports[@]}"; do
    echo "${p##*/} -> $(readlink -f "$p")"
  done
  exit 0
fi

# Only one program can use a serial port at a time: flashing fails while e.g. a monitor is open.
check_port_free() {
  local port=$1 pids
  command -v fuser > /dev/null || return 0
  pids=$(fuser "$port" 2> /dev/null | tr -s ' ') || return 0
  echo "Port ${port##*/} is in use by another program (PID:${pids})." >&2
  echo "Close it first, e.g. the serial monitor (Ctrl+])." >&2
  exit 1
}

case ${#ports[@]} in
  0)
    echo "No Espressif board connected (nothing in /dev/serial/by-id/ matches usb-Espressif_*)." >&2
    exit 1
    ;;
  1)
    echo "Board: ${ports[0]##*/}" >&2
    check_port_free "${ports[0]}"
    echo "${ports[0]}"
    ;;
  *)
    names=()
    for p in "${ports[@]}"; do names+=("${p##*/}"); done
    PS3="Select a board (number): "
    select name in "${names[@]}"; do
      if [[ -n ${name:-} ]]; then
        check_port_free "/dev/serial/by-id/$name"
        echo "/dev/serial/by-id/$name"
        exit 0
      fi
      echo "Invalid choice." >&2
    done
    exit 1   # end of input without a choice
    ;;
esac
