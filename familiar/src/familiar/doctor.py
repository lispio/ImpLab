# SPDX-License-Identifier: Apache-2.0
"""familiar doctor: is the environment of a profile ready? It reads and checks only: it installs nothing, changes
nothing and runs no program (so it needs no trust in the project configuration).

Every check gives Findings: ok, info (nothing to do), warning (worth fixing, the work goes on) or problem (something
will not work). The configuration files are read before any command runs, so an invalid one stops the run before
the doctor (exit code 3, with the file and the line), as for every command.
"""

import grp
import importlib.metadata
import os
import platform
import shutil
from dataclasses import dataclass
from pathlib import Path

from . import boards, profiles, project, trust
from .errors import ConfigError
from .template import expand

STATUSES = ("ok", "info", "warning", "problem")
# A program is checked, not run: board values stand in for the ones a board would give.
_BOARD_STAND_INS = {"port": "PORT", "board": "BOARD", "role": "ROLE"}


@dataclass(frozen=True)
class Finding:
    check: str  # python, configuration, trust, programs, paths, ports, boards
    status: str  # one of STATUSES
    message: str
    hint: str = ""


def check_python():
    version = platform.python_version()
    try:
        serial_version = importlib.metadata.version("pyserial")
    except importlib.metadata.PackageNotFoundError:
        return [Finding("python", "problem", f"python {version}, pyserial not installed",
                        "install familiar again in its virtual environment: pip install -e path/to/familiar")]
    return [Finding("python", "ok", f"python {version}, pyserial {serial_version}")]


def check_configuration(ctx):
    files = 1 + (ctx.user_path is not None) + (ctx.project_path is not None)
    found = [Finding("configuration", "ok", f"configuration: {files} file(s) valid (profile {ctx.profile})")]
    if ctx.project_path is None:
        found.append(Finding("configuration", "info", "no project configuration: familiar run has no commands",
                             "familiar.toml here or above, --config FILE, or config in the profile"))
    return found


def check_trust(ctx):
    if ctx.project_path is None:
        return []
    if trust.is_trusted(ctx.profile, ctx.project_path):
        return [Finding("trust", "ok", f"{ctx.project_path.name} is trusted")]
    return [Finding("trust", "warning", f"{ctx.project_path.name} is not trusted: its commands ask first",
                    "read its commands and trust it: familiar config trust")]


def _program_problem(program, workdir):
    """Why a program cannot be started (None if it can): a path must be an executable file, a name must be in PATH."""
    if "/" in program:
        path = workdir / Path(program).expanduser()
        if not path.is_file():
            return "not found"
        return None if os.access(path, os.X_OK) else "not executable"
    return None if shutil.which(program) else "not found in PATH"


def _programs(proj):
    """{program: [who uses it]} for the first argument of every step, and the commands with shell = true."""
    used, shell = {}, []
    for command in proj.commands.values():
        if command.shell:
            shell.append(command.name)
            continue
        variants = proj.variants[command.variant].values() if command.variant else (None,)
        for variant in variants:
            values = project.values_for(proj, command, variant, _BOARD_STAND_INS if command.board else None)
            for step in command.steps:
                who = used.setdefault(expand(step[0], values), [])
                if f"command '{command.name}'" not in who:
                    who.append(f"command '{command.name}'")
    return used, shell


def check_programs(ctx, types):
    """The programs the commands of the project and the board types start: are they there?"""
    used, shell = _programs(ctx.project) if ctx.project is not None else ({}, [])
    for board_type in types.values():
        for key, templates in (("read_id", board_type.read_id),
                               ("reset", board_type.reset if isinstance(board_type.reset, tuple) else ())):
            if templates:
                used.setdefault(expand(templates[0], _BOARD_STAND_INS), []).append(
                    f"board type '{board_type.name}' ({key})")
    workdir = ctx.project.workdir if ctx.project is not None else ctx.cwd
    found = []
    for program, who in used.items():
        why = _program_problem(program, workdir)
        if why:
            found.append(Finding("programs", "problem", f"program {why}: {program} (used by {', '.join(who)})",
                                 "install it, or activate the virtual environment it is in"))
    if used and not found:
        found.append(Finding("programs", "ok", f"programs: all {len(used)} found"))
    if shell:
        found.append(Finding("programs", "info", f"not checked (shell = true): {', '.join(shell)}"))
    return found


