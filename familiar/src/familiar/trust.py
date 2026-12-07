# SPDX-License-Identifier: Apache-2.0
"""Trust in project configuration files.

A project configuration says which programs familiar runs, so it is code. Before familiar runs a command from a
file for the first time, or after the file has changed, it shows the commands the file defines and asks the user
whether to trust it (familiar.ask). The answer is kept per profile, with the SHA-256 of the file:
~/.config/familiar/trust/<profile>.json. Any change of the file (e.g. after git pull) asks again.
"""

import hashlib
import json
from pathlib import Path

from . import paths


def _file(profile):
    return paths.config_dir() / "trust" / f"{profile}.json"


def _read(profile):
    try:
        return json.loads(_file(profile).read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {}


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def is_trusted(profile, path):
    path = Path(path).resolve()
    return _read(profile).get(str(path)) == digest(path)


def trust(profile, path):
    path = Path(path).resolve()
    data = _read(profile)
    data[str(path)] = digest(path)
    paths.write_private(_file(profile), json.dumps(data, indent=2, sort_keys=True) + "\n")
