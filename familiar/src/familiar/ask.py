# SPDX-License-Identifier: Apache-2.0
"""Asking the user before something that needs their decision.

In a terminal familiar asks and waits for y. Without a terminal (a script, a pipe) it never decides for the user:
the action needs --yes, given on purpose, or it is refused.
"""

import sys

from .errors import UsageError


def confirm(question, yes=False, stdin=None, stderr=None):
    stdin = sys.stdin if stdin is None else stdin
    stderr = sys.stderr if stderr is None else stderr
    if yes:
        return True
    if not stdin.isatty():
        raise UsageError(f"{question} needs your answer: run it in a terminal, or add --yes")
    print(f"{question} [y/N] ", end="", file=stderr, flush=True)
    answer = stdin.readline().strip().lower()
    return answer in ("y", "yes")


def choose(question, options, hint, stdin=None, stderr=None):
    """The index of the option the user chooses; without a terminal: UsageError with the hint how to say it."""
    stdin = sys.stdin if stdin is None else stdin
    stderr = sys.stderr if stderr is None else stderr
    if not stdin.isatty():
        raise UsageError(f"{question} needs your answer: run it in a terminal, or {hint}")
    print(question, file=stderr)
    for number, option in enumerate(options, 1):
        print(f"  {number}) {option}", file=stderr)
    while True:
        print(f"Number (1-{len(options)}): ", end="", file=stderr, flush=True)
        line = stdin.readline()
        if not line:
            raise UsageError(f"{question}: no answer")
        if line.strip().isdigit() and 1 <= int(line) <= len(options):
            return int(line) - 1
