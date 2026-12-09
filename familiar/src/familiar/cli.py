# SPDX-License-Identifier: Apache-2.0
"""The command line.

Every command is described once (Command, Param): name, help, parameters with their types and choices, and
whether it interrupts what runs on a board. The command line is built from these descriptions, and so will be
the forms of the TUI later, so a new command or option shows up in both without more work.

    familiar [--config FILE] [--profile NAME] [--json] [--debug] COMMAND ...
"""

import argparse
import sys
from dataclasses import dataclass, field
from typing import Callable

from . import __version__, context, log
from .errors import EXIT_OK, EXIT_USAGE, FamiliarError

DEBUG_WARNING = ("familiar: debug mode: the log of this profile gets identifiers of boards and hosts (DEBUG lines); "
                 "do not share it publicly as it is")


@dataclass(frozen=True)
class Param:
    """One parameter: "name" is positional, "--name" an option. type bool makes an option a flag."""

    name: str
    help: str
    type: type = str
    choices: tuple | None = None
    default: object = None
    required: bool = False  # options only
    optional: bool = False  # positional: may be left out; option: its value may be left out (then "")
    many: bool = False  # positional: any number of values, also none (a list)
    metavar: str | None = None


@dataclass(frozen=True)
class Command:
    name: str  # words, e.g. "profile list"
    help: str
    handler: Callable  # handler(ctx, args) -> exit code or None (0)
    params: tuple = field(default_factory=tuple)
    interrupts_board: bool = False  # needs a warning and the user's yes (from the board commands on)
    extra: bool = False  # takes arguments after -- (args.extra; None when there is no --)


def _add_param(parser, param):
    if not param.name.startswith("--"):
        parser.add_argument(param.name, help=param.help, type=param.type, choices=param.choices,
                            metavar=param.metavar, nargs="*" if param.many else "?" if param.optional else None,
                            default=param.default)
    elif param.type is bool:
        parser.add_argument(param.name, help=param.help, action="store_true")
    else:
        extra = {"nargs": "?", "const": ""} if param.optional else {}
        parser.add_argument(param.name, help=param.help, type=param.type, choices=param.choices,
                            default=param.default, required=param.required, metavar=param.metavar, **extra)


def build_parser(commands, groups):
    parser = argparse.ArgumentParser(
        prog="familiar", description="A local, configurable interface over the tools of your lab.")
    parser.add_argument("--version", action="version", version=f"familiar {__version__}")
    parser.add_argument("--config", metavar="FILE", help="the project's configuration file (any name)")
    parser.add_argument("--profile", metavar="NAME", help="the profile to use for this run")
    parser.add_argument("--json", action="store_true", help="print the result as JSON")
    parser.add_argument("--debug", action="store_true",
                        help="also log identifiers (boards, hosts, paths); do not share such a log publicly")
    parser.add_argument("--path", action="append", metavar="NAME=DIR",
                        help="a folder of the project for this run, e.g. --path scripts=~/dev/scripts (repeatable)")
    top = parser.add_subparsers(metavar="COMMAND")
    subparsers = {(): top}
    for command in commands:
        words = command.name.split()
        for depth in range(1, len(words)):
            key = tuple(words[:depth])
            if key not in subparsers:
                group = subparsers[key[:-1]].add_parser(key[-1], help=groups.get(" ".join(key), ""))
                group.set_defaults(_group=group)
                subparsers[key] = group.add_subparsers(metavar="COMMAND")
        sub = subparsers[tuple(words[:-1])].add_parser(words[-1], help=command.help, description=command.help)
        for param in command.params:
            _add_param(sub, param)
        sub.set_defaults(_command=command)
    return parser


def main(argv=None):
    from . import commands

    parser = build_parser(commands.COMMANDS, commands.GROUPS)
    argv = sys.argv[1:] if argv is None else list(argv)
    extra = None
    if "--" in argv:  # what follows goes to the program as it is
        cut = argv.index("--")
        argv, extra = argv[:cut], argv[cut + 1:]
    args = parser.parse_args(argv)
    args.extra = extra
    command = getattr(args, "_command", None)
    if command is None:
        (getattr(args, "_group", None) or parser).print_help(sys.stderr)
        return EXIT_USAGE
    if extra is not None and not command.extra:
        print(f"familiar: {command.name} takes no arguments after --", file=sys.stderr)
        return EXIT_USAGE
    ctx = None
    try:
        ctx = context.open_context(args)
        if args.debug:
            print(DEBUG_WARNING, file=sys.stderr)
            ctx.log.debug("debug mode: identifiers are logged")
        ctx.log.info("start: familiar %s, %s, profile %s (chosen by %s)", __version__, command.name, ctx.profile,
                     ctx.chosen_by)
        if ctx.flag_paths:
            ctx.log.info("paths from --path: %s", ", ".join(sorted(ctx.flag_paths)))
            ctx.log.debug("--path: %s", ctx.flag_paths)
        if ctx.project_path:
            ctx.log.info("project configuration: %s", ctx.project_path.name)
            ctx.log.debug("project configuration path: %s", ctx.project_path)
        code = command.handler(ctx, args) or EXIT_OK
        ctx.log.info("end: %s, exit code %d", command.name, code)
        return code
    except FamiliarError as e:
        print(f"familiar: {e}", file=sys.stderr)
        if ctx:
            # The message may hold paths (identifiers): only its kind goes in the log, the text with --debug.
            ctx.log.error("end: %s failed (%s), exit code %d", command.name, type(e).__name__, e.exit_code)
            ctx.log.debug("error: %s", e)
        return e.exit_code
    finally:
        if ctx:
            log.close(ctx.log)
