# SPDX-License-Identifier: Apache-2.0
"""The built-in commands: profiles, the configuration, the doctor, running the project's commands and boards."""

import dataclasses
import os
import shutil
import sys
from datetime import datetime
from pathlib import Path

from . import ask, boards, doctor, monitor, paths, pick, ports, profiles, project, runner, trust
from .cli import Command, Param
from .errors import EXIT_FAILED, EXIT_INTERRUPTED, EXIT_STOPPED, ConfigError, FamiliarError, UsageError

GROUPS = {
    "profile": "manage the profiles (one set of configuration per project)",
    "config": "inspect and trust the configuration",
    "board": "the boards: connected ports, your collection, their types and roles",
    "output": "the folders the project's commands make (builds): list and remove them",
    "script": "the scripts of the project: list them, run one",
}


def _profile_row(ctx, name):
    settings = profiles.load(name).get("profile", {})
    return {
        "name": name,
        "active": name == ctx.profile,
        "file": str(profiles.path_of(name)),
        "project": settings.get("project"),
        "config": settings.get("config"),
    }


def profile_list(ctx, args):
    rows = [_profile_row(ctx, name) for name in profiles.names()]
    lines = []
    for row in rows:
        line = f"{'*' if row['active'] else ' '} {row['name']}"
        if row["project"]:
            line += f"  (project: {row['project']})"
        lines.append(line)
    ctx.emit(rows, "\n".join(lines))


def profile_create(ctx, args):
    path = profiles.create(args.name, args.project, args.project_config)
    ctx.log.info("profile created: %s", args.name)
    ctx.emit({"name": args.name, "file": str(path)}, f"profile '{args.name}' created: {path}")


def profile_show(ctx, args):
    name = args.name or ctx.profile
    profiles.check_name(name)
    if not profiles.exists(name):
        raise UsageError(f"no profile '{name}'; see: familiar profile list")
    row = _profile_row(ctx, name)
    text = [f"profile: {row['name']}{' (active)' if row['active'] else ''}", f"file:    {row['file']}",
            f"project: {row['project'] or '-'}", f"config:  {row['config'] or '-'}"]
    ctx.emit(row, "\n".join(text))


def config_check(ctx, args):
    trusted = trust.is_trusted(ctx.profile, ctx.project_path) if ctx.project_path else None
    data = {
        "profile": ctx.profile,
        "chosen_by": ctx.chosen_by,
        "profile_file": str(profiles.path_of(ctx.profile)),
        "user_config": str(ctx.user_path) if ctx.user_path else None,
        "project_config": str(ctx.project_path) if ctx.project_path else None,
        "project_trusted": trusted,
        "paths": {name: {"path": str(folder), "from": ctx.project.paths_from[name]}
                  for name, folder in ctx.project.paths.items()} if ctx.project else None,
    }
    text = [
        f"profile:        {data['profile']} (chosen by {data['chosen_by']})",
        f"profile file:   {data['profile_file']}",
        f"user config:    {data['user_config'] or 'none, defaults used'}",
        f"project config: {data['project_config'] or 'none found (familiar.toml here or above, or --config FILE)'}",
    ]
    if ctx.project_path:
        text.append(f"trusted:        {'yes' if trusted else 'no (asked before the first run; familiar config trust)'}")
        for name, entry in data["paths"].items():
            text.append(f"path {name + ':':<10}{entry['path']} (from {entry['from']})")
    text.append("configuration OK")
    ctx.emit(data, "\n".join(text))


def doctor_command(ctx, args):
    found = doctor.run(ctx)
    problems = sum(f.status == "problem" for f in found)
    warnings = sum(f.status == "warning" for f in found)
    lines = [f"{f.status:<8} {f.message}" + (f"; {f.hint}" if f.hint and f.status != "ok" else "") for f in found]
    if problems or warnings:
        lines.append(f"{problems + warnings} to look at: {problems} problem(s), {warnings} warning(s)")
    else:
        lines.append("all OK")
    ctx.emit([dataclasses.asdict(f) for f in found], "\n".join(lines))
    ctx.log.info("doctor: %d problem(s), %d warning(s)", problems, warnings)
    for f in found:
        if f.status in ("problem", "warning"):
            ctx.log.debug("doctor: %s: %s", f.status, f.message)
    return EXIT_FAILED if problems else None


def _need_project(ctx):
    if ctx.project is None:
        raise ConfigError("no project configuration: familiar.toml here or above, --config FILE, "
                          "or config in the profile")
    return ctx.project


def _show_commands(proj, stream):
    print(f"{proj.path} defines these commands:", file=stream)
    for command in proj.commands.values():
        marks = [m for m, on in (("shell", command.shell), ("low priority", command.low_priority)) if on]
        print(f"  {command.name}{' (' + ', '.join(marks) + ')' if marks else ''}:", file=stream)
        for step in command.steps:
            print(f"    {project.show(step)}", file=stream)
    if not proj.commands:
        print("  (none)", file=stream)


def _ensure_trusted(ctx, proj, yes):
    if trust.is_trusted(ctx.profile, proj.path):
        return
    _show_commands(proj, sys.stderr)
    question = f"Trust {proj.path.name} and let familiar run these commands in profile {ctx.profile}?"
    if not ask.confirm(question, yes):
        ctx.log.info("configuration not trusted: %s", proj.path.name)
        raise FamiliarError(f"{proj.path.name} is not trusted: nothing was run")
    trust.trust(ctx.profile, proj.path)
    ctx.log.info("configuration trusted: %s", proj.path.name)


