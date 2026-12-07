# SPDX-License-Identifier: Apache-2.0
"""The project configuration: variants, commands, board types and roles.

    [familiar]
    format = "v1"

    [project]
    workdir = ".."                     # where the commands run, relative to this file (default: its folder)

    [paths]                            # named folders, the commands use them as {builds}, {scripts}, ...
    builds = "build"                   # where builds go, relative to workdir (default: "build")
    scripts = "{project}/scripts"      # {project} and {workdir} may be used here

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

A command that works on a board has board = true: familiar chooses the board (--board, --role, --port; it asks
when that is not clear) and gives its values {port}, {board} and {role} (empty for a board not in the collection).
interrupts = "..." says what happens to the board; familiar shows it and asks before the command runs. A variant
may say which role its build is for (role = "nexus"): flashing it on a board of another role asks first.

The output of a command (output = "{builds}/{app.name}") is the folder it makes: familiar output list shows the
ones that exist, familiar output remove removes them. An output must be inside workdir or builds (never one of
them itself), and must not hold the project folder or your home folder: else the file is not valid.

A command is a list of arguments (run), or several such lists run one after another (steps), stopping at the
first one that fails. No shell is involved, so a value with spaces or special characters is passed as it is.
shell = true makes run a string (and steps strings) given to /bin/sh, for what needs a shell (pipes, $(...)).

Every path may be set in the profile too ([paths], relative to workdir) and for one run (--path NAME=DIR,
relative to the current folder): --path, then the profile, then this file, then the default (builds only).

    [[commands]]
    name = "check-card"
    args = true                        # takes arguments after --: familiar run check-card -- /media/card
    default_args = ["{logs}"]          # without them (nothing after --), these
    run = ["python3", "{scripts}/check-card.py"]

The arguments after -- (or default_args) go at the end of the last step.

Values in the arguments: {project} (the folder of this file), {workdir}, the paths ({builds}, ...), {cpus} and
{cpus_half} (CPU cores, and half of them, at least 1), and the keys of the chosen variant ({app.name}, {app.path},
...). {{ and }} are a literal brace. Every value a command uses is checked when the file is read: a key missing in
one of the variants is an error then, not when the command runs.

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
BUILDS = "build"
PATH_SOURCES = ("default", "project", "profile", "--path")
_COMMAND_KEYS = ("name", "help", "variant", "run", "steps", "shell", "low_priority", "endless", "output", "needs",
                 "board", "interrupts", "args", "default_args")
BOARD_VALUES = ("port", "board", "role")  # in the steps of a command with board = true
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
    output: str | None = None  # template: the folder it makes
    needs: str | None = None  # template: a file that must exist before it runs
    board: bool = False  # runs on a board: --board, --role or --port; values {port}, {board}, {role}
    interrupts: str | None = None  # what happens to the board: shown, and asked before it runs
    args: bool = False  # takes arguments after --
    default_args: tuple = ()  # templates: the arguments when none are given


@dataclass(frozen=True)
class Project:
    path: Path
    folder: Path
    workdir: Path
    variants: dict  # set name -> {variant name -> Variant}
    commands: dict  # command name -> CommandDef
    types: dict  # board type name -> boards.BoardType
    roles: dict  # role name -> help; empty: any role name
    builds: Path = None  # where builds go (the path "builds")
    builds_from: str = "default"  # one of PATH_SOURCES
    paths: dict = None  # name -> Path
    paths_from: dict = None  # name -> one of PATH_SOURCES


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
    """(template, whether the board values may be in it): the steps, then output and needs."""
    for step in command.steps:
        yield from ((s, command.board) for s in ([step] if command.shell else step))
    yield from ((t, False) for t in (command.output, command.needs) if t)
    yield from ((t, False) for t in command.default_args)


def _commands(path, data, sets, names):
    """names: the values a command may use besides the variant: the built-in ones and the paths."""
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
        for key in ("help", "variant", "output", "needs", "interrupts"):
            if key in entry and not isinstance(entry[key], str):
                _fail(path, where, f"{key} must be a string")
        for key in ("shell", "low_priority", "endless", "board", "args"):
            if key in entry and not isinstance(entry[key], bool):
                _fail(path, where, f"{key} must be true or false")
        variant = entry.get("variant")
        if variant is not None and variant not in sets:
            _fail(path, where, f"no set of variants '{variant}' (see [[variants.{variant}]])")
        if "interrupts" in entry and not entry.get("board"):
            _fail(path, where, "interrupts is for a command with board = true")
        default_args = entry.get("default_args", [])
        if "default_args" in entry and not entry.get("args"):
            _fail(path, where, "default_args is for a command with args = true")
        if not isinstance(default_args, list) or not all(isinstance(a, str) for a in default_args):
            _fail(path, where, "default_args is a list of arguments, e.g. [\"{logs}\"]")
        shell = entry.get("shell", False)
        command = CommandDef(name, entry.get("help", ""), variant, _steps(path, where, entry, shell), shell,
                             entry.get("low_priority", False), entry.get("endless", False), entry.get("output"),
                             entry.get("needs"), entry.get("board", False), entry.get("interrupts"),
                             entry.get("args", False), tuple(default_args))
        for template, board_values in _templates(command):
            for key in placeholders(template):
                set_name, _, field = key.partition(".")
                if not field and key in names:
                    continue
                if not field and key in BOARD_VALUES:
                    if board_values:
                        continue
                    _fail(path, where, f"{{{key}}} is for the steps of a command with board = true")
                if field and set_name == variant:
                    missing = [v.name for v in sets[variant].values() if field not in v.values]
                    if missing:
                        _fail(path, where, f"{{{key}}}: no '{field}' in variant {', '.join(missing)}")
                    continue
                known = ", ".join(f"{{{b}}}" for b in names)
                extra = f", and the keys of the variant ({{{variant}.<key>}})" if variant else ""
                _fail(path, where, f"unknown value {{{key}}} (known: {known}{extra})")
        commands[name] = command
    return commands


def _holds_home(folder):
    home = Path.home()
    return folder == Path("/") or folder == home or folder in home.parents


def _paths(path, table, folder, workdir, profile_paths, flag_paths, cwd):
    """({name: Path}, {name: source}): the default (builds), then [paths], the profile and --path, each over the
    one before. Relative to workdir, except --path: relative to the current folder."""
    paths, sources = {"builds": workdir / BUILDS}, {"builds": "default"}
    if not isinstance(table, dict):
        _fail(path, "paths", "must be a table: [paths]")
    for source, values, base in (("project", table, workdir), ("profile", profile_paths or {}, workdir),
                                 ("--path", flag_paths or {}, cwd)):
        for name, value in values.items():
            where = {"project": "[paths]", "profile": "[paths] in the profile", "--path": "--path"}[source]
            if not KEY.fullmatch(name) or name in BUILTINS or name in BOARD_VALUES:
                _fail(path, where, f"invalid path name '{name}': lowercase letters, digits and _, not one of "
                      f"{', '.join(BUILTINS + BOARD_VALUES)}")
            if not isinstance(value, str) or not value:
                _fail(path, where, f"{name} must be a folder (a string)")
            for key in placeholders(value):
                if key not in ("project", "workdir"):
                    _fail(path, where, f"{name}: unknown value {{{key}}} (in a path: {{project}}, {{workdir}})")
            value = expand(value, {"project": str(folder), "workdir": str(workdir)})
            paths[name] = Path(os.path.normpath(base / Path(value).expanduser()))
            sources[name] = source
    if _holds_home(paths["builds"]):
        _fail(path, f"builds ({sources['builds']})",
              f"{paths['builds']} is / or holds your home folder: give a folder for the builds only")
    return paths, sources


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


def build(data, path, profile_paths=None, flag_paths=None, cwd=None):
    """The Project of a configuration file already checked by familiar.config; profile_paths: [paths] of the
    profile, flag_paths: --path NAME=DIR of this run."""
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
    paths, sources = _paths(path, data.get("paths", {}), folder, workdir, profile_paths, flag_paths,
                            Path.cwd() if cwd is None else Path(cwd))
    sets = _variants(path, data.get("variants", {}))
    commands = _commands(path, data.get("commands", []), sets, BUILTINS + tuple(paths))
    types = boards.parse_types(path, data.get("types", []), "project")
    roles = boards.parse_roles(path, data.get("roles", []))
    for set_name, variants in sets.items():
        for variant in variants.values():
            role = variant.values.get("role")
            if role is not None and roles and role not in roles:
                _fail(path, f"variants.{set_name} '{variant.name}'",
                      f"no role '{role}' (roles: {', '.join(roles)})")
    project = Project(path, folder, workdir, sets, commands, types, roles, paths["builds"], sources["builds"], paths,
                      sources)
    _check_outputs(project)
    return project


def load(path, profile_paths=None, flag_paths=None, cwd=None):
    return build(config.load(path, "project"), path, profile_paths, flag_paths, cwd)


def values_for(project, command, variant=None, board=None):
    """The values of a run; board: {"port": ..., "board": ..., "role": ...} for a command with board = true."""
    cpus = os.cpu_count() or 1
    values = {"project": str(project.folder), "workdir": str(project.workdir), "cpus": str(cpus),
              "cpus_half": str(max(1, cpus // 2))}
    values.update({name: str(folder) for name, folder in project.paths.items()})
    if variant is not None:
        values.update({f"{command.variant}.{k}": v for k, v in variant.values.items()})
    if board is not None:
        values.update(board)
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


def resolve(project, command, variant=None, board=None, extra=None):
    """The steps with every value filled in: lists of arguments, or strings with shell. extra: the arguments
    after -- (None: default_args), at the end of the last step."""
    values = values_for(project, command, variant, board)
    added = list(extra) if extra is not None else [expand(a, values) for a in command.default_args]
    if command.shell:
        steps = [expand(step, values) for step in command.steps]
        if added:
            steps[-1] += " " + shlex.join(added)
        return steps
    steps = [[expand(argument, values) for argument in step] for step in command.steps]
    steps[-1] += added
    return steps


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
