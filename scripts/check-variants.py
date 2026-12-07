#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check that the build variants of the VS Code tasks and of familiar.toml are the same.

    python3 scripts/check-variants.py

The applications and their add-ons are listed twice: in .vscode/tasks.json (the "app" input of the Build task)
and in familiar.toml ([[variants.app]]). Every variant must be in both, with the same application folder, the same
EXTRA_CONF_FILE and the same description (the label of the task, the help of the variant). Exit code 0 if they
match, 1 otherwise.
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


def _without_comments(text):
    """tasks.json may have // comments on their own lines (VS Code allows them, JSON does not)."""
    return "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("//"))


def task_variants():
    """{(folder, conf): label} from the "app" input of the tasks: "ImpLab/app/nexus -- -DEXTRA_CONF_FILE=web.conf"."""
    data = json.loads(_without_comments(TASKS.read_text(encoding="utf-8")))
    inputs = [i for i in data.get("inputs", []) if i.get("id") == "app"]
    if not inputs:
        sys.exit(f"{TASKS}: no input with the id app")
    found = {}
    for option in inputs[0].get("options", []):
        words = shlex.split(option["value"])
        confs = [w[len(CONF):] for w in words if w.startswith(CONF)]
        if not words or len(confs) != 1:
            sys.exit(f"{TASKS}: option '{option['label']}': expected 'FOLDER -- {CONF}...', got '{option['value']}'")
        folder = words[0].split("/", 1)[1] if words[0].startswith("ImpLab/") else words[0]
        found[(folder, confs[0])] = option["label"]
    return found


def familiar_variants():
    """{(folder, conf): help} from [[variants.app]] of familiar.toml."""
    data = tomllib.loads(FAMILIAR.read_text(encoding="utf-8"))
    return {(v["path"], v.get("conf", "")): v.get("help", "") for v in data.get("variants", {}).get("app", [])}


def main():
    tasks, familiar = task_variants(), familiar_variants()
    problems = []
    for key in sorted(tasks.keys() - familiar.keys()):
        problems.append(f"only in {TASKS.relative_to(ROOT)}: {key[0]} with EXTRA_CONF_FILE={key[1]!r} "
                        f"('{tasks[key]}')")
    for key in sorted(familiar.keys() - tasks.keys()):
        problems.append(f"only in {FAMILIAR.relative_to(ROOT)}: {key[0]} with EXTRA_CONF_FILE={key[1]!r} "
                        f"('{familiar[key]}')")
    for key in sorted(tasks.keys() & familiar.keys()):
        if tasks[key] != familiar[key]:
            problems.append(f"{key[0]} with EXTRA_CONF_FILE={key[1]!r}: the task says '{tasks[key]}', "
                            f"familiar.toml says '{familiar[key]}'")
    for problem in problems:
        print(problem)
    if problems:
        print(f"{len(problems)} difference(s) between the build variants of the tasks and of familiar.toml")
        return 1
    print(f"build variants OK: {len(tasks)} in the tasks and in familiar.toml")
    return 0


if __name__ == "__main__":
    sys.exit(main())