def config_trust(ctx, args):
    proj = _need_project(ctx)
    if trust.is_trusted(ctx.profile, proj.path):
        ctx.emit({"file": str(proj.path), "trusted": True}, f"{proj.path} is trusted already")
        return
    _ensure_trusted(ctx, proj, args.yes)
    ctx.emit({"file": str(proj.path), "trusted": True}, f"{proj.path} is trusted now")


def _list_outputs(ctx, proj, command, built_only):
    """The variants of a command with an output, with the state of each: built (time, size) or not."""
    rows = []
    for variant in proj.variants[command.variant].values():
        path = project.output_path(proj, command, variant)
        built = os.path.lexists(path)
        if built_only and not built:
            continue
        rows.append({"name": variant.name, "help": variant.help,
                     "built": _time(path.lstat().st_mtime) if built else None,
                     "size": _size(path) if built else None})
    states = [f"built {r['built']}  {_mib(r['size'])}" if r["built"] else "-" for r in rows]
    width = max((len(r["name"]) for r in rows), default=0)
    state_width = max((len(s) for s in states), default=0)
    text = "\n".join(f"{r['name']:<{width}}  {s:<{state_width}}  {r['help']}".rstrip() for r, s in zip(rows, states))
    ctx.emit(rows, text or f"nothing built for '{command.name}'")


def _list(ctx, proj, name, built_only=False):
    if name is None:
        rows = [{"name": c.name, "help": c.help, "variant": c.variant} for c in proj.commands.values()]
        width = max((len(r["name"]) for r in rows), default=0)
        text = "\n".join(f"{r['name']:<{width}}  {r['help']}" for r in rows) or "no commands"
        ctx.emit(rows, text)
        return
    command = _command(proj, name)
    if built_only and command.output is None:
        raise UsageError(f"command '{name}' has no output, so nothing is built by it (--built)")
    if command.variant is None:
        ctx.emit([], f"command '{name}' takes no variant")
        return
    if command.output is not None and command.needs is None:
        _list_outputs(ctx, proj, command, built_only)
        return
    if command.needs is not None:
        rows = [{"name": v.name, "help": v.help, "made": _time(made)} for v, made in project.ready(proj, command)]
        width = max((len(r["name"]) for r in rows), default=0)
        text = "\n".join(f"{r['name']:<{width}}  made {r['made']}  {r['help']}".rstrip() for r in rows)
        ctx.emit(rows, text or f"nothing ready for '{name}': it needs {command.needs}")
        return
    rows = [{"name": v.name, "help": v.help} for v in proj.variants[command.variant].values()]
    width = max(len(r["name"]) for r in rows)
    ctx.emit(rows, "\n".join(f"{r['name']:<{width}}  {r['help']}" for r in rows))


def _time(timestamp):
    return datetime.fromtimestamp(timestamp).strftime("%Y-%m-%d %H:%M")


def _shown(proj, path):
    """A path for the screen: relative to workdir when it is inside."""
    return str(path.relative_to(proj.workdir)) if proj.workdir in path.parents else str(path)


def _maker_hint(proj, path):
    """The command whose output holds this path, as a hint how to make it."""
    for command in proj.commands.values():
        variants = proj.variants[command.variant].values() if command.variant else (None,)
        for variant in variants:
            output = project.output_path(proj, command, variant)
            if output is not None and (output == path or output in path.parents):
                return f"; make it with: familiar run {command.name}{' ' + variant.name if variant else ''}"
    return ""


def _variant_for(proj, command, name):
    """The variant of a run; for a command with needs and no variant given: the only one ready, or a choice."""
    if name or command.variant is None or command.needs is None:
        return project.choose_variant(proj, command, name)
    found = project.ready(proj, command)
    if not found:
        raise UsageError(f"nothing ready for '{command.name}': it needs {command.needs}")
    if len(found) == 1:
        print(f"familiar: {command.name}: {found[0][0].name} (the only one ready)", file=sys.stderr)
        return found[0][0]
    options = [f"{v.name}  made {_time(made)}" for v, made in found]
    index = ask.choose(f"Which one for '{command.name}'?", options,
                       f"give it: familiar run {command.name} VARIANT")
    return found[index][0]


def _check_needs(proj, command, variant):
    path = project.needs_path(proj, command, variant)
    if path is not None and not path.is_file():
        raise UsageError(f"{_shown(proj, path)} does not exist{_maker_hint(proj, path)}")


def _command(proj, name):
    if name not in proj.commands:
        raise UsageError(f"no command '{name}' in {proj.path.name}; see: familiar run --list")
    return proj.commands[name]


def _save_path(ctx, parts, given):
    """The file of --save: the one given, or a new one named after parts (command, variant, board) and the time."""
    if given:
        return Path(given).expanduser()
    stamp = datetime.now().strftime("%Y-%m-%dT%H-%M-%S")
    name = "-".join([p for p in parts if p] + [stamp]) + ".log"
    return paths.private_dir(paths.data_dir() / ctx.profile) / name


def _open_save(ctx, parts, given, duration, endless):
    """The save file of --save (None without it), with the warning of a long save."""
    if given is None:
        return None
    save_path = _save_path(ctx, parts, given)
    save = runner.open_save_file(save_path)
    warn_long_save(ctx, save_path, duration, endless)
    print(f"familiar: saving the output to {save_path}", file=sys.stderr)
    ctx.log.info("output saved to %s", save_path.name)
    ctx.log.debug("output path: %s", save_path)
    return save


