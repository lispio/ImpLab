# SPDX-License-Identifier: Apache-2.0
"""Running the steps of a command.

The output of the programs goes to the terminal as it comes. With a save file it is also copied there, every
line with the time of the computer in front (ISO 8601, milliseconds), so a log of a board or a long test can be
analysed later against the real time. Without a save file the programs write to the terminal directly (colours
and interactive questions work as usual); with one they write to a pipe, so some programs drop their colours.

A time limit (--duration) stops the running program: first politely (SIGTERM), after 5 s for good (SIGKILL).
Ctrl+C stops it the same way. Neither is a failure of the program, so they have their own results.
"""

import os
import re
import subprocess
import sys
import threading
import time
from dataclasses import dataclass
from datetime import datetime

from .errors import FamiliarError, UsageError

_DURATION = re.compile(r"([1-9][0-9]*)([smhd])")
_UNITS = {"s": 1, "m": 60, "h": 3600, "d": 86400}
STOP_WAIT_S = 5


@dataclass(frozen=True)
class Result:
    status: str  # "ok", "failed", "stopped" (--duration) or "interrupted" (Ctrl+C)
    step: int = 0  # the step (from 1) that failed or was stopped
    code: int | None = 0  # its exit code


def parse_duration(text):
    """Seconds of a duration: a whole number with s, m, h or d (30s, 15m, 2h, 2d)."""
    m = _DURATION.fullmatch(text or "")
    if not m:
        raise UsageError(f"invalid duration '{text}': a whole number with s, m, h or d, e.g. 30s, 15m, 2h, 2d")
    return int(m[1]) * _UNITS[m[2]]


def open_save_file(path):
    """A new file readable only by the user; an existing file is never overwritten."""
    try:
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        raise UsageError(f"{path}: the file exists already; give another name") from None
    except OSError as e:
        raise FamiliarError(f"{path}: cannot be written ({e.strerror})") from None
    return os.fdopen(fd, "wb")


def _stamp():
    return datetime.now().astimezone().isoformat(timespec="milliseconds").encode()


def _copy(stream, out, save):
    for line in iter(stream.readline, b""):
        out.write(line)
        out.flush()
        save.write(_stamp() + b" " + line)
        save.flush()


def _stop(proc):
    proc.terminate()
    try:
        proc.wait(timeout=STOP_WAIT_S)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()


def _join(reader):
    if reader is not None:
        reader.join(timeout=STOP_WAIT_S)


def run(steps, cwd, shell=False, low_priority=False, save=None, duration=None, out=None):
    """Run the steps one after another; the first that fails, or a stop, ends the run."""
    out = sys.stdout.buffer if out is None else out
    deadline = time.monotonic() + duration if duration else None
    for number, step in enumerate(steps, 1):
        options = {"cwd": cwd, "shell": shell}
        if low_priority:
            options["preexec_fn"] = lambda: os.nice(19)
        if save is not None:
            options.update(stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        try:
            proc = subprocess.Popen(step, **options)
        except FileNotFoundError:
            raise FamiliarError(f"step {number}: program not found: {step[0]}") from None
        reader = None
        if save is not None:
            reader = threading.Thread(target=_copy, args=(proc.stdout, out, save), daemon=True)
            reader.start()
        try:
            remaining = None if deadline is None else max(0.0, deadline - time.monotonic())
            code = proc.wait(timeout=remaining)
        except subprocess.TimeoutExpired:
            _stop(proc)
            _join(reader)
            return Result("stopped", number, proc.returncode)
        except KeyboardInterrupt:
            _stop(proc)
            _join(reader)
            return Result("interrupted", number, proc.returncode)
        _join(reader)
        if code != 0:
            return Result("failed", number, code)
    return Result("ok")
