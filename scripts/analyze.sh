#!/usr/bin/env bash
# Static analysis of Imp Lab code with the GCC static analyzer (Zephyr: ZEPHYR_SCA_VARIANT=gcc).
#
#   analyze.sh [board]    default board: xiao_esp32c6/esp32c6/hpcore
#
# Builds every application in ImpLab/app and every test in ImpLab/tests with the analyzer into
# <workspace>/build/analyze (the workspace is the parent of ImpLab). The analyzer checks the whole build (Zephyr too);
# only findings in ImpLab code are reported and make the script fail. Zephyr findings are counted only.
# Used by .vscode/tasks.json. Guide: doc/firmware.md, "Analiza statyczna".
# Low priority (nice) and a limited number of compile jobs at once (scripts/jobs.sh), so the PC stays usable.

set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/.." && pwd)
board=${1:-xiao_esp32c6/esp32c6/hpcore}
jobs=$("$here/jobs.sh")
# Always next to the other builds of the workspace (never inside the repository), wherever it is run from.
out="$(cd "$repo/.." && pwd)/build/analyze"

# The applications: every folder under app/ with a CMakeLists.txt next to its prj.conf (app/nexus, app/nodes/<type>).
projects=()
while IFS= read -r f; do projects+=("$(dirname "$f")/"); done < <(find "$repo/app" -name prj.conf | sort)
while IFS= read -r f; do projects+=("$(dirname "$f")/"); done < <(find "$repo/tests" -name testcase.yaml | sort)

mkdir -p "$out"
status=0
for dir in "${projects[@]}"; do
  dir=${dir%/}
  name=${dir#"$repo"/}
  log="$out/${name//\//_}.log"
  echo "== $name"
  # -k 0: keep building after a failed file. A Zephyr or module file may stop under the analyzer: the
  # analyzer itself crashes (GCC internal compiler error, e.g. subsys/bluetooth/host/adv.c with extended
  # advertising), or the module turns analyzer findings into errors (mbedTLS builds with -Werror, e.g.
  # bignum_core.c). The Imp Lab files are still analyzed then, and only a failed Imp Lab file fails the script.
  if ! nice -n 19 west build -p -b "$board" "$dir" -d "$out/${name//\//_}" -o=-k0 -o="-j$jobs" -- -DZEPHYR_SCA_VARIANT=gcc > "$log" 2>&1; then
    failed=$(grep '^FAILED: ' "$log" | grep -v 'zephyr/zephyr' | sed 's/^FAILED: //' || true)
    if [[ -z $failed ]] || grep -A3 '^FAILED: ' "$log" | grep -q -- "-c $repo/"; then
      echo "   build failed, see $log"
      status=1
      continue
    fi
    echo "   not analyzed (build stopped in Zephyr or a module, not ours): $(echo "$failed" | sed 's/.*\.dir\///; s/\.obj.*//' | tr '\n' ' ')"
  fi
  ours=$(grep 'warning:' "$log" | grep -F "$repo/" | sort -u || true)
  others=$(grep 'warning:' "$log" | grep -vcF "$repo/" || true)
  if [[ -n $ours ]]; then
    echo "$ours" | sed 's/^/   /'
    status=1
  else
    echo "   no findings in Imp Lab code"
  fi
  echo "   (findings in Zephyr and modules, not ours: $others)"
done

exit $status