def check_paths(ctx):
    if ctx.project is None:
        return []
    found = []
    for name, folder in ctx.project.paths.items():
        if folder.is_dir():
            found.append(Finding("paths", "ok", f"path {name}: {folder}"))
        elif folder.exists():
            found.append(Finding("paths", "problem", f"path {name}: {folder} is not a folder",
                                 f"give a folder for {name} in [paths], in the profile, or with --path"))
        elif name == "builds":
            found.append(Finding("paths", "info", f"path builds: {folder} does not exist yet (the first build "
                                 "makes it)"))
        else:
            what = "familiar script does not work" if name == "scripts" else f"the commands with {{{name}}} may fail"
            found.append(Finding("paths", "warning", f"path {name}: {folder} does not exist: {what}",
                                 f"make it, or give another folder for {name} (the profile, or --path)"))
    return found


def _group_hint(device):
    """How to get access to a device: the group it belongs to."""
    try:
        group = grp.getgrgid(os.stat(device).st_gid)
    except (OSError, KeyError):
        return "check who may use it: ls -l " + device
    user = os.environ.get("USER") or os.environ.get("LOGNAME") or ""
    if group.gr_gid in os.getgroups():
        return f"you are in the group {group.gr_name}: check ls -l {device}"
    if user and user in group.gr_mem:
        return f"you are in the group {group.gr_name} but not in this session: log in again"
    return f"sudo usermod -aG {group.gr_name} $USER, then log in again"


def _accessible(device):
    return os.access(device, os.R_OK | os.W_OK)


def check_ports(found_ports):
    if not found_ports:
        return [Finding("ports", "info", "no USB serial port connected: access not checked")]
    found = []
    for port in found_ports:
        if not _accessible(port.device):
            found.append(Finding("ports", "problem", f"no access to {port.device}", _group_hint(port.device)))
    if not found:
        found.append(Finding("ports", "ok", f"serial ports: {len(found_ports)} accessible"))
    return found


def check_boards(ctx, found_ports, types, collection):
    found = []
    for board in collection.values():
        if board.type not in types:
            found.append(Finding("boards", "warning", f"board {board.name}: its type '{board.type}' is not defined",
                                 f"write the type in {boards.types_path()}, or familiar board remove {board.name}"))
    roles = profiles.roles(ctx.profile)
    for port in found_ports:
        board = boards.board_of(port, collection)
        if board is None and not boards.types_of(port, types):
            found.append(Finding("boards", "warning", f"{port.device}: no board type for USB {port.vid}:{port.pid}",
                                 f"write a type for it in {boards.types_path()}"))
        elif board is not None and ctx.project is not None and ctx.project.roles and board.name not in roles:
            found.append(Finding("boards", "info", f"board {board.name} has no role in profile {ctx.profile}",
                                 f"familiar board role {board.name} ROLE"))
    if not found:
        found.append(Finding("boards", "ok", f"boards: {len(collection)} in the collection, "
                             f"{len(found_ports)} port(s) connected"))
    return found


def run(ctx):
    """Every check, in order: [Finding]."""
    found = check_python()
    found += check_configuration(ctx)
    found += check_trust(ctx)
    try:
        types = boards.all_types(ctx.project)
        collection = boards.load()
    except ConfigError as e:
        found.append(Finding("boards", "problem", str(e), "fix the file at the line it names"))
        types, collection = {}, {}
    found += check_programs(ctx, types)
    found += check_paths(ctx)
    if any(f.status == "problem" for f in found if f.check == "python"):
        found.append(Finding("ports", "info", "serial ports and boards not checked: pyserial is missing"))
        return found
    found_ports = boards.scan()
    found += check_ports(found_ports)
    found += check_boards(ctx, found_ports, types, collection)
    return found
