# SPDX-License-Identifier: Apache-2.0
"""Choosing the board a command works on.

    --board NAME   a board of the collection
    --role ROLE    a board with this role in the profile
    --port PORT    the board on this port (also one that is not in the collection)

Without any of them: the board that is connected, if there is only one. A board that presents itself is known by
its USB serial number. A board that does not cannot be told apart from others of its type, so familiar asks which
board of the collection it is, every time (unless --board says it). Whenever more than one board fits, familiar
asks; without a terminal it refuses and says which option would choose. Never by the USB socket.
"""

from dataclasses import dataclass

from . import ask, boards, profiles
from .errors import UsageError


@dataclass(frozen=True)
class Target:
    port: boards.Port
    board: boards.Board | None  # None: not in the collection
    role: str | None

    def describe(self):
        """For messages and the log: the name and the role, never the identifier."""
        if self.board is None:
            return self.port.describe()
        return f"{self.board.name}" + (f" (role {self.role})" if self.role else "")

    def values(self):
        return {"port": self.port.device, "board": self.board.name if self.board else "", "role": self.role or ""}


def _matches(ports, collection, types, roles, board_name, role):
    """[(port, board or None, sure)]: sure is False when the board was not told by the port itself."""
    found = []
    for port in ports:
        known = boards.board_of(port, collection)
        options = [(known, True)] if known else [(b, False) for b in boards.candidates(port, collection, types)]
        if known is None and board_name is None and role is None:
            # Not in the collection (or not sure which board it is): only when nothing narrows the choice.
            options.append((None, not options))
        for board, sure in options:
            if board_name is not None and (board is None or board.name != board_name):
                continue
            if role is not None and (board is None or roles.get(board.name) != role):
                continue
            # A board that does not present itself, named with --board: the user said which board it is.
            found.append((port, board, sure or board_name is not None))
    return found


def _what(board_name, role, device):
    parts = [f"board {board_name}" if board_name else "", f"role {role}" if role else "",
             f"port {device}" if device else ""]
    return ", ".join(p for p in parts if p) or "any board"


def pick(profile, project, board_name=None, role=None, device=None):
    """The Target of a command: UsageError when nothing fits, a question when more than one does."""
    collection = boards.load()
    if board_name is not None and board_name not in collection:
        raise UsageError(f"no board '{board_name}' in the collection; see: familiar board list --all")
    types = boards.all_types(project)
    roles = profiles.roles(profile)
    ports = boards.scan()
    if device is not None:
        ports = [p for p in ports if p.device == device]
        if not ports:
            raise UsageError(f"no USB serial port {device} now; see: familiar board list")
    found = _matches(ports, collection, types, roles, board_name, role)
    if not found:
        raise UsageError(f"no connected board fits ({_what(board_name, role, device)}); see: familiar board list")
    if len(found) == 1 and found[0][2]:
        port, board, _ = found[0]
    else:
        options = []
        for port, board, sure in found:
            name = board.name if board else "a board not in the collection"
            role_text = f", role {roles[board.name]}" if board and board.name in roles else ""
            options.append(f"{name} on {port.device}{role_text}" + ("" if sure else " (it does not present itself)"))
        index = ask.choose("Which board?", options, "choose it with --board NAME or --port PORT")
        port, board, _ = found[index]
    return Target(port, board, roles.get(board.name) if board else None)
