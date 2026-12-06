# SPDX-License-Identifier: Apache-2.0
"""The built-in commands: profiles and the configuration."""

from . import profiles
from .cli import Command, Param
from .errors import UsageError

GROUPS = {
    "profile": "manage the profiles (one set of configuration per project)",
    "config": "inspect the configuration",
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
    data = {
        "profile": ctx.profile,
        "chosen_by": ctx.chosen_by,
        "profile_file": str(profiles.path_of(ctx.profile)),
        "user_config": str(ctx.user_path) if ctx.user_path else None,
        "project_config": str(ctx.project_path) if ctx.project_path else None,
    }
    text = [
        f"profile:        {data['profile']} (chosen by {data['chosen_by']})",
        f"profile file:   {data['profile_file']}",
        f"user config:    {data['user_config'] or 'none, defaults used'}",
        f"project config: {data['project_config'] or 'none found (familiar.toml here or above, or --config FILE)'}",
        "configuration OK",
    ]
    ctx.emit(data, "\n".join(text))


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
)
