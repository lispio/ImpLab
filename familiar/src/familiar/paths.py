# SPDX-License-Identifier: Apache-2.0
"""Where familiar keeps its files (XDG base directories).

    config_dir()  $XDG_CONFIG_HOME/familiar   (default ~/.config/familiar): config.toml, profiles/, trust/
    state_dir()   $XDG_STATE_HOME/familiar    (default ~/.local/state/familiar): the logs of the profiles
    data_dir()    $XDG_DATA_HOME/familiar     (default ~/.local/share/familiar): saved output, per profile
"""

import os
from pathlib import Path


def _xdg(variable, default):
    value = os.environ.get(variable)
    if value and os.path.isabs(value):
        return Path(value)
    return Path.home() / default


def config_dir():
    return _xdg("XDG_CONFIG_HOME", ".config") / "familiar"


def state_dir():
    return _xdg("XDG_STATE_HOME", ".local/state") / "familiar"


def data_dir():
    return _xdg("XDG_DATA_HOME", ".local/share") / "familiar"


def private_dir(path):
    """Make a directory readable only by its owner (when it is created; an existing one is left as it is)."""
    path.mkdir(mode=0o700, parents=True, exist_ok=True)
    return path


def write_private(path, text):
    """Write a file readable only by its owner."""
    private_dir(path.parent)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(text)
