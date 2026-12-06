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
