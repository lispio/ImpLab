#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check that the build variants of the VS Code tasks and of familiar.toml are the same.

    python3 scripts/check-variants.py

The applications and their add-ons are listed twice: in .vscode/tasks.json (the "app" input of the Build task)
and in familiar.toml ([[variants.app]]). Every variant must be in both, with the same application folder, the same
EXTRA_CONF_FILE, the same EXTRA_DTC_OVERLAY_FILE and the same description (the label of the task, the help of the
variant). Exit code 0 if they match, 1 otherwise.
"""

import json
import pathlib
import shlex
import sys
import tomllib

ROOT = pathlib.Path(__file__).resolve().parent.parent
TASKS = ROOT / ".vscode" / "tasks.json"
FAMILIAR = ROOT / "familiar.toml"
CONF = "-DEXTRA_CONF_FILE="
OVERLAY = "-DEXTRA_DTC_OVERLAY_FILE="


def _without_comments(text):
    """tasks.json may have // comments on their own lines (VS Code allows them, JSON does not)."""
    return "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("//"))


def _one(words, flag):
    """The value of the one FLAG... word, or None if it is not there exactly once."""
    values = [w[len(flag):] for w in words if w.startswith(flag)]
    return values[0] if len(values) == 1 else None


def task_variants():
    """{(folder, conf, overlay): label} from the "app" input of the tasks:
    "ImpLab/app/nexus -- -DEXTRA_CONF_FILE=web.conf -DEXTRA_DTC_OVERLAY_FILE="."""
    data = json.loads(_without_comments(TASKS.read_text(encoding="utf-8")))
    inputs = [i for i in data.get("inputs", []) if i.get("id") == "app"]
    if not inputs:
        sys.exit(f"{TASKS}: no input with the id app")
    found = {}
    for option in inputs[0].get("options", []):
        words = shlex.split(option["value"])
        conf, overlay = _one(words, CONF), _one(words, OVERLAY)
        if not words or conf is None or overlay is None:
            sys.exit(f"{TASKS}: option '{option['label']}': expected 'FOLDER -- {CONF}... {OVERLAY}...', "
                     f"got '{option['value']}'")
        folder = words[0].split("/", 1)[1] if words[0].startswith("ImpLab/") else words[0]
        found[(folder, conf, overlay)] = option["label"]
    return found


def familiar_variants():
    """{(folder, conf, overlay): help} from [[variants.app]] of familiar.toml."""
    data = tomllib.loads(FAMILIAR.read_text(encoding="utf-8"))
    return {(v["path"], v.get("conf", ""), v.get("overlay", "")): v.get("help", "")
            for v in data.get("variants", {}).get("app", [])}


def _name(key):
    return f"{key[0]} with EXTRA_CONF_FILE={key[1]!r}, EXTRA_DTC_OVERLAY_FILE={key[2]!r}"


def main():
    tasks, familiar = task_variants(), familiar_variants()
    problems = []
    for key in sorted(tasks.keys() - familiar.keys()):
        problems.append(f"only in {TASKS.relative_to(ROOT)}: {_name(key)} ('{tasks[key]}')")
    for key in sorted(familiar.keys() - tasks.keys()):
        problems.append(f"only in {FAMILIAR.relative_to(ROOT)}: {_name(key)} ('{familiar[key]}')")
    for key in sorted(tasks.keys() & familiar.keys()):
        if tasks[key] != familiar[key]:
            problems.append(f"{_name(key)}: the task says '{tasks[key]}', familiar.toml says '{familiar[key]}'")
    for problem in problems:
        print(problem)
    if problems:
        print(f"{len(problems)} difference(s) between the build variants of the tasks and of familiar.toml")
        return 1
    print(f"build variants OK: {len(tasks)} in the tasks and in familiar.toml")
    return 0


if __name__ == "__main__":
    sys.exit(main())
