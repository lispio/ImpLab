# SPDX-License-Identifier: Apache-2.0
"""Boards: their types, the user's collection and the ports they are connected to.

Board types say how familiar recognises a board and where its identifier comes from. They are written by the
user in ~/.config/familiar/board-types.toml, and a project may bring its own in its configuration ([[types]]);
the same name in both is an error.

    [[types]]
    name = "esp32c6-usb"
    help = "ESP32-C6, built-in USB JTAG/serial"
    vid = "303a"                    # USB vendor and product ID (hex), as lsusb shows them
    pid = "1001"
    id = "usb-serial"               # the board presents itself: its identifier is the USB serial number
    # id = "ask"                    # it does not (e.g. CH340): familiar asks which board of the collection it is
    id_hint = "esptool.py --port {port} read_mac"            # how the user reads the identifier
    read_id = ["esptool.py", "--port", "{port}", "read_mac"] # what familiar board identify runs
    read_id_resets = true           # reading it resets the board (default: true)
    reset = "rts"                   # how familiar board monitor --reset restarts it: "rts" (familiar pulses
                                    # the RTS line, as esptool does), or a command: ["picotool", "reboot", "-f"]

The collection is the user's boards, one list for every project: ~/.config/familiar/boards.toml, written by
familiar (familiar board add, rename, remove), readable only by the user:

    [[boards]]
    name = "nexus-desk"             # the name the user gives; the logs use only this name
    type = "esp32c6-usb"
    id = "..."                      # the identifier: a USB serial number, a MAC address, ...

The role of a board (what it is in one project) is kept in the profile ([roles]), see familiar.profiles.
A board is never recognised by the USB socket it is in: the same board may be in any socket.
"""

import json
import re
from dataclasses import dataclass

from . import config, paths
from .errors import ConfigError, UsageError
from .template import placeholders

NAME = re.compile(r"[A-Za-z0-9_-]+")
_HEX4 = re.compile(r"[0-9A-Fa-f]{4}")
ID_MODES = ("usb-serial", "ask")
TYPES_FILE = "board-types.toml"
BOARDS_FILE = "boards.toml"
_TYPE_KEYS = {"name": str, "help": str, "vid": str, "pid": str, "id": str, "id_hint": str, "read_id": list,
              "read_id_resets": bool, "reset": (str, list)}
_BOARD_KEYS = ("name", "type", "id")
# A name that looks like an identifier: a MAC address, or a long hexadecimal number (a serial number).
_LOOKS_LIKE_ID = re.compile(r"([0-9A-Fa-f]{2}[:-]?){5}[0-9A-Fa-f]{2}|[0-9A-Fa-f]{8,}")


@dataclass(frozen=True)
class BoardType:
    name: str
    help: str
    vid: str  # lowercase hex
    pid: str
    id: str  # "usb-serial" or "ask"
    id_hint: str
    read_id: tuple  # argument templates; empty: none
    read_id_resets: bool
    source: str  # "user" or "project"
    reset: str | tuple | None = None  # "rts", argument templates, or None: familiar cannot reset it


@dataclass(frozen=True)
class Board:
    name: str
    type: str
    id: str


@dataclass(frozen=True)
class Port:
    device: str
    vid: str  # lowercase hex
    pid: str
    serial: str | None
    manufacturer: str | None

    def describe(self):
        """For messages and the log: the port and the maker, never the identifier."""
        return f"unknown board on {self.device}" + (f" ({self.manufacturer})" if self.manufacturer else "")


def check_name(name, what="board"):
    if not NAME.fullmatch(name):
        raise UsageError(f"invalid {what} name '{name}': use only letters, digits, - and _")


def looks_like_id(name, board_id=None):
    return bool(_LOOKS_LIKE_ID.search(name)) or (board_id is not None and name.casefold() == board_id.casefold())


def _fail(path, where, message):
    raise ConfigError(f"{path}: {where}: {message}")


def parse_types(path, entries, source):
    """The board types of one file: [[types]] entries."""
    if not isinstance(entries, list) or not all(isinstance(e, dict) for e in entries):
        _fail(path, "types", "must be a list of entries: [[types]]")
    types = {}
    for number, entry in enumerate(entries, 1):
        name = entry.get("name")
        if not isinstance(name, str) or not NAME.fullmatch(name):
            _fail(path, f"types entry {number}", "name is required: letters, digits, - and _")
        where = f"type '{name}'"
        if name in types:
            _fail(path, where, "this name is used twice")
        for key, value in entry.items():
            if key not in _TYPE_KEYS:
                _fail(path, where, f"unknown key '{key}' (allowed: {', '.join(sorted(_TYPE_KEYS))})")
            if not isinstance(value, _TYPE_KEYS[key]):
                kind = {str: "a string", list: "a list of strings", bool: "true or false",
                        (str, list): '"rts" or a list of arguments'}[_TYPE_KEYS[key]]
                _fail(path, where, f"{key} must be {kind}")
        for key in ("vid", "pid"):
            if not _HEX4.fullmatch(entry.get(key, "")):
                _fail(path, where, f"{key} is required: 4 hex digits, e.g. {key} = \"303a\" (see lsusb)")
        if entry.get("id") not in ID_MODES:
            _fail(path, where, 'id is required: "usb-serial" (the board presents itself) or "ask"')
        read_id = entry.get("read_id", [])
        if not all(isinstance(a, str) for a in read_id) or (read_id == [] and "read_id" in entry):
            _fail(path, where, 'read_id is a list of arguments, e.g. ["esptool.py", "--port", "{port}", "read_mac"]')
        reset = entry.get("reset")
        if isinstance(reset, str) and reset != "rts":
            _fail(path, where, 'reset is "rts" or a list of arguments, e.g. ["picotool", "reboot", "-f"]')
        if isinstance(reset, list) and (not reset or not all(isinstance(a, str) for a in reset)):
            _fail(path, where, 'reset is "rts" or a list of arguments, e.g. ["picotool", "reboot", "-f"]')
        for key_name, templates in (("read_id", read_id), ("reset", reset if isinstance(reset, list) else [])):
            for template in templates:
                for key in placeholders(template):
                    if key != "port":
                        _fail(path, where, f"{key_name}: unknown value {{{key}}} (known: {{port}})")
        types[name] = BoardType(name, entry.get("help", ""), entry["vid"].lower(), entry["pid"].lower(),
                                entry["id"], entry.get("id_hint", ""), tuple(read_id),
                                entry.get("read_id_resets", True), source,
                                tuple(reset) if isinstance(reset, list) else reset)
    return types