def _target(ctx, args, command=None):
    """The board of a run: for a command with board = true, or familiar board monitor."""
    given = [o for o, v in (("--board", args.board), ("--role", args.role), ("--port", args.port)) if v]
    if command is not None and not command.board:
        if given:
            raise UsageError(f"command '{command.name}' does not work on a board ({', '.join(given)})")
        return None
    return pick.pick(ctx.profile, ctx.project, args.board, args.role, args.port)


def _before_board(ctx, target, what, warnings, yes):
    """Before something touches a board: the port must be free; warnings are shown and asked about."""
    holders = ports.holders(target.port.device)
    others = [h for h in holders if not h.familiar_monitor]
    if others:
        users = ", ".join(f"{h.name} (PID {h.pid})" for h in others)
        raise FamiliarError(f"port {target.port.device} is in use by {users}: close it first")
    if holders:
        pids = ", ".join(str(h.pid) for h in holders)
        warnings = warnings + [f"The port is used by a familiar monitor (PID {pids}): it will be stopped "
                               "(its saved output stays)."]
    if warnings:
        for warning in warnings:
            print(f"familiar: {target.describe()}: {warning}", file=sys.stderr)
        if not ask.confirm(f"{what} on {target.describe()}?", yes):
            ctx.log.info("not done: %s on %s (the user said no)", what, target.describe())
            raise FamiliarError("nothing was done")
    for holder in holders:
        if not ports.stop(holder):
            raise FamiliarError(f"the familiar monitor (PID {holder.pid}) did not stop: nothing was done")
        ctx.log.info("user action: familiar monitor of %s stopped", target.describe())


def _gib(size):
    return f"{size / 2**30:.1f} GiB"


def warn_long_save(ctx, save_path, duration, endless):
    """One line before a save that may grow large: longer than [save] warn_after, or without an end."""
    if ctx.warn_after is None:
        return
    if duration is not None and duration > ctx.warn_after:
        why = "it may run for a long time (--duration is longer than [save] warn_after)"
    elif duration is None and endless:
        why = "it never ends by itself and has no --duration: the file grows until you stop it (Ctrl+C)"
    else:
        return
    free = shutil.disk_usage(save_path.parent).free
    print(f"familiar: warning: the saved output may grow large: {why}; free space there now: {_gib(free)}",
          file=sys.stderr)
    ctx.log.warning("long save: %s", "longer than warn_after" if duration is not None else "no end")


def run(ctx, args):
    proj = _need_project(ctx)
    if args.built and args.name is None:
        raise UsageError("--built needs a command: familiar run COMMAND --built")
    if args.list or args.built or args.name is None:
        _list(ctx, proj, args.name, args.built)
        return
    command = _command(proj, args.name)
    variant = _variant_for(proj, command, args.variant)
    target = _target(ctx, args, command)
    if args.extra is not None and not command.args:
        raise UsageError(f"command '{command.name}' takes no arguments after -- (args = true in {proj.path.name})")
    steps = project.resolve(proj, command, variant, target.values() if target else None, args.extra)
    label = " ".join(p for p in (command.name, variant.name if variant else None) if p)
    if args.dry_run:
        ctx.log.info("dry run: %s", label)
        board = f" (board: {target.describe()})" if target else ""
        ctx.emit({"command": command.name, "variant": variant.name if variant else None, "workdir": str(proj.workdir),
                  "shell": command.shell, "steps": steps, "board": target.describe() if target else None},
                 "\n".join([f"in {proj.workdir}{board}:"] + [f"  {project.show(s)}" for s in steps]))
        return
    duration = runner.parse_duration(args.duration) if args.duration is not None else None
    if not proj.workdir.is_dir():
        raise ConfigError(f"{proj.path}: workdir {proj.workdir} is not a folder")
    _check_needs(proj, command, variant)
    _ensure_trusted(ctx, proj, args.yes)
    if target is not None:
        warnings = [command.interrupts] if command.interrupts else []
        build_role = variant.values.get("role") if variant else None
        if build_role and target.role and build_role != target.role:
            warnings.append(f"The build {variant.name} is for {build_role}, this board is {target.role}.")
        _before_board(ctx, target, label, warnings, args.yes)
        ctx.log.info("%s: %s on %s", "user action" if command.interrupts else "board", label, target.describe())
        if target.board is not None:
            ctx.log.debug("board %s: id %s", target.board.name, target.board.id)
    board_name = (target.board.name if target.board else target.port.device.rsplit("/", 1)[-1]) if target else None
    save = _open_save(ctx, (command.name, variant.name if variant else None, board_name), args.save, duration,
                      command.endless)
    ctx.log.info("run: %s (%d step%s)", label, len(steps), "" if len(steps) == 1 else "s")
    try:
        result = runner.run(steps, proj.workdir, command.shell, command.low_priority, save, duration)
    finally:
        if save is not None:
            save.close()
    return _finish(ctx, "run", label, result, len(steps), args.duration)


def _finish(ctx, kind, label, result, total, duration_text):
    """The exit code of a run, with its message and its line in the log."""
    if result.status == "failed":
        message = f"step {result.step} of {total} failed with exit code {result.code}" if total > 1 else (
            f"failed with exit code {result.code}")
        print(f"familiar: {label}: {message}", file=sys.stderr)
        ctx.log.info("%s: %s: %s", kind, label, message)
        return EXIT_FAILED
    if result.status == "stopped":
        print(f"familiar: {label}: stopped after {duration_text} (--duration)", file=sys.stderr)
        ctx.log.info("%s: %s: stopped after %s (--duration), step %d of %d", kind, label, duration_text, result.step,
                     total)
        return EXIT_STOPPED
    if result.status == "interrupted":
        print(f"familiar: {label}: stopped (Ctrl+C)", file=sys.stderr)
        ctx.log.info("%s: %s: stopped by the user (Ctrl+C), step %d of %d", kind, label, result.step, total)
        return EXIT_INTERRUPTED
    ctx.log.info("%s: %s: done", kind, label)
    return None


