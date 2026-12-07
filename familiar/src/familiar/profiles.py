# SPDX-License-Identifier: Apache-2.0
"""Profiles: one named set of configuration per project, kept by the user.

A profile is ~/.config/familiar/profiles/<name>.toml:

    [familiar]
    format = "v1"

    [profile]
    project = "/path/to/the/project"      # optional: the profile is chosen by itself in this folder
    config = "/path/to/the/config.toml"   # optional: the project's configuration file, any name

    [paths]                                # optional: folders of the project, instead of its own ones
    builds = "/mnt/ssd/builds"

    [roles]                                # the roles of the boards in this project (familiar board role)
    nexus-desk = "nexus"

familiar writes this file itself (profile create, board role, board rename, board remove): changes by hand are
kept, comments are not.

The profile "default" is made on the first run. Which profile a run uses is chosen on every run, never switched
globally, so several profiles can work at the same time (e.g. in two terminals):

    1. --profile NAME
    2. the environment variable FAMILIAR_PROFILE
    3. the profile whose project folder holds the current folder (the deepest one if several do)
    4. default_profile in ~/.config/familiar/config.toml
    5. default

Names: letters, digits, - and _ only (a name is part of a file name, e.g. the profile's log).
"""

import json
import re
from pathlib import Path

from . import config, paths
from .errors import ConfigError, UsageError

DEFAULT = "default"
ENV = "FAMILIAR_PROFILE"
NAME = re.compile(r"[A-Za-z0-9_-]+")


def check_name(name):
    if not NAME.fullmatch(name):
        raise UsageError(f"invalid profile name '{name}': use only letters, digits, - and _")


def folder():
    return paths.config_dir() / "profiles"


def path_of(name):
    return folder() / f"{name}.toml"


def names():
    if not folder().is_dir():
        return []
    return sorted(p.stem for p in folder().glob("*.toml") if NAME.fullmatch(p.stem))


def exists(name):
    return path_of(name).is_file()


def load(name):
    data = config.load(path_of(name), "profile")
    folders = data.get("paths", {})
    if not isinstance(folders, dict) or not all(isinstance(v, str) for v in folders.values()):
        raise ConfigError(f'{path_of(name)}: [paths]: name = "folder", e.g. builds = "/mnt/ssd/builds"')
    roles = data.get("roles", {})
    if not isinstance(roles, dict):
        raise ConfigError(f"{path_of(name)}: roles must be a table: [roles]")
    for board, role in roles.items():
        if not NAME.fullmatch(board) or not isinstance(role, str) or not NAME.fullmatch(role):
            raise ConfigError(f"{path_of(name)}: [roles] {board}: board = \"role\", both letters, digits, - and _")
    return data


def _toml_string(value):
    return json.dumps(value)  # a JSON string is a valid TOML basic string


def _write(name, settings, roles, folders=None):
    lines = ["[familiar]", f"format = {_toml_string(config.FORMAT_TEXT)}", ""]
    for table, values in (("profile", settings), ("paths", folders), ("roles", roles)):
        if values:
            lines.append(f"[{table}]")
            lines += [f"{key} = {_toml_string(value)}" for key, value in values.items()]
            lines.append("")
    paths.write_private(path_of(name), "\n".join(lines))


def create(name, project=None, config_file=None):
    """Make a profile; paths are stored absolute. The file is readable only by the user."""
    check_name(name)
    if exists(name):
        raise UsageError(f"profile '{name}' already exists")
    settings = {}
    if project is not None:
        project = Path(project).expanduser().resolve()
        if not project.is_dir():
            raise UsageError(f"{project}: no such folder")
        settings["project"] = str(project)
    if config_file is not None:
        config_file = Path(config_file).expanduser().resolve()
        config.load(config_file, "project")  # refuse a file that is not a valid project configuration
        settings["config"] = str(config_file)
    _write(name, settings, {})
    return path_of(name)


def roles(name):
    """{board name: role} in a profile."""
    return dict(load(name).get("roles", {}))


def set_role(name, board, role):
    """Give a board a role in a profile; role None takes it away."""
    data = load(name)
    current = dict(data.get("roles", {}))
    if role is None:
        current.pop(board, None)
    else:
        current[board] = role
    _write(name, data.get("profile", {}), dict(sorted(current.items())), data.get("paths", {}))


def rename_board(old, new):
    """After a board got a new name in the collection: its roles in every profile follow it."""
    for name in names():
        current = roles(name)
        if old in current:
            set_role(name, old, None)
            set_role(name, new, current[old])


def forget_board(board):
    """After a board left the collection: its roles in every profile go too."""
    for name in names():
        if board in roles(name):
            set_role(name, board, None)


def ensure_default():
    if not exists(DEFAULT):
        create(DEFAULT)


def _by_project(cwd):
    """The profile whose project folder holds cwd (the deepest one), or None."""
    cwd = Path(cwd).resolve()
    best, depth = None, -1
    for name in names():
        project = load(name).get("profile", {}).get("project")
        if not project:
            continue
        project = Path(project)
        if (project == cwd or project in cwd.parents) and len(project.parts) > depth:
            best, depth = name, len(project.parts)
    return best


def _named(name, source):
    check_name(name)
    if not exists(name):
        raise UsageError(f"no profile '{name}' ({source}); see: familiar profile list")
    return name


def select(flag, environ, cwd, user):
    """(profile name, why it was chosen) for one run."""
    if flag:
        return _named(flag, "--profile"), "--profile"
    if environ.get(ENV):
        return _named(environ[ENV], ENV), ENV
    by_project = _by_project(cwd)
    if by_project:
        return by_project, "project folder"
    default = user.get("familiar", {}).get("default_profile")
    if default:
        return _named(default, "default_profile in config.toml"), "default_profile"
    return DEFAULT, "default"
