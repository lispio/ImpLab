# SPDX-License-Identifier: Apache-2.0
"""Who uses a serial port: only one program at a time can, so flashing fails while e.g. a monitor is open.

Linux: the open files of the processes, /proc/<pid>/fd. Processes of other users cannot be seen; then the
program that tries the port gets its own error, as without this check.
"""

import os
import signal
import time
from dataclasses import dataclass
from pathlib import Path

PROC = Path("/proc")
STOP_WAIT_S = 3


@dataclass(frozen=True)
class Holder:
    pid: int
    name: str  # the program, e.g. "screen"
    familiar_monitor: bool  # a "familiar board monitor": familiar may offer to stop it


def _is_familiar_monitor(cmdline):
    words = [w.rsplit("/", 1)[-1] for w in cmdline]
    return "familiar" in words and "board" in words and "monitor" in words


def holders(device, proc=PROC):
    """The processes that have the port open (this one never)."""
    target = os.path.realpath(device)
    found = []
    for entry in proc.iterdir():
        if not entry.name.isdigit() or int(entry.name) == os.getpid():
            continue
        try:
            fds = list((entry / "fd").iterdir())
            if not any(os.path.realpath(fd) == target for fd in fds):
                continue
            name = (entry / "comm").read_text().strip()
            cmdline = (entry / "cmdline").read_bytes().decode(errors="replace").split("\0")
        except OSError:  # gone, or another user's
            continue
        found.append(Holder(int(entry.name), name, _is_familiar_monitor(cmdline)))
    return found


def stop(holder):
    """Ask a familiar monitor to end (as Ctrl+C would), and wait until it is gone."""
    try:
        os.kill(holder.pid, signal.SIGINT)
    except ProcessLookupError:
        return True
    deadline = time.monotonic() + STOP_WAIT_S
    while time.monotonic() < deadline:
        if not (PROC / str(holder.pid)).exists():
            return True
        time.sleep(0.1)
    return False
