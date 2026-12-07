# SPDX-License-Identifier: Apache-2.0
"""The project configuration: variants, commands, board types and roles.

    [familiar]
    format = "v1"

    [project]
    workdir = ".."                     # where the commands run, relative to this file (default: its folder)
    builds = "build"                   # where builds go, relative to workdir (default: "build"); a profile
                                       # may put them elsewhere: builds in [profile]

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

    [[commands]]
    name = "flash"
    variant = "app"
    needs = "{builds}/{app.name}/zephyr/zephyr.bin"   # the file it needs: a variant without it is not offered
    run = ["west", "flash", "-d", "{builds}/{app.name}"]

The output of a command (output = "{builds}/{app.name}") is the folder it makes: familiar output list shows the
ones that exist, familiar output remove removes them. An output must be inside workdir or builds (never one of
them itself), and must not hold the project folder or your home folder: else the file is not valid.

A command is a list of arguments (run), or several such lists run one after another (steps), stopping at the
first one that fails. No shell is involved, so a value with spaces or special characters is passed as it is.
shell = true makes run a string (and steps strings) given to /bin/sh, for what needs a shell (pipes, $(...)).

Values in the arguments: {project} (the folder of this file), {workdir}, {builds}, {cpus} and {cpus_half} (CPU
cores, and half of them, at least 1), and the keys of the chosen variant ({app.name}, {app.path}, ...). {{ and }}
are a literal brace. Every value a command uses is checked when the file is read: a key missing in one of the
variants is an error then, not when the command runs.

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
BUILTINS = ("project", "workdir", "builds", "cpus", "cpus_half")
BUILDS = "build"
_COMMAND_KEYS = ("name", "help", "variant", "run", "steps", "shell", "low_priority", "endless", "output", "needs")
_PROJECT_KEYS = {"workdir": str, "builds": str}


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
    output: str | None = None  # template: the folder it makes
    needs: str | None = None  # template: a file that must exist before it runs


@dataclass(frozen=True)
class Project:
    path: Path
    folder: Path
    workdir: Path
    variants: dict  # set name -> {variant name -> Variant}
    commands: dict  # command name -> CommandDef
    types: dict  # board type name -> boards.BoardType
    roles: dict  # role name -> help; empty: any role name
    builds: Path = None  # where builds go
    builds_from: str = "default"  # "profile", "project" or "default"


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
    yield from (t for t in (command.output, command.needs) if t)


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
        for key in ("help", "variant", "output", "needs"):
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
                             entry.get("low_priority", False), entry.get("endless", False), entry.get("output"),
                             entry.get("needs"))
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


def _holds_home(folder):
    home = Path.home()
    return folder == Path("/") or folder == home or folder in home.parents


def _builds(path, settings, workdir, override):
    """(the builds folder, where it was set): [profile] builds, else [project] builds, else "build"."""
    if override:
        folder, source = Path(os.path.normpath(workdir / Path(override).expanduser())), "profile"
    elif "builds" in settings:
        folder, source = Path(os.path.normpath(workdir / settings["builds"])), "project"
    else:
        folder, source = workdir / BUILDS, "default"
    if _holds_home(folder):
        where = "builds in the profile" if source == "profile" else "[project] builds"
        _fail(path, where, f"{folder} is / or holds your home folder: give a folder for the builds only")
    return folder, source


def output_problem(project, folder):
    """Why a folder may not be an output (None if it may): checked when the file is read and again on removal."""
    roots = (project.workdir, project.builds)
    if folder in roots or not any(root in folder.parents for root in roots):
        return "must be a folder inside workdir or builds (not one of them itself)"
    if folder == project.folder or folder in project.folder.parents or _holds_home(folder):
        return "must not hold the project folder or your home folder"
    return None


def _check_outputs(project):
    for command in project.commands.values():
        if command.output is None:
            continue
        variants = project.variants[command.variant].values() if command.variant else (None,)
        for variant in variants:
            problem = output_problem(project, output_path(project, command, variant))
            if problem:
                which = f" ({variant.name})" if variant else ""
                _fail(project.path, f"command '{command.name}'", f"output {command.output}{which} {problem}")


def build(data, path, builds=None):
    """The Project of a configuration file already checked by familiar.config; builds: [profile] builds."""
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
    builds_folder, builds_from = _builds(path, settings, workdir, builds)
    sets = _variants(path, data.get("variants", {}))
    commands = _commands(path, data.get("commands", []), sets)
    types = boards.parse_types(path, data.get("types", []), "project")
    roles = boards.parse_roles(path, data.get("roles", []))
    project = Project(path, folder, workdir, sets, commands, types, roles, builds_folder, builds_from)
    _check_outputs(project)
    return project


def load(path, builds=None):
    return build(config.load(path, "project"), path, builds)


def values_for(project, command, variant=None):
    cpus = os.cpu_count() or 1
    values = {"project": str(project.folder), "workdir": str(project.workdir), "builds": str(project.builds),
              "cpus": str(cpus), "cpus_half": str(max(1, cpus // 2))}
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


def _path(project, command, variant, template):
    path = Path(expand(template, values_for(project, command, variant))).expanduser()
    return Path(os.path.normpath(project.workdir / path))


def output_path(project, command, variant=None):
    """The output folder of a command (and variant), absolute; None if the command has no output."""
    return None if command.output is None else _path(project, command, variant, command.output)


def needs_path(project, command, variant=None):
    return None if command.needs is None else _path(project, command, variant, command.needs)


def ready(project, command):
    """The variants (None for a command without variants) whose needs file exists: [(variant, its mtime)]."""
    variants = project.variants[command.variant].values() if command.variant else (None,)
    found = []
    for variant in variants:
        path = needs_path(project, command, variant)
        if path is not None and path.is_file():
            found.append((variant, path.stat().st_mtime))
    return found


def show(step):
    """One step as a line to read (and to paste in a shell)."""
    return step if isinstance(step, str) else shlex.join(step)
