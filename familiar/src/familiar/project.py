# SPDX-License-Identifier: Apache-2.0
"""The project configuration: variants, commands, board types and roles.

    [familiar]
    format = "v1"

    [project]
    workdir = ".."                     # where the commands run, relative to this file (default: its folder)

    [[variants.app]]                   # a set of variants named "app"; the user picks one by its name
    name = "nexus-web"
    help = "the application with the web page"
    path = "app/nexus"                 # any other keys: strings the commands use as {app.path}
    conf = "web.conf"

    [[commands]]
    name = "build"
    help = "build an application"
    variant = "app"                    # the command needs one variant of the set app
    run = ["west", "build", "{project}/{app.path}", "--", "-DEXTRA_CONF_FILE={app.conf}"]

    [[commands]]
    name = "test"
    steps = [["west", "twister", "-j", "{cpus_half}"], ["python3", "{project}/scripts/check.py"]]
    low_priority = true                # run with the lowest CPU priority (nice 19)

    [[commands]]
    name = "follow"
    run = ["tail", "-f", "{workdir}/app.log"]
    endless = true                     # it never ends by itself: --save without --duration gets a warning

A command is a list of arguments (run), or several such lists run one after another (steps), stopping at the
first one that fails. No shell is involved, so a value with spaces or special characters is passed as it is.
shell = true makes run a string (and steps strings) given to /bin/sh, for what needs a shell (pipes, $(...)).

Values in the arguments: {project} (the folder of this file), {workdir}, {cpus} and {cpus_half} (CPU cores, and
half of them, at least 1), and the keys of the chosen variant ({app.name}, {app.path}, ...). {{ and }} are a
literal brace. Every value a command uses is checked when the file is read: a key missing in one of the variants
is an error then, not when the command runs.

A project may also bring board types ([[types]], as in familiar.boards) and the roles its boards may have:

    [[roles]]
    name = "nexus"
    help = "the hub"

With [[roles]], familiar board role accepts only these names; without them, any name.
"""

import os
import re
import shlex
from dataclasses import dataclass
from pathlib import Path

from . import boards, config
from .template import expand, placeholders
from .errors import ConfigError, UsageError

NAME = re.compile(r"[A-Za-z0-9_-]+")
KEY = re.compile(r"[a-z][a-z0-9_]*")
BUILTINS = ("project", "workdir", "cpus", "cpus_half")
_COMMAND_KEYS = ("name", "help", "variant", "run", "steps", "shell", "low_priority", "endless")
_PROJECT_KEYS = {"workdir": str}


@dataclass(frozen=True)
class Variant:
    name: str
    help: str
    values: dict  # every key of the entry, name and help included


@dataclass(frozen=True)
class CommandDef:
    name: str
    help: str
    variant: str | None  # the set of variants it needs
    steps: tuple  # tuples of argument templates, or template strings with shell
    shell: bool
    low_priority: bool
    endless: bool  # never ends by itself (a monitor, tail -f)


@dataclass(frozen=True)
class Project:
    path: Path
    folder: Path
    workdir: Path
    variants: dict  # set name -> {variant name -> Variant}
    commands: dict  # command name -> CommandDef
    types: dict  # board type name -> boards.BoardType
    roles: dict  # role name -> help; empty: any role name


def _fail(path, where, message):
    raise ConfigError(f"{path}: {where}: {message}")


def _variants(path, data):
    sets = {}
    if not isinstance(data, dict):
        _fail(path, "variants", "must be a table of sets, e.g. [[variants.app]]")
    for set_name, entries in data.items():
        if not NAME.fullmatch(set_name):
            _fail(path, f"variants.{set_name}", "a set name may have only letters, digits, - and _")
        if not isinstance(entries, list) or not entries or not all(isinstance(e, dict) for e in entries):
            _fail(path, f"variants.{set_name}", f"must be a list of entries: [[variants.{set_name}]]")
        variants = {}
        for number, entry in enumerate(entries, 1):
            where = f"variants.{set_name} entry {number}"
            name = entry.get("name")
            if not isinstance(name, str) or not NAME.fullmatch(name):
                _fail(path, where, "name is required: letters, digits, - and _")
            where = f"variants.{set_name} '{name}'"
            if name in variants:
                _fail(path, where, "this name is used twice")
            for key, value in entry.items():
                if not KEY.fullmatch(key):
                    _fail(path, where, f"invalid key '{key}': use lowercase letters, digits and _")
                if not isinstance(value, str):
                    _fail(path, where, f"{key} must be a string")
            variants[name] = Variant(name, entry.get("help", ""), dict(entry))
        sets[set_name] = variants
    return sets


