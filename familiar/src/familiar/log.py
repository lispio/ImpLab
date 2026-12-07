# SPDX-License-Identifier: Apache-2.0
"""The log of a profile: ~/.local/state/familiar/familiar-<profile>.log.

One log per profile, always named after the profile, so the work on one project never shows up in the log of
another. Readable only by the user (600, folder 700), rotated by size (config.toml: [log] max_kib, backups).

What goes in: familiar's own events (the command, its result, warnings, the user's decisions). What never goes
in: passwords, keys, tokens and other secrets. Identifiers (MAC and serial numbers, addresses, host names, paths
with the user's name) only with --debug: those lines have the level DEBUG, so they are easy to find and remove
before the log is shared. The output of the programs familiar runs is not written here.
"""

import logging
import os
from datetime import datetime
from logging.handlers import RotatingFileHandler

from . import paths

MAX_KIB = 1024
BACKUPS = 3


class _PrivateRotatingFileHandler(RotatingFileHandler):
    """Every file it opens (also after a rotation) is readable only by the user."""

    def _open(self):
        fd = os.open(self.baseFilename, os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o600)
        return os.fdopen(fd, "a", encoding=self.encoding)


class _Formatter(logging.Formatter):
    def formatTime(self, record, datefmt=None):
        return datetime.fromtimestamp(record.created).astimezone().isoformat(timespec="seconds")


def path_of(profile):
    return paths.state_dir() / f"familiar-{profile}.log"


def open_log(profile, max_kib=MAX_KIB, backups=BACKUPS, debug=False):
    paths.private_dir(paths.state_dir())
    logger = logging.getLogger(f"familiar.profile.{profile}")
    close(logger)
    logger.propagate = False
    logger.setLevel(logging.DEBUG if debug else logging.INFO)
    handler = _PrivateRotatingFileHandler(path_of(profile), maxBytes=max_kib * 1024, backupCount=backups,
                                          encoding="utf-8")
    handler.setFormatter(_Formatter("%(asctime)s %(levelname)s %(message)s"))
    logger.addHandler(handler)
    return logger


def close(logger):
    for handler in list(logger.handlers):
        handler.close()
        logger.removeHandler(handler)
