#!/usr/bin/env bash
# How many builds run at once in Test, Analyze and Test on board: IMPLAB_JOBS if set, else half of the CPU
# cores (at least 1). Set it per PC: doc/getting-started.md, step 10.
if [[ -n ${IMPLAB_JOBS:-} ]]; then
  echo "$IMPLAB_JOBS"
else
  echo $((($(nproc) + 1) / 2))
fi
