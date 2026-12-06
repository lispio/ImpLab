# SPDX-License-Identifier: Apache-2.0
"""The built-in commands: profiles, the configuration and running the project's commands."""

import sys
from datetime import datetime
from pathlib import Path

from . import ask, paths, profiles, project, runner, trust
from .cli import Command, Param
from .errors import EXIT_FAILED, EXIT_INTERRUPTED, EXIT_STOPPED, ConfigError, FamiliarError, UsageError

GROUPS = {
    "profile": "manage the profiles (one set of configuration per project)",
    "config": "inspect and trust the configuration",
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
    }
    text = [
        f"profile:        {data['profile']} (chosen by {data['chosen_by']})",
        f"profile file:   {data['profile_file']}",
        f"user config:    {data['user_config'] or 'none, defaults used'}",
        f"project config: {data['project_config'] or 'none found (familiar.toml here or above, or --config FILE)'}",
    ]
    if ctx.project_path:
        text.append(f"trusted:        {'yes' if trusted else 'no (asked before the first run; familiar config trust)'}")
    text.append("configuration OK")
    ctx.emit(data, "\n".join(text))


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


def _list(ctx, proj, name):
    if name is None:
        rows = [{"name": c.name, "help": c.help, "variant": c.variant} for c in proj.commands.values()]
        width = max((len(r["name"]) for r in rows), default=0)
        text = "\n".join(f"{r['name']:<{width}}  {r['help']}" for r in rows) or "no commands"
        ctx.emit(rows, text)
        return
    command = _command(proj, name)
    if command.variant is None:
        ctx.emit([], f"command '{name}' takes no variant")
        return
    rows = [{"name": v.name, "help": v.help} for v in proj.variants[command.variant].values()]
    width = max(len(r["name"]) for r in rows)
    ctx.emit(rows, "\n".join(f"{r['name']:<{width}}  {r['help']}" for r in rows))


def _command(proj, name):
    if name not in proj.commands:
        raise UsageError(f"no command '{name}' in {proj.path.name}; see: familiar run --list")
    return proj.commands[name]


def _save_path(ctx, command, variant, given):
    if given:
        return Path(given).expanduser()
    stamp = datetime.now().strftime("%Y-%m-%dT%H-%M-%S")
    name = "-".join(p for p in (command.name, variant.name if variant else None, stamp) if p) + ".log"
    return paths.private_dir(paths.data_dir() / ctx.profile) / name


def run(ctx, args):
    proj = _need_project(ctx)
    if args.list or args.name is None:
        _list(ctx, proj, args.name)
        return
    command = _command(proj, args.name)
    variant = project.choose_variant(proj, command, args.variant)
    steps = project.resolve(proj, command, variant)
    label = " ".join(p for p in (command.name, variant.name if variant else None) if p)
    if args.dry_run:
        ctx.log.info("dry run: %s", label)
        ctx.emit({"command": command.name, "variant": variant.name if variant else None, "workdir": str(proj.workdir),
                  "shell": command.shell, "steps": steps},
                 "\n".join([f"in {proj.workdir}:"] + [f"  {project.show(s)}" for s in steps]))
        return
    duration = runner.parse_duration(args.duration) if args.duration is not None else None
    if not proj.workdir.is_dir():
        raise ConfigError(f"{proj.path}: workdir {proj.workdir} is not a folder")
    _ensure_trusted(ctx, proj, args.yes)
    save = None
    if args.save is not None:
        save_path = _save_path(ctx, command, variant, args.save)
        save = runner.open_save_file(save_path)
        print(f"familiar: saving the output to {save_path}", file=sys.stderr)
        ctx.log.info("output saved to %s", save_path.name)
        ctx.log.debug("output path: %s", save_path)
    ctx.log.info("run: %s (%d step%s)", label, len(steps), "" if len(steps) == 1 else "s")
    try:
        result = runner.run(steps, proj.workdir, command.shell, command.low_priority, save, duration)
    finally:
        if save is not None:
            save.close()
    total = len(steps)
    if result.status == "failed":
        message = f"step {result.step} of {total} failed with exit code {result.code}"
        print(f"familiar: {label}: {message}", file=sys.stderr)
        ctx.log.info("run: %s: %s", label, message)
        return EXIT_FAILED
    if result.status == "stopped":
        print(f"familiar: {label}: stopped after {args.duration} (--duration)", file=sys.stderr)
        ctx.log.info("run: %s: stopped after %s (--duration), step %d of %d", label, args.duration, result.step,
                     total)
        return EXIT_STOPPED
    if result.status == "interrupted":
        print(f"familiar: {label}: stopped (Ctrl+C)", file=sys.stderr)
        ctx.log.info("run: %s: stopped by the user (Ctrl+C), step %d of %d", label, result.step, total)
        return EXIT_INTERRUPTED
    ctx.log.info("run: %s: done", label)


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
    Command("run", "run a command of the project configuration", run, (
        Param("name", "the command; without it: the list of commands", optional=True, metavar="COMMAND"),
        Param("variant", "the variant, for a command that needs one", optional=True, metavar="VARIANT"),
        Param("--list", "list the commands, or the variants of COMMAND", type=bool),
        Param("--dry-run", "show what would run, run nothing", type=bool),
        Param("--save", "also save the output, each line with the time of the computer; without FILE: a new file "
              "in ~/.local/share/familiar/<profile>/", optional=True, metavar="FILE"),
        Param("--duration", "stop after this time: 30s, 15m, 2h", metavar="TIME"),
        Param("--yes", "trust a new or changed configuration without asking (for scripts)", type=bool),
    )),
)
