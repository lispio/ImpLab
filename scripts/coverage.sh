#!/usr/bin/env bash
# Test coverage of Imp Lab code on native_sim (doc/firmware.md, "Pokrycie testami").
#
#   coverage.sh
#
# Runs the tests in ImpLab/tests on native_sim with coverage (Twister --coverage, gcov of the host GCC) into
# <workspace>/build/coverage (the workspace is the parent of ImpLab), then a report of Imp Lab code only (lib/, ui/,
# app/; not the tests, not Zephyr): build/coverage/report/index.html, and a summary here. gcovr comes with Zephyr's
# Python requirements (.venv). Separate from the task "Test": the instrumented builds are slower.
# No threshold: the report shows what has no test, mostly error paths. A covered line is not a checked result.
# Low priority (nice) and a limited number of jobs at once (scripts/jobs.sh), so the PC stays usable.
# Used by .vscode/tasks.json.

set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/.." && pwd)
jobs=$("$here/jobs.sh")
ws=$(cd "$repo/.." && pwd)
# Always next to the other builds of the workspace (never inside the repository), wherever it is run from.
out="$ws/build/coverage"
status=0

cd "$ws"
# A failed test still gives coverage of what ran: the report is made anyway, and the script fails at the end.
nice -n 19 west twister -j "$jobs" -T "$repo/tests" -p native_sim --coverage --coverage-tool gcovr \
  --coverage-basedir "$repo" --clobber-output -O "$out" || status=$?

# The report from Twister's merged data (coverage.json), Imp Lab code only. A file built in two variants (e.g.
# lib/wifi with and without the own network: other lines for the same function under #if) is kept as two
# functions instead of failing the merge.
mkdir -p "$out/report"
nice -n 19 gcovr -r "$repo" -a "$out/coverage.json" --merge-mode-functions=separate \
  --filter "$repo/lib/" --filter "$repo/ui/" --filter "$repo/app/" \
  --html-title "Imp Lab test coverage" --html-details "$out/report/index.html" --print-summary

echo "Report: $out/report/index.html"
if (( status != 0 )); then
  echo "Some tests failed (see above): the report covers what ran." >&2
fi
exit $status