# --- scripts ----------------------------------------------------------------------------------------------------

_SKIP = ("__pycache__",)


def _scripts_dir(ctx):
    """The folder of the scripts: the path scripts of the project (also from the profile or --path), or --path
    scripts=DIR without a project."""
    if ctx.project is not None and "scripts" in ctx.project.paths:
        folder = ctx.project.paths["scripts"]
    elif ctx.flag_paths and "scripts" in ctx.flag_paths:
        folder = (ctx.cwd / Path(ctx.flag_paths["scripts"]).expanduser()).resolve()
    else:
        raise ConfigError("no scripts folder: scripts in [paths] of the project or the profile, "
                          "or --path scripts=DIR")
    if not folder.is_dir():
        raise ConfigError(f"the scripts folder {folder} is not a folder")
    return folder


def _scripts(folder):
    return sorted(p for p in folder.iterdir()
                  if p.is_file() and not p.name.startswith(".") and p.name not in _SKIP and p.suffix != ".pyc")


def describe_script(path):
    """The first line that says what a script does: a comment after #! and SPDX, or a Python docstring."""
    try:
        with path.open(encoding="utf-8", errors="replace") as f:
            lines = [next(f, "") for _ in range(30)]
    except OSError:
        return ""
    for line in lines:
        text = line.strip()
        if not text or text.startswith("#!") or "SPDX-License-Identifier" in text:
            continue
        for quote in ('"""', "'''"):
            if text.startswith(quote):
                text = text[3:].split(quote)[0].strip()
                return text or ""
        if text.startswith("#"):
            text = text.lstrip("#").strip()
            if text:
                return text
            continue
        return ""
    return ""


def script_list(ctx, args):
    folder = _scripts_dir(ctx)
    rows = [{"name": p.name, "help": describe_script(p)} for p in _scripts(folder)]
    width = max((len(r["name"]) for r in rows), default=0)
    text = "\n".join(f"{r['name']:<{width}}  {r['help']}".rstrip() for r in rows)
    ctx.emit(rows, text or f"no scripts in {folder}")


def _script(folder, name):
    if not name or "/" in name or name in (".", ".."):
        raise UsageError(f"'{name}': give the name of a script in {folder} (see: familiar script list)")
    path = folder / name
    if path.is_file():
        return path
    found = [p for p in _scripts(folder) if p.stem == name]
    if len(found) == 1:
        return found[0]
    if found:
        raise UsageError(f"several scripts are named '{name}': {', '.join(p.name for p in found)}; give the whole name")
    raise UsageError(f"no script '{name}' in {folder}; see: familiar script list")


def _script_command(path):
    if os.access(path, os.X_OK):
        return [str(path)]
    if path.suffix == ".py":
        return [sys.executable, str(path)]
    if path.suffix == ".sh":
        return ["bash", str(path)]
    raise UsageError(f"{path.name} is not executable: chmod +x it, or name it .py or .sh")


def script_run(ctx, args):
    folder = _scripts_dir(ctx)
    path = _script(folder, args.name)
    step = _script_command(path) + list(args.extra or [])
    cwd = ctx.project.workdir if ctx.project is not None else ctx.cwd
    if args.dry_run:
        ctx.emit({"script": path.name, "workdir": str(cwd), "steps": [step]},
                 f"in {cwd}:\n  {project.show(step)}")
        return None
    duration = runner.parse_duration(args.duration) if args.duration is not None else None
    save = _open_save(ctx, ("script", path.stem), args.save, duration, False)
    ctx.log.info("script: %s (%d argument%s)", path.name, len(args.extra or []),
                 "" if len(args.extra or []) == 1 else "s")
    ctx.log.debug("script path: %s", path)
    try:
        result = runner.run([step], cwd, save=save, duration=duration)
    finally:
        if save is not None:
            save.close()
    return _finish(ctx, "script", path.name, result, 1, args.duration)



# --- outputs ----------------------------------------------------------------------------------------------------

def _size(path):
    if path.is_symlink() or not path.is_dir():
        return path.lstat().st_size
    total = 0
    for folder, _, files in os.walk(path):  # does not follow links
        for name in files:
            try:
                total += os.lstat(os.path.join(folder, name)).st_size
            except OSError:
                pass
    return total


def _mib(size):
    return f"{size / 2**20:.1f} MiB"


def _outputs(proj, command, variants=None):
    """Rows of the outputs of one command that exist; variants: only these (names)."""
    if command.variant:
        chosen = proj.variants[command.variant]
        variants = [chosen[n] for n in variants] if variants else list(chosen.values())
    else:
        variants = [None]
    rows = []
    for variant in variants:
        path = project.output_path(proj, command, variant)
        if os.path.lexists(path):
            rows.append({"command": command.name, "variant": variant.name if variant else None, "path": path,
                         "size": _size(path), "modified": _time(path.lstat().st_mtime)})
    return rows


def _output_line(proj, row):
    label = f"{row['command']} {row['variant'] or ''}".rstrip()
    return f"{label}  {_shown(proj, row['path'])}  {_mib(row['size'])}  modified {row['modified']}"


def _with_output(proj, name):
    command = _command(proj, name)
    if command.output is None:
        raise UsageError(f"command '{name}' has no output (output = \"...\" in {proj.path.name})")
    return command


