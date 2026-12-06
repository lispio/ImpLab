#!/usr/bin/env bash
# Memory budget guard (doc/firmware.md, "Testy i analiza").
#
#   check-budget.sh [twister output dir] [max RAM percent] [min libc heap KB]    defaults: build/twister 90 72
#
# Run from the workspace directory after Twister. Checks the build of the scenario implab.nexus.budget
# (full nexus: display, SD, Wi-Fi, TLS, BLE): every RAM region must stay at or below the limit, the RAM left
# after the static (the libc heap, CONFIG_COMMON_LIBC_MALLOC_ARENA_SIZE=-1) must hold mbedTLS, and the firmware
# image must fit in the update slot (zephyr,code-partition). Fails if not.
# The libc heap is mbedTLS's alone (doc/firmware.md, "Sterty w pracy na płytce"): 72 KB = TLS of the page and of
# the server at once (about 59 KB, stage 7.3c and step W1d) + 20%. It is the RAM left in the largest region; the
# nexus's start log shows the real size ("libc heap size ... kB").
# Used by the VS Code task "Test".

set -euo pipefail

out=${1:-build/twister}
max=${2:-90}
min_libc_kb=${3:-72}

dir=$(find "$out" -type d -name "implab.nexus.budget" | head -1)
if [[ -z $dir || ! -f $dir/build.log ]]; then
  echo "Budget build not found in $out (Twister scenario implab.nexus.budget)." >&2
  exit 1
fi

status=0
regions=0
largest=0   # size of the largest RAM region, and what is left in it (B)
left=0

bytes() { case $2 in B) echo "$1" ;; KB) echo $(($1 * 1024)) ;; MB) echo $(($1 * 1024 * 1024)) ;; esac; }

# RAM regions from the linker memory report ("<region>: <used> <B|KB|MB> <size> <unit> <percent>%"; the
# linker switches to KB for larger values).
while read -r region used used_unit size unit pct; do
  pct=${pct%\%}
  regions=$((regions + 1))
  verdict="OK"
  if (( ${pct%%.*} >= max )); then   # integer part; independent of the shell locale
    verdict="OVER LIMIT (${max}%)"
    status=1
  fi
  printf 'RAM   %-16s %8s %-2s  %6s%%  %s\n' "${region%:}" "$used" "$used_unit" "$pct" "$verdict"
  size_b=$(bytes "$size" "$unit")
  if (( size_b > largest )); then
    largest=$size_b
    left=$((size_b - $(bytes "$used" "$used_unit")))
  fi
done < <(grep -iE '^\s*[a-z0-9_]*ram[a-z0-9_]*:\s+[0-9]+ (B|KB|MB)\s' "$dir/build.log")
if (( regions == 0 )); then
  echo "No RAM region found in the memory report of $dir/build.log." >&2
  status=1
fi

# The libc heap: the RAM left after the static, kept for mbedTLS.
if (( regions > 0 )); then
  verdict="OK"
  if (( left < min_libc_kb * 1024 )); then
    verdict="TOO SMALL (min ${min_libc_kb} KB for mbedTLS)"
    status=1
  fi
  printf 'Heap  %-16s %8s B  %6s KB  %s\n' "libc (mbedTLS)" "$left" "$((left / 1024))" "$verdict"
fi

# Image size against the update slot (the code partition).
image=$(stat -c %s "$dir/zephyr/zephyr.bin")
slot_hex=$(awk '/slot0_partition: partition@/ {found = 1}
  found && /reg = </ {print $5; exit}' "$dir/zephyr/zephyr.dts")
if [[ -n $slot_hex ]]; then
  slot=$((slot_hex))
  verdict="OK"
  if (( image > slot )); then
    verdict="DOES NOT FIT"
    status=1
  fi
  printf 'Image %-16s %8s B  %6s%%  %s\n' "update slot" "$image" "$((image * 100 / slot))" "$verdict"
else
  echo "Image $image B (no update slot found in the devicetree)"
fi

exit $status