def _steps(path, where, entry, shell):
    has_run, has_steps = "run" in entry, "steps" in entry
    if has_run == has_steps:
        _fail(path, where, "give either run or steps")
    if shell:
        steps = [entry["run"]] if has_run else entry["steps"]
        if not isinstance(steps, list) or not steps or not all(isinstance(s, str) and s.strip() for s in steps):
            _fail(path, where, "with shell = true, run is a string and steps a list of strings")
        return tuple(steps)
    steps = [entry["run"]] if has_run else entry["steps"]
    ok = isinstance(steps, list) and steps and all(
        isinstance(s, list) and s and all(isinstance(a, str) for a in s) for s in steps)
    if not ok:
        _fail(path, where, 'run is a list of arguments (["west", "build"]), steps a list of such lists')
    return tuple(tuple(s) for s in steps)


def _templates(command):
    for step in command.steps:
        yield from ([step] if command.shell else step)


def _commands(path, data, sets):
    if not isinstance(data, list) or not all(isinstance(e, dict) for e in data):
        _fail(path, "commands", "must be a list of entries: [[commands]]")
    commands = {}
    for number, entry in enumerate(data, 1):
        name = entry.get("name")
        if not isinstance(name, str) or not NAME.fullmatch(name):
            _fail(path, f"commands entry {number}", "name is required: letters, digits, - and _")
        where = f"command '{name}'"
        if name in commands:
            _fail(path, where, "this name is used twice")
        for key in entry:
            if key not in _COMMAND_KEYS:
                _fail(path, where, f"unknown key '{key}' (allowed: {', '.join(sorted(_COMMAND_KEYS))})")
        for key in ("help", "variant"):
            if key in entry and not isinstance(entry[key], str):
                _fail(path, where, f"{key} must be a string")
        for key in ("shell", "low_priority", "endless"):
            if key in entry and not isinstance(entry[key], bool):
                _fail(path, where, f"{key} must be true or false")
        variant = entry.get("variant")
        if variant is not None and variant not in sets:
            _fail(path, where, f"no set of variants '{variant}' (see [[variants.{variant}]])")
        shell = entry.get("shell", False)
        command = CommandDef(name, entry.get("help", ""), variant, _steps(path, where, entry, shell), shell,
                             entry.get("low_priority", False), entry.get("endless", False))
        for template in _templates(command):
            for key in placeholders(template):
                set_name, _, field = key.partition(".")
                if not field and key in BUILTINS:
                    continue
                if field and set_name == variant:
                    missing = [v.name for v in sets[variant].values() if field not in v.values]
                    if missing:
                        _fail(path, where, f"{{{key}}}: no '{field}' in variant {', '.join(missing)}")
                    continue
                known = ", ".join(f"{{{b}}}" for b in BUILTINS)
                extra = f", and the keys of the variant ({{{variant}.<key>}})" if variant else ""
                _fail(path, where, f"unknown value {{{key}}} (known: {known}{extra})")
        commands[name] = command
    return commands


def build(data, path):
    """The Project of a configuration file already checked by familiar.config."""
    path = Path(path).resolve()
    folder = path.parent
    settings = data.get("project", {})
    if not isinstance(settings, dict):
        _fail(path, "project", "must be a table: [project]")
    for key, value in settings.items():
        if key not in _PROJECT_KEYS:
            _fail(path, "[project]", f"unknown key '{key}' (allowed: {', '.join(sorted(_PROJECT_KEYS))})")
        if not isinstance(value, _PROJECT_KEYS[key]):
            _fail(path, "[project]", f"{key} must be a string")
    workdir = (folder / settings.get("workdir", ".")).resolve()
    sets = _variants(path, data.get("variants", {}))
    commands = _commands(path, data.get("commands", []), sets)
    types = boards.parse_types(path, data.get("types", []), "project")
    roles = boards.parse_roles(path, data.get("roles", []))
    return Project(path, folder, workdir, sets, commands, types, roles)


def load(path):
    return build(config.load(path, "project"), path)


def values_for(project, command, variant=None):
    cpus = os.cpu_count() or 1
    values = {"project": str(project.folder), "workdir": str(project.workdir), "cpus": str(cpus),
              "cpus_half": str(max(1, cpus // 2))}
    if variant is not None:
        values.update({f"{command.variant}.{k}": v for k, v in variant.values.items()})
    return values


def choose_variant(project, command, name):
    """The variant a run of the command uses; UsageError if it needs one and gets none, or the other way round."""
    if command.variant is None:
        if name:
            raise UsageError(f"command '{command.name}' takes no variant")
        return None
    if not name:
        raise UsageError(f"command '{command.name}' needs a variant of '{command.variant}'; "
                         f"see: familiar run {command.name} --list")
    variants = project.variants[command.variant]
    if name not in variants:
        raise UsageError(f"no variant '{name}' of '{command.variant}'; see: familiar run {command.name} --list")
    return variants[name]


def resolve(project, command, variant=None):
    """The steps with every value filled in: lists of arguments, or strings with shell."""
    values = values_for(project, command, variant)
    if command.shell:
        return [expand(step, values) for step in command.steps]
    return [[expand(argument, values) for argument in step] for step in command.steps]


def show(step):
    """One step as a line to read (and to paste in a shell)."""
    return step if isinstance(step, str) else shlex.join(step)