def _json_rows(rows):
    return [dict(r, path=str(r["path"])) for r in rows]


def output_list(ctx, args):
    proj = _need_project(ctx)
    commands = [_with_output(proj, args.command)] if args.command else [
        c for c in proj.commands.values() if c.output is not None]
    rows = [row for c in commands for row in _outputs(proj, c)]
    ctx.emit(_json_rows(rows), "\n".join(_output_line(proj, r) for r in rows) or "no outputs")


def _to_remove(proj, args):
    if args.all and args.variants:
        raise UsageError("give the variants, or --all, not both")
    if args.command is None:
        if not args.all:
            raise UsageError("give a COMMAND, or --all for the outputs of every command")
        return [row for c in proj.commands.values() if c.output is not None for row in _outputs(proj, c)]
    command = _with_output(proj, args.command)
    if args.variants:
        if command.variant is None:
            raise UsageError(f"command '{command.name}' takes no variant")
        for name in args.variants:
            project.choose_variant(proj, command, name)  # an unknown name is an error
        rows = _outputs(proj, command, args.variants)
        missing = set(args.variants) - {r["variant"] for r in rows}
        for name in sorted(missing):
            print(f"familiar: {command.name} {name}: no output, nothing to remove", file=sys.stderr)
        return rows
    if command.variant is not None and not args.all:
        raise UsageError(f"give the variants of '{command.name}' to remove, or --all; "
                         f"see: familiar output list {command.name}")
    return _outputs(proj, command)


def output_remove(ctx, args):
    proj = _need_project(ctx)
    rows = _to_remove(proj, args)
    if not rows:
        ctx.emit([], "nothing to remove")
        return
    total = sum(r["size"] for r in rows)
    listing = "\n".join(_output_line(proj, r) for r in rows)
    if args.dry_run:
        ctx.emit(_json_rows(rows), f"{listing}\nwould remove {len(rows)} folder(s), {_mib(total)}")
        return
    _ensure_trusted(ctx, proj, args.yes)
    real = dataclasses.replace(proj, builds=proj.builds.resolve())  # links in the way are followed for the check
    for row in rows:
        path = row["path"]
        problem = project.output_problem(real, path.parent.resolve() / path.name)
        if problem:
            raise ConfigError(f"{_shown(proj, path)}: an output {problem}: nothing was removed")
    print(listing, file=sys.stderr)
    question = f"Remove these {len(rows)} folder(s) ({_mib(total)})? This cannot be undone."
    if not ask.confirm(question, args.yes):
        ctx.log.info("outputs not removed (the user said no)")
        raise FamiliarError("nothing was removed")
    for row in rows:
        path = row["path"]
        try:
            if path.is_symlink() or not path.is_dir():
                path.unlink()  # a link: only the link goes, not what it points to
            else:
                shutil.rmtree(path)
        except OSError as e:
            raise FamiliarError(f"{_shown(proj, path)}: cannot be removed ({e.strerror})") from None
    names = ", ".join(f"{r['command']} {r['variant'] or ''}".rstrip() for r in rows)
    ctx.log.info("outputs removed: %s (%d folder(s), %s)", names, len(rows), _mib(total))
    ctx.emit(_json_rows(rows), f"removed {len(rows)} folder(s), {_mib(total)}")


# --- boards -----------------------------------------------------------------------------------------------------

def _types(ctx):
    return boards.all_types(ctx.project)


def _role_of(ctx, name):
    return profiles.roles(ctx.profile).get(name)


def _port_row(ctx, port, collection, types):
    board = boards.board_of(port, collection)
    matching = boards.types_of(port, types)
    row = {"port": port.device, "manufacturer": port.manufacturer, "board": None, "role": None,
           "type": None, "types": [t.name for t in matching], "id": None, "candidates": None}
    if board is not None:
        row.update(board=board.name, role=_role_of(ctx, board.name), type=board.type)
        return row
    if port.serial and not any(t.id == "ask" for t in matching):
        row["id"] = port.serial  # unknown and presents itself: shown, so the user can add it
        return row
    row["candidates"] = [b.name for b in boards.candidates(port, collection, types)]
    return row


def _port_line(row):
    where = f"{row['port']}:"
    if row["board"]:
        role = f", role {row['role']}" if row["role"] else ""
        return f"{where} {row['board']} ({row['type']}{role})"
    maker = f" ({row['manufacturer']})" if row["manufacturer"] else ""
    types = f", type {' or '.join(row['types'])}" if row["types"] else ", no board type for it"
    if row["id"] is not None:
        return (f"{where} unknown board{maker}{types}, id {row['id']}; "
                f"add it: familiar board add NAME --port {row['port']}")
    if row["candidates"]:
        return f"{where} one of {', '.join(row['candidates'])}{types} (it does not present itself)"
    return f"{where} unknown board{maker}{types} (it does not present itself); see: familiar board types"


def board_list(ctx, args):
    collection, types = boards.load(), _types(ctx)
    rows = [_port_row(ctx, port, collection, types) for port in boards.scan()]
    lines = [_port_line(r) for r in rows] or ["no USB serial port connected"]
    if args.all:
        connected = {r["board"] for r in rows}
        away = [b for b in collection.values() if b.name not in connected]
        for board in away:
            rows.append({"port": None, "manufacturer": None, "board": board.name, "role": _role_of(ctx, board.name),
                         "type": board.type, "types": [], "id": None, "candidates": None})
            role = f", role {rows[-1]['role']}" if rows[-1]["role"] else ""
            lines.append(f"not connected: {board.name} ({board.type}{role})")
    ctx.emit(rows, "\n".join(lines))


