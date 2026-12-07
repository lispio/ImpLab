# SPDX-License-Identifier: Apache-2.0
"""Configuration files: the user's, the profiles' and the project's.

Every file is TOML and starts with

    [familiar]
    format = "v1"

A file without it is refused, so another TOML file (e.g. pyproject.toml) is never taken for a configuration.
The format is one number: v1, v2, ... A new number is an incompatible change. A format newer than this familiar
knows is refused: the file is left as it is, familiar has to be updated.
Unknown tables and keys are errors, reported with the file and, where it can be found, the line.

    user     ~/.config/familiar/config.toml            general settings (optional)
    profile  ~/.config/familiar/profiles/<name>.toml   one profile (familiar.profiles)
    project  any name, by default familiar.toml        what a project defines (familiar.project)
    board-types  ~/.config/familiar/board-types.toml   the user's board types (familiar.boards)
    boards   ~/.config/familiar/boards.toml            the collection of boards (familiar.boards)
"""

import re
import tomllib
from pathlib import Path

from .errors import ConfigError

FORMAT = 1
FORMAT_TEXT = f"v{FORMAT}"
PROJECT_FILE = "familiar.toml"

# The tables and keys each kind of file may have, with the type of every value.
SCHEMAS = {
    "user": {
        "familiar": {"format": str, "default_profile": str},
        "log": {"max_kib": int, "backups": int},
        "save": {"warn_after": str},
    },
    "profile": {
        "familiar": {"format": str},
        "profile": {"project": str, "config": str},
        "paths": None,  # checked by familiar.profiles and familiar.project
        "roles": None,  # checked by familiar.profiles
    },
    # Only the tables here; what is in them is checked by familiar.project and familiar.boards.
    "project": {
        "familiar": {"format": str},
        "project": None,
        "paths": None,
        "variants": None,
        "commands": None,
        "types": None,
        "roles": None,
    },
    "board-types": {
        "familiar": {"format": str},
        "types": None,
    },
    "boards": {
        "familiar": {"format": str},
        "boards": None,
    },
}

_TABLE = re.compile(r"^\s*\[\[?\s*([A-Za-z0-9_.-]+)\s*\]")
_FORMAT = re.compile(r"v([1-9][0-9]*)")


def find_line(text, table, key=None):
    """The line number of [table], or of key = ... inside it; None if not found (e.g. an inline table)."""
    current = None
    for number, line in enumerate(text.splitlines(), 1):
        m = _TABLE.match(line)
        if m:
            current = m[1]
            if key is None and current == table:
                return number
            continue
        if key is not None and current == table and re.match(rf"^\s*{re.escape(key)}\s*=", line):
            return number
    return None


def where(path, text, table, key=None):
    line = find_line(text, table, key)
    return f"{path}:{line}" if line else str(path)


def _type_ok(value, expected):
    if expected is int:
        return type(value) is int  # bool is an int in Python, but not here
    return isinstance(value, expected)


def parse(text, path, kind):
    """The data of one configuration file of the given kind; ConfigError if it is not valid."""
    try:
        data = tomllib.loads(text)
    except tomllib.TOMLDecodeError as e:
        raise ConfigError(f"{path}: invalid TOML: {e}") from None
    head = data.get("familiar")
    if not isinstance(head, dict) or "format" not in head:
        raise ConfigError(
            f'{path}: not a familiar configuration (no [familiar] table with format = "{FORMAT_TEXT}")')
    m = _FORMAT.fullmatch(head["format"]) if isinstance(head["format"], str) else None
    if not m:
        raise ConfigError(f'{where(path, text, "familiar", "format")}: format must be v1, v2, ... '
                          f'(e.g. format = "{FORMAT_TEXT}")')
    if int(m[1]) > FORMAT:
        raise ConfigError(
            f"{path}: format {head['format']} is newer than this familiar knows ({FORMAT_TEXT}); update familiar")
    schema = SCHEMAS[kind]
    for table, values in data.items():
        if table not in schema:
            allowed = ", ".join(sorted(schema))
            raise ConfigError(f"{where(path, text, table)}: unknown table [{table}] (allowed: {allowed})")
        if schema[table] is None:
            continue  # checked elsewhere
        if not isinstance(values, dict):
            raise ConfigError(f"{where(path, text, table)}: {table} must be a table")
        for key, value in values.items():
            if key not in schema[table]:
                allowed = ", ".join(sorted(schema[table]))
                raise ConfigError(
                    f"{where(path, text, table, key)}: unknown key '{key}' in [{table}] (allowed: {allowed})")
            expected = schema[table][key]
            if not _type_ok(value, expected):
                kind_name = {int: "a whole number", str: "a string"}[expected]
                raise ConfigError(f"{where(path, text, table, key)}: {table}.{key} must be {kind_name}")
    return data


def load(path, kind):
    try:
        text = Path(path).read_text(encoding="utf-8")
    except FileNotFoundError:
        raise ConfigError(f"{path}: no such file") from None
    except OSError as e:
        raise ConfigError(f"{path}: cannot be read ({e.strerror})") from None
    return parse(text, path, kind)


def find_project_file(start):
    """The nearest familiar.toml in start or in a folder above it (like git looks for .git); None if none."""
    start = Path(start).resolve()
    for folder in (start, *start.parents):
        candidate = folder / PROJECT_FILE
        if candidate.is_file():
            return candidate
    return None