def parse_roles(path, entries):
    """The roles a project allows: [[roles]] entries with name and help."""
    if not isinstance(entries, list) or not all(isinstance(e, dict) for e in entries):
        _fail(path, "roles", "must be a list of entries: [[roles]]")
    roles = {}
    for number, entry in enumerate(entries, 1):
        name = entry.get("name")
        if not isinstance(name, str) or not NAME.fullmatch(name):
            _fail(path, f"roles entry {number}", "name is required: letters, digits, - and _")
        if name in roles:
            _fail(path, f"role '{name}'", "this name is used twice")
        for key, value in entry.items():
            if key not in ("name", "help"):
                _fail(path, f"role '{name}'", f"unknown key '{key}' (allowed: help, name)")
            if not isinstance(value, str):
                _fail(path, f"role '{name}'", f"{key} must be a string")
        roles[name] = entry.get("help", "")
    return roles


def types_path():
    return paths.config_dir() / TYPES_FILE


def boards_path():
    return paths.config_dir() / BOARDS_FILE


def all_types(project=None):
    """The types of the user and of the project; the same name in both is an error."""
    path = types_path()
    types = {}
    if path.is_file():
        types = parse_types(path, config.load(path, "board-types").get("types", []), "user")
    if project is not None:
        for name, board_type in project.types.items():
            if name in types:
                raise ConfigError(f"{project.path}: type '{name}' is defined in {path} too; "
                                  "rename one of them")
            types[name] = board_type
    return types


def load():
    """The collection: {name: Board}."""
    path = boards_path()
    if not path.is_file():
        return {}
    entries = config.load(path, "boards").get("boards", [])
    if not isinstance(entries, list) or not all(isinstance(e, dict) for e in entries):
        _fail(path, "boards", "must be a list of entries: [[boards]]")
    collection, ids = {}, set()
    for number, entry in enumerate(entries, 1):
        for key in _BOARD_KEYS:
            if not isinstance(entry.get(key), str) or not entry[key]:
                _fail(path, f"boards entry {number}", f"{key} is required (a string)")
        for key in entry:
            if key not in _BOARD_KEYS:
                _fail(path, f"board '{entry['name']}'", f"unknown key '{key}' (allowed: id, name, type)")
        if not NAME.fullmatch(entry["name"]):
            _fail(path, f"boards entry {number}", "name: letters, digits, - and _")
        if entry["name"] in collection:
            _fail(path, f"board '{entry['name']}'", "this name is used twice")
        if entry["id"].casefold() in ids:
            _fail(path, f"board '{entry['name']}'", "its id is used by another board too")
        ids.add(entry["id"].casefold())
        collection[entry["name"]] = Board(entry["name"], entry["type"], entry["id"])
    return collection


def save(collection):
    lines = ["# The collection of boards, written by familiar (familiar board add, rename, remove).",
             "# Changes by hand are kept, comments are not.", "", "[familiar]",
             f"format = {json.dumps(config.FORMAT_TEXT)}"]
    for board in collection.values():
        lines += ["", "[[boards]]", f"name = {json.dumps(board.name)}", f"type = {json.dumps(board.type)}",
                  f"id = {json.dumps(board.id)}"]
    paths.write_private(boards_path(), "\n".join(lines) + "\n")


def scan():
    """The USB serial ports connected now, sorted by device (ports without USB, e.g. ttyS0, are left out)."""
    from serial.tools import list_ports

    ports = [Port(p.device, f"{p.vid:04x}", f"{p.pid:04x}", p.serial_number or None, p.manufacturer or None)
             for p in list_ports.comports() if p.vid is not None]
    return sorted(ports, key=lambda p: p.device)


def types_of(port, types):
    """The types whose USB IDs the port has."""
    return [t for t in types.values() if (t.vid, t.pid) == (port.vid, port.pid)]


def board_of(port, collection):
    """The board of the collection on this port, by the USB serial number; None if it is not known."""
    if not port.serial:
        return None
    for board in collection.values():
        if board.id.casefold() == port.serial.casefold():
            return board
    return None


def candidates(port, collection, types):
    """For a board that does not present itself: the boards of the collection it may be."""
    names = {t.name for t in types_of(port, types) if t.id == "ask"}
    return [b for b in collection.values() if b.type in names]