def board_types(ctx, args):
    rows = [{"name": t.name, "source": t.source, "vid": t.vid, "pid": t.pid, "id": t.id, "help": t.help,
             "id_hint": t.id_hint, "read_id": list(t.read_id), "read_id_resets": t.read_id_resets}
            for t in _types(ctx).values()]
    lines = []
    for r in rows:
        lines.append(f"{r['name']}  {r['vid']}:{r['pid']}  id: {r['id']}  ({r['source']})  {r['help']}".rstrip())
        if r["id_hint"]:
            lines.append(f"    read the id: {r['id_hint']}")
    if not rows:
        lines.append(f"no board types: write them in {boards.types_path()} (or [[types]] in the project)")
    ctx.emit(rows, "\n".join(lines))


def _find_port(device):
    for port in boards.scan():
        if port.device == device:
            return port
    raise UsageError(f"no USB serial port {device} now; see: familiar board list")


def _type_for(ctx, types, port, name):
    if name:
        if name not in types:
            raise UsageError(f"no board type '{name}'; see: familiar board types")
        return types[name]
    matching = boards.types_of(port, types)
    if not matching:
        raise UsageError(f"no board type for USB {port.vid}:{port.pid} ({port.device}): write one in "
                         f"{boards.types_path()}, see: familiar board types")
    if len(matching) > 1:
        raise UsageError(f"several board types fit {port.device} ({', '.join(t.name for t in matching)}): "
                         "choose one with --type")
    return matching[0]


def _id_hint(board_type, device):
    hint = board_type.id_hint.replace("{port}", device or "PORT") if board_type.id_hint else ""
    via = f" (e.g. {hint})" if hint else ""
    read = " or with familiar board identify" if board_type.read_id else ""
    return f"read its identifier{via}{read}, then add --id ID"


def board_add(ctx, args):
    boards.check_name(args.name)
    collection, types = boards.load(), _types(ctx)
    if args.name in collection:
        raise UsageError(f"board '{args.name}' is in the collection already")
    port = _find_port(args.port) if args.port else None
    if port is None and args.id is None:
        unknown = [p for p in boards.scan() if p.serial and boards.board_of(p, collection) is None]
        if len(unknown) != 1:
            what = "no unknown board" if not unknown else "several unknown boards"
            raise UsageError(f"{what} connected: give --port PORT (see: familiar board list), or --id ID")
        port = unknown[0]
    if port is None and args.type is None:
        raise UsageError("with --id and without --port, give --type too; see: familiar board types")
    board_type = _type_for(ctx, types, port, args.type)
    board_id = args.id
    if board_id is None:
        if board_type.id != "usb-serial" or not port.serial:
            raise UsageError(f"the board on {port.device} does not present itself: "
                             f"{_id_hint(board_type, port.device)}")
        board_id = port.serial
    if any(b.id.casefold() == board_id.casefold() for b in collection.values()):
        raise UsageError("this board is in the collection already, under another name; see: familiar board list --all")
    if boards.looks_like_id(args.name, board_id):
        print(f"familiar: warning: the name '{args.name}' looks like an identifier (MAC or serial number); "
              "the name goes to the logs, so a name like nexus-desk is safer: familiar board rename",
              file=sys.stderr)
    collection[args.name] = boards.Board(args.name, board_type.name, board_id)
    boards.save(collection)
    ctx.log.info("board added: %s (%s)", args.name, board_type.name)
    ctx.log.debug("board %s: id %s", args.name, board_id)
    ctx.emit({"name": args.name, "type": board_type.name},
             f"board '{args.name}' added ({board_type.name}); its role in this project: familiar board role "
             f"{args.name} ROLE")


def _board(collection, name):
    if name not in collection:
        raise UsageError(f"no board '{name}' in the collection; see: familiar board list --all")
    return collection[name]


def board_rename(ctx, args):
    collection = boards.load()
    board = _board(collection, args.old)
    boards.check_name(args.new)
    if args.new in collection:
        raise UsageError(f"board '{args.new}' is in the collection already")
    collection = {(args.new if n == args.old else n): (boards.Board(args.new, b.type, b.id) if n == args.old else b)
                  for n, b in collection.items()}
    boards.save(collection)
    profiles.rename_board(args.old, args.new)
    ctx.log.info("board renamed: %s -> %s", args.old, args.new)
    ctx.emit({"old": args.old, "new": args.new, "type": board.type},
             f"board '{args.old}' is now '{args.new}' (its roles in every profile too)")


def board_remove(ctx, args):
    collection = boards.load()
    _board(collection, args.name)
    if not ask.confirm(f"Remove board '{args.name}' from the collection, with its roles in every profile?",
                       args.yes):
        ctx.log.info("board not removed: %s (the user said no)", args.name)
        raise FamiliarError(f"board '{args.name}' was not removed")
    del collection[args.name]
    boards.save(collection)
    profiles.forget_board(args.name)
    ctx.log.info("board removed: %s", args.name)
    ctx.emit({"name": args.name}, f"board '{args.name}' removed")


