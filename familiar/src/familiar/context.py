# SPDX-License-Identifier: Apache-2.0
"""What one run of familiar works with: the profile, the configuration files, the log and the output mode."""

import json
import os
from dataclasses import dataclass
from pathlib import Path

from . import config, log, paths, profiles, project, runner
from .errors import ConfigError, UsageError

USER_FILE = "config.toml"
WARN_AFTER = "24h"


@dataclass
class Context:
    profile: str
    chosen_by: str
    profile_data: dict
    user: dict
    user_path: Path | None  # None: no config.toml, the defaults are used
    project: project.Project | None
    project_path: Path | None  # None: no project configuration
    log: object
    json: bool
    debug: bool
    warn_after: int | None = None  # seconds; a save that may be longer gets a warning; None: no warning
    flag_paths: dict = None  # --path NAME=DIR of this run, as given
    cwd: Path = None

    def emit(self, data, text):
        """Print the result: text for a person, or JSON with --json."""
        print(json.dumps(data, indent=2) if self.json else text)


def _user_config():
    path = paths.config_dir() / USER_FILE
    if not path.is_file():
        return {"familiar": {"format": config.FORMAT}}, None
    return config.load(path, "user"), path


def _project_path(flag, profile_data, cwd):
    """--config, else the file named in the profile, else the nearest familiar.toml (None if there is none)."""
    if flag:
        path = Path(flag).expanduser()
        if not path.is_file():
            raise ConfigError(f"{path}: no such file (--config)")
        return path
    named = profile_data.get("profile", {}).get("config")
    if named:
        path = Path(named)
        if not path.is_file():
            raise ConfigError(f"{path}: no such file (config in the profile)")
        return path
    return config.find_project_file(cwd)


def _log_settings(user, user_path):
    settings = user.get("log", {})
    max_kib = settings.get("max_kib", log.MAX_KIB)
    backups = settings.get("backups", log.BACKUPS)
    if max_kib < 1 or backups < 0:
        raise ConfigError(f"{user_path}: [log] max_kib must be at least 1 and backups at least 0")
    return max_kib, backups


def _warn_after(user, user_path):
    text = user.get("save", {}).get("warn_after", WARN_AFTER)
    if text == "off":
        return None
    try:
        return runner.parse_duration(text)
    except UsageError:
        raise ConfigError(f'{user_path}: [save] warn_after must be a time like 24h or 2d, or "off"') from None


def parse_path_flags(flags):
    """--path NAME=DIR (given any number of times): {name: dir}."""
    found = {}
    for flag in flags or []:
        name, sep, value = flag.partition("=")
        if not sep or not name or not value:
            raise UsageError(f"--path {flag}: give it as NAME=DIR, e.g. --path scripts=~/dev/scripts")
        found[name] = value
    return found


def open_context(args, environ=None, cwd=None):
    environ = os.environ if environ is None else environ
    cwd = Path.cwd() if cwd is None else Path(cwd)
    user, user_path = _user_config()
    profiles.ensure_default()
    name, chosen_by = profiles.select(args.profile, environ, cwd, user)
    profile_data = profiles.load(name)
    project_path = _project_path(args.config, profile_data, cwd)
    flag_paths = parse_path_flags(getattr(args, "path", None))
    project_def = (project.load(project_path, profile_data.get("paths"), flag_paths, cwd) if project_path
                   else None)
    max_kib, backups = _log_settings(user, user_path)
    warn_after = _warn_after(user, user_path)
    logger = log.open_log(name, max_kib, backups, args.debug)
    return Context(name, chosen_by, profile_data, user, user_path, project_def, project_path, logger, args.json,
                   args.debug, warn_after, flag_paths, cwd)
