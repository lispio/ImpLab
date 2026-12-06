# SPDX-License-Identifier: Apache-2.0
"""Profiles: one named set of configuration per project, kept by the user.

A profile is ~/.config/familiar/profiles/<name>.toml:

    [familiar]
    format = "v1"

    [profile]
    project = "/path/to/the/project"      # optional: the profile is chosen by itself in this folder
    config = "/path/to/the/config.toml"   # optional: the project's configuration file, any name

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
from .errors import UsageError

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
    return config.load(path_of(name), "profile")


def _toml_string(value):
    return json.dumps(value)  # a JSON string is a valid TOML basic string


def create(name, project=None, config_file=None):
    """Make a profile; paths are stored absolute. The file is readable only by the user."""
    check_name(name)
    if exists(name):
        raise UsageError(f"profile '{name}' already exists")
    lines = ["[familiar]", f"format = {_toml_string(config.FORMAT_TEXT)}", ""]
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
    if settings:
        lines.append("[profile]")
        lines += [f"{key} = {_toml_string(value)}" for key, value in settings.items()]
        lines.append("")
    paths.write_private(path_of(name), "\n".join(lines))
    return path_of(name)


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