def board_role(ctx, args):
    _board(boards.load(), args.name)
    if args.clear == (args.role is not None):
        raise UsageError("give a ROLE, or --clear")
    if args.role is not None:
        boards.check_name(args.role, "role")
        allowed = ctx.project.roles if ctx.project else {}
        if allowed and args.role not in allowed:
            raise UsageError(f"no role '{args.role}' in {ctx.project.path.name} (roles: {', '.join(allowed)})")
    profiles.set_role(ctx.profile, args.name, args.role)
    if args.role is None:
        ctx.log.info("role cleared: %s", args.name)
        ctx.emit({"name": args.name, "role": None}, f"board '{args.name}' has no role in profile {ctx.profile}")
    else:
        ctx.log.info("role set: %s = %s", args.name, args.role)
        ctx.emit({"name": args.name, "role": args.role},
                 f"board '{args.name}' is {args.role} in profile {ctx.profile}")


def board_identify(ctx, args):
    types = _types(ctx)
    port = _find_port(args.port)
    board_type = _type_for(ctx, types, port, args.type)
    if not board_type.read_id:
        hint = f"; read it by hand: {board_type.id_hint.replace('{port}', port.device)}" if board_type.id_hint else ""
        raise UsageError(f"type '{board_type.name}' has no read_id{hint}")
    step = [a.replace("{port}", port.device) for a in board_type.read_id]  # {port} is its only value
    known = boards.board_of(port, boards.load())
    who = f"board {known.name}" if known else port.describe()
    effect = ("The board resets: what runs on it stops, e.g. a test or a monitor." if board_type.read_id_resets
              else "The port is used for a moment: close other programs on it first, e.g. a monitor.")
    print(f"familiar: this runs: {project.show(step)}\nfamiliar: {effect}", file=sys.stderr)
    if not ask.confirm(f"Read the identifier of the {who}?", args.yes):
        ctx.log.info("identify not done: %s (the user said no)", who)
        raise FamiliarError("nothing was done")
    ctx.log.info("user action: read the identifier of the %s (%s)%s", who, board_type.name,
                 ", the board resets" if board_type.read_id_resets else "")
    result = runner.run([step], Path.cwd())
    if result.status != "ok":
        ctx.log.info("identify: %s: %s, exit code %s", who, result.status, result.code)
        return {"failed": EXIT_FAILED, "interrupted": EXIT_INTERRUPTED}.get(result.status, EXIT_FAILED)
    ctx.log.info("identify: %s: done", who)
    print(f"familiar: add it: familiar board add NAME --port {port.device} --type {board_type.name} --id ID",
          file=sys.stderr)


def board_monitor(ctx, args):
    duration = runner.parse_duration(args.duration) if args.duration is not None else None
    if args.baud < 1:
        raise UsageError("--baud must be a positive number, e.g. 115200")
    target = _target(ctx, args)
    reset = _reset_of(ctx, target) if args.reset else None
    warnings = []
    if reset == "rts":
        warnings.append("--reset: familiar restarts the board right after it opens the port: what runs on the "
                        "board stops, and the monitor shows its start from the first line.")
    elif reset is not None:
        warnings.append(f"--reset: familiar restarts the board with {project.show(list(reset))} before it opens "
                        "the port: what runs on the board stops (the first lines of its start may be missed).")
    _before_board(ctx, target, "Monitor with a reset" if reset else "Monitor", warnings, args.yes)
    name = target.board.name if target.board else target.port.device.rsplit("/", 1)[-1]
    if reset is not None:
        ctx.log.info("user action: reset of %s for the monitor", target.describe())
    if reset is not None and reset != "rts":
        step = [a.replace("{port}", target.port.device) for a in reset]
        if runner.run([step], ctx.cwd).status != "ok":
            raise FamiliarError(f"the reset of {target.describe()} failed: the monitor was not started")
    port = monitor.open_port(target.port.device, args.baud)
    if reset == "rts":
        monitor.reset_rts(port)
    save = _open_save(ctx, ("monitor", name), args.save, duration, True)
    print(f"familiar: monitor of {target.describe()} on {target.port.device}, {args.baud} baud; Ctrl+C ends it",
          file=sys.stderr)
    ctx.log.info("monitor: %s", target.describe())
    try:
        status = monitor.run(port, sys.stdout.buffer, save, duration)
    finally:
        port.close()
        if save is not None:
            save.close()
    if status == "disconnected":
        print(f"familiar: monitor: {target.describe()} went away (disconnected)", file=sys.stderr)
        ctx.log.info("monitor: %s: disconnected", target.describe())
        return EXIT_FAILED
    if status == "stopped":
        print(f"familiar: monitor: stopped after {args.duration} (--duration)", file=sys.stderr)
        ctx.log.info("monitor: %s: stopped after %s (--duration)", target.describe(), args.duration)
        return EXIT_STOPPED
    ctx.log.info("monitor: %s: ended (Ctrl+C)", target.describe())
    return EXIT_INTERRUPTED


def _reset_of(ctx, target):
    """How to restart the board of a target: the reset of its board type."""
    types = boards.all_types(ctx.project)
    if target.board is not None and target.board.type in types:
        board_type = types[target.board.type]
    else:
        matching = boards.types_of(target.port, types)
        if len(matching) != 1:
            raise UsageError(f"--reset: no single board type for {target.describe()}, so familiar does not know "
                             "how to restart it; see: familiar board types")
        board_type = matching[0]
    if board_type.reset is None:
        raise UsageError(f"--reset: board type '{board_type.name}' has no reset, so familiar does not restart it "
                         '(reset = "rts" or a command in the type)')
    return board_type.reset


def _board_params():
    return (
        Param("--board", "the board, by its name in the collection", metavar="NAME"),
        Param("--role", "the board with this role in the profile", metavar="ROLE"),
        Param("--port", "the board on this port, e.g. /dev/ttyACM0", metavar="PORT"),
    )


COMMANDS = (
    Command("profile list", "list the profiles; * marks the one this run uses", profile_list),
    Command("profile create", "create a profile", profile_create, (
        Param("name", "the name: letters, digits, - and _"),
        Param("--project", "the project folder: in it and below, this profile is chosen by itself",
              metavar="DIR"),
        Param("--project-config", "the project's configuration file, if it is not familiar.toml in the project",
              metavar="FILE"),
    )),
    Command("profile show", "show a profile (default: the one this run uses)", profile_show, (
        Param("name", "the profile", optional=True, metavar="NAME"),
    )),
    Command("config check", "check every configuration file this run uses and show which ones they are",
            config_check),
    Command("config trust", "show the commands of the project configuration and trust it", config_trust, (
        Param("--yes", "trust without asking (for scripts)", type=bool),
    )),
    Command("doctor", "check that the environment is ready: programs, paths, ports, boards (changes nothing)",
            doctor_command),
    Command("run", "run a command of the project configuration", run, (
        Param("name", "the command; without it: the list of commands", optional=True, metavar="COMMAND"),
        Param("variant", "the variant, for a command that needs one", optional=True, metavar="VARIANT"),
        Param("--list", "list the commands, or the variants of COMMAND (with an output: built or not)", type=bool),
        Param("--built", "list only the variants of COMMAND that are built", type=bool),
        Param("--dry-run", "show what would run, run nothing", type=bool),
        Param("--save", "also save the output, each line with the time of the computer; without FILE: a new file "
              "in ~/.local/share/familiar/<profile>/", optional=True, metavar="FILE"),
        Param("--duration", "stop after this time: 30s, 15m, 2h, 2d", metavar="TIME"),
        *_board_params(),
        Param("--yes", "answer yes: trust a new or changed configuration, and what the command does to a board "
              "(for scripts)", type=bool),
    ), extra=True),
    Command("script list", "the scripts in the scripts folder, with what each does", script_list),
    Command("script run", "run one script of the scripts folder: familiar script run NAME -- ARGS", script_run, (
        Param("name", "the script: its file name, or without .py/.sh when that is clear", metavar="NAME"),
        Param("--dry-run", "show what would run, run nothing", type=bool),
        Param("--save", "also save the output, each line with the time of the computer; without FILE: a new file "
              "in ~/.local/share/familiar/<profile>/", optional=True, metavar="FILE"),
        Param("--duration", "stop after this time: 30s, 15m, 2h, 2d", metavar="TIME"),
    ), extra=True),
    Command("output list", "the outputs of the project's commands that exist: folder, size, time", output_list, (
        Param("command", "only the outputs of this command", optional=True, metavar="COMMAND"),
    )),
    Command("output remove", "remove outputs: some variants of a command, all of a command, or all", output_remove, (
        Param("command", "the command whose outputs go", optional=True, metavar="COMMAND"),
        Param("variants", "its variants to remove", many=True, metavar="VARIANT"),
        Param("--all", "all the outputs of COMMAND; without COMMAND: of every command", type=bool),
        Param("--dry-run", "show what would be removed, remove nothing", type=bool),
        Param("--yes", "remove without asking (for scripts)", type=bool),
    )),
    Command("board list", "the connected boards: their names, roles and types", board_list, (
        Param("--all", "also the boards of the collection that are not connected", type=bool),
    )),
    Command("board types", "the board types: how familiar recognises a board and reads its identifier",
            board_types),
    Command("board add", "add a board to your collection", board_add, (
        Param("name", "your name for it: letters, digits, - and _ (not its MAC: the name goes to the logs)"),
        Param("--port", "its port (default: the only unknown board that presents itself)", metavar="PORT"),
        Param("--type", "its board type (default: the one that fits its USB IDs)", metavar="TYPE"),
        Param("--id", "its identifier, for a board that does not present itself", metavar="ID"),
    )),
    Command("board rename", "give a board of the collection a new name (its roles follow it)", board_rename, (
        Param("old", "the board", metavar="NAME"),
        Param("new", "the new name", metavar="NEW"),
    )),
    Command("board remove", "remove a board from the collection, with its roles", board_remove, (
        Param("name", "the board", metavar="NAME"),
        Param("--yes", "remove without asking (for scripts)", type=bool),
    )),
    Command("board role", "set or clear the role of a board in this profile", board_role, (
        Param("name", "the board", metavar="NAME"),
        Param("role", "the role, e.g. nexus", optional=True, metavar="ROLE"),
        Param("--clear", "take its role away", type=bool),
    )),
    Command("board monitor", "show what a board writes to its serial port (read only)", board_monitor, (
        *_board_params(),
        Param("--baud", "the speed of the port (default: 115200)", type=int, default=115200),
        Param("--reset", "restarts the board (interrupts what runs on it), to see its start: after a yes, with "
              "the reset of its board type", type=bool),
        Param("--save", "also save the output, each line with the time of the computer; without FILE: a new file "
              "in ~/.local/share/familiar/<profile>/", optional=True, metavar="FILE"),
        Param("--duration", "stop after this time: 30s, 15m, 2h, 2d", metavar="TIME"),
        Param("--yes", "answer yes, e.g. to stop a familiar monitor that uses the port (for scripts)", type=bool),
    )),
    Command("board identify", "read the identifier of a board with the read_id of its type (interrupts the board)",
            board_identify, (
        Param("port", "its port, e.g. /dev/ttyUSB0", metavar="PORT"),
        Param("--type", "its board type (default: the one that fits its USB IDs)", metavar="TYPE"),
        Param("--yes", "do it without asking (for scripts)", type=bool),
    ), interrupts_board=True),
)
