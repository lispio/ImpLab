# SPDX-License-Identifier: Apache-2.0
"""Boards with ports put in place of the real ones; recognising real boards is a manual test."""

import json
import stat
import tomllib

import pytest

from familiar import boards, log, profiles
from familiar.cli import main
from familiar.errors import EXIT_CONFIG, EXIT_FAILED, EXIT_OK, EXIT_USAGE, ConfigError

ESP_ID = "AA:BB:CC:00:00:01"
ESP = boards.Port("/dev/ttyACM0", "303a", "1001", ESP_ID, "Espressif")
ESP2 = boards.Port("/dev/ttyACM1", "303a", "1001", "AA:BB:CC:00:00:02", "Espressif")
CH = boards.Port("/dev/ttyUSB0", "1a86", "7523", None, "QinHeng")

TYPES = """\
[familiar]
format = "v1"

[[types]]
name = "esp32c6-usb"
help = "ESP32-C6, built-in USB"
vid = "303A"
pid = "1001"
id = "usb-serial"

[[types]]
name = "ch340"
vid = "1a86"
pid = "7523"
id = "ask"
id_hint = "esptool.py --port {port} read_mac"
read_id = ["echo", "MAC on {port}"]
"""

HEAD = '[familiar]\nformat = "v1"\n'


@pytest.fixture
def ports(monkeypatch):
    connected = []
    monkeypatch.setattr(boards, "scan", lambda: list(connected))
    return connected


@pytest.fixture
def types_file():
    path = boards.types_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(TYPES)
    return path


def cli(capfd, *argv):
    code = main(list(argv))
    out, err = capfd.readouterr()
    return code, out, err


def type_error(text):
    with pytest.raises(ConfigError) as e:
        boards.parse_types("t.toml", tomllib.loads(text)["types"], "user")
    return str(e.value)


# --- types, collection, matching ----------------------------------------------------------------------------------

def test_types_are_read_with_lowercase_usb_ids(types_file):
    types = boards.all_types()
    assert (types["esp32c6-usb"].vid, types["esp32c6-usb"].source) == ("303a", "user")
    assert types["ch340"].read_id == ("echo", "MAC on {port}") and types["ch340"].read_id_resets
    assert types["ch340"].reset is None


def test_reset_of_a_type(home):
    path = home / "types.toml"
    path.write_text('[[types]]\nname = "a"\nvid = "303a"\npid = "1001"\nid = "ask"\nreset = "rts"\n'
                    '[[types]]\nname = "b"\nvid = "303a"\npid = "1002"\nid = "ask"\nreset = ["reboot", "{port}"]\n')
    types = boards.parse_types(path, tomllib.loads(path.read_text())["types"], "user")
    assert (types["a"].reset, types["b"].reset) == ("rts", ("reboot", "{port}"))


@pytest.mark.parametrize("entry, message", [
    ('name = "x"\npid = "1001"\nid = "ask"', "vid is required: 4 hex digits"),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "mac"', 'id is required: "usb-serial"'),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "ask"\nread_id = ["x", "{baud}"]', "unknown value {baud}"),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "ask"\nrestart = true', "unknown key 'restart'"),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "ask"\nreset = true', 'reset must be "rts" or a list'),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "ask"\nreset = "dtr"', 'reset is "rts" or a list of arguments'),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "ask"\nreset = []', 'reset is "rts" or a list of arguments'),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "ask"\nreset = ["r", "{board}"]', "reset: unknown value {board}"),
    ('name = "x"\nvid = "303a"\npid = "1001"\nid = "ask"\nread_id_resets = "no"', "must be true or false"),
])
def test_type_errors(entry, message):
    assert message in type_error(f"[[types]]\n{entry}\n")


def test_project_types_join_the_users_but_not_under_the_same_name(types_file, home):
    from familiar import project
    path = home / "work" / "familiar.toml"
    path.write_text(HEAD + '[[types]]\nname = "xiao"\nvid = "303a"\npid = "1001"\nid = "usb-serial"\n')
    types = boards.all_types(project.load(path))
    assert types["xiao"].source == "project" and "ch340" in types
    path.write_text(HEAD + '[[types]]\nname = "ch340"\nvid = "1a86"\npid = "7523"\nid = "ask"\n')
    with pytest.raises(ConfigError, match="type 'ch340' is defined in .* too"):
        boards.all_types(project.load(path))


def test_collection_is_saved_privately_and_read_back():
    collection = {"desk": boards.Board("desk", "esp32c6-usb", ESP_ID)}
    boards.save(collection)
    assert boards.load() == collection
    assert stat.S_IMODE(boards.boards_path().stat().st_mode) == 0o600


def test_collection_refuses_the_same_id_twice():
    boards.boards_path().parent.mkdir(parents=True, exist_ok=True)
    boards.boards_path().write_text(HEAD + f'[[boards]]\nname = "a"\ntype = "t"\nid = "{ESP_ID}"\n'
                                    f'[[boards]]\nname = "b"\ntype = "t"\nid = "{ESP_ID.lower()}"\n')
    with pytest.raises(ConfigError, match="its id is used by another board too"):
        boards.load()


def test_matching(types_file):
    types = boards.all_types()
    collection = {"desk": boards.Board("desk", "esp32c6-usb", ESP_ID.lower()),
                  "old": boards.Board("old", "ch340", "11:22:33:44:55:66")}
    assert boards.board_of(ESP, collection).name == "desk"  # the case of an id does not matter
    assert boards.board_of(ESP2, collection) is None and boards.board_of(CH, collection) is None
    assert [t.name for t in boards.types_of(CH, types)] == ["ch340"]
    assert [b.name for b in boards.candidates(CH, collection, types)] == ["old"]


@pytest.mark.parametrize("name, looks", [("aa:bb:cc:dd:ee:ff", True), ("aabbccddeeff", True),
                                         ("board-58e6c5111da8", True), ("nexus-desk", False), ("th1-2", False)])
def test_names_that_look_like_identifiers(name, looks):
    assert boards.looks_like_id(name) == looks


def test_roles_in_a_profile_are_checked():
    profiles.ensure_default()
    profiles.path_of("default").write_text(HEAD + '[roles]\ndesk = "a role"\n')
    with pytest.raises(ConfigError, match=r"\[roles\] desk"):
        profiles.load("default")


# --- familiar board ---------------------------------------------------------------------------------------------

def test_list_shows_unknown_boards_and_how_to_add_them(capfd, ports, types_file):
    ports += [ESP, CH]
    code, out, err = cli(capfd, "board", "list")
    lines = out.splitlines()
    assert code == EXIT_OK
    assert lines[0] == (f"/dev/ttyACM0: unknown board (Espressif), type esp32c6-usb, id {ESP_ID}; "
                        "add it: familiar board add NAME --port /dev/ttyACM0")
    assert lines[1].startswith("/dev/ttyUSB0: unknown board (QinHeng), type ch340 (it does not present itself)")
    ports.clear()
    assert cli(capfd, "board", "list")[1].strip() == "no USB serial port connected"


def test_add_the_only_unknown_board_and_log_its_name_only(capfd, ports, types_file):
    ports += [ESP, CH]
    code, out, err = cli(capfd, "board", "add", "desk")
    assert code == EXIT_OK and "board 'desk' added (esp32c6-usb)" in out
    assert boards.load()["desk"] == boards.Board("desk", "esp32c6-usb", ESP_ID)
    assert cli(capfd, "board", "list")[1].splitlines()[0] == "/dev/ttyACM0: desk (esp32c6-usb)"
    text = log.path_of("default").read_text()
    assert "board added: desk (esp32c6-usb)" in text and ESP_ID not in text
    ports.append(ESP2)
    assert cli(capfd, "--debug", "board", "add", "desk2", "--port", "/dev/ttyACM1")[0] == EXIT_OK
    assert "AA:BB:CC:00:00:02" in log.path_of("default").read_text()


def test_add_needs_a_port_when_several_boards_are_unknown(capfd, ports, types_file):
    ports += [ESP, ESP2]
    code, out, err = cli(capfd, "board", "add", "desk")
    assert code == EXIT_USAGE and "several unknown boards connected: give --port" in err


def test_add_a_board_that_does_not_present_itself(capfd, ports, types_file):
    ports.append(CH)
    code, out, err = cli(capfd, "board", "add", "old", "--port", "/dev/ttyUSB0")
    assert code == EXIT_USAGE and "does not present itself" in err
    assert "esptool.py --port /dev/ttyUSB0 read_mac" in err and "familiar board identify" in err
    assert cli(capfd, "board", "add", "old", "--port", "/dev/ttyUSB0", "--id", "11:22:33:44:55:66")[0] == EXIT_OK
    assert "one of old, type ch340" in cli(capfd, "board", "list")[1]


def test_add_without_a_port_needs_a_type(capfd, ports, types_file):
    assert "give --type too" in cli(capfd, "board", "add", "old", "--id", "x1")[2]
    assert cli(capfd, "board", "add", "old", "--id", "x1", "--type", "ch340")[0] == EXIT_OK
    assert "no board type 'nope'" in cli(capfd, "board", "add", "x", "--id", "x2", "--type", "nope")[2]


def test_add_refuses_a_known_board_and_a_used_name(capfd, ports, types_file):
    ports.append(ESP)
    cli(capfd, "board", "add", "desk")
    assert "in the collection already, under another name" in cli(capfd, "board", "add", "x", "--port",
                                                                   "/dev/ttyACM0")[2]
    assert "'desk' is in the collection already" in cli(capfd, "board", "add", "desk", "--id", "x",
                                                         "--type", "ch340")[2]


def test_a_name_like_an_identifier_is_allowed_with_a_warning(capfd, ports, types_file):
    ports.append(ESP)
    code, out, err = cli(capfd, "board", "add", "aabbcc000001")
    assert code == EXIT_OK and "looks like an identifier" in err


def test_no_type_for_a_port(capfd, ports):
    ports.append(ESP)
    code, out, err = cli(capfd, "board", "add", "desk")
    assert code == EXIT_USAGE and "no board type for USB 303a:1001" in err


def test_roles_follow_rename_and_go_with_remove(capfd, ports, types_file):
    ports.append(ESP)
    cli(capfd, "board", "add", "desk")
    profiles.create("other")
    assert cli(capfd, "board", "role", "desk", "nexus")[0] == EXIT_OK
    assert cli(capfd, "--profile", "other", "board", "role", "desk", "probe")[0] == EXIT_OK
    assert cli(capfd, "board", "rename", "desk", "hub")[0] == EXIT_OK
    assert profiles.roles("default") == {"hub": "nexus"} and profiles.roles("other") == {"hub": "probe"}
    assert cli(capfd, "board", "list")[1].splitlines()[0] == "/dev/ttyACM0: hub (esp32c6-usb, role nexus)"
    code, out, err = cli(capfd, "board", "remove", "hub")
    assert code == EXIT_USAGE and "add --yes" in err and "hub" in boards.load()
    assert cli(capfd, "board", "remove", "hub", "--yes")[0] == EXIT_OK
    assert boards.load() == {} and profiles.roles("default") == {} and profiles.roles("other") == {}


def test_role_must_be_one_of_the_project(capfd, ports, types_file, home):
    ports.append(ESP)
    cli(capfd, "board", "add", "desk")
    (home / "work" / "familiar.toml").write_text(HEAD + '[[roles]]\nname = "nexus"\nhelp = "the hub"\n')
    code, out, err = cli(capfd, "board", "role", "desk", "nexsu")
    assert code == EXIT_USAGE and "no role 'nexsu' in familiar.toml (roles: nexus)" in err
    assert cli(capfd, "board", "role", "desk", "nexus")[0] == EXIT_OK
    assert cli(capfd, "board", "role", "desk")[0] == EXIT_USAGE
    assert cli(capfd, "board", "role", "desk", "--clear")[0] == EXIT_OK
    assert profiles.roles("default") == {}
    assert "no board 'nope'" in cli(capfd, "board", "role", "nope", "nexus")[2]


def test_list_all_shows_boards_not_connected(capfd, ports, types_file):
    cli(capfd, "board", "add", "old", "--id", "x1", "--type", "ch340")
    rows = json.loads(cli(capfd, "--json", "board", "list", "--all")[1])
    assert [(r["board"], r["port"]) for r in rows] == [("old", None)]


def test_identify_warns_and_needs_a_yes(capfd, ports, types_file):
    ports.append(CH)
    code, out, err = cli(capfd, "board", "identify", "/dev/ttyUSB0")
    assert code == EXIT_USAGE and "The board resets" in err and "add --yes" in err
    assert "MAC on" not in out
    code, out, err = cli(capfd, "board", "identify", "/dev/ttyUSB0", "--yes")
    assert code == EXIT_OK and out == "MAC on /dev/ttyUSB0\n"
    text = log.path_of("default").read_text()
    assert "user action: read the identifier of the unknown board on /dev/ttyUSB0 (QinHeng) (ch340)" in text


def test_identify_needs_a_read_id_and_a_connected_port(capfd, ports, types_file):
    ports.append(ESP)
    assert "type 'esp32c6-usb' has no read_id" in cli(capfd, "board", "identify", "/dev/ttyACM0", "--yes")[2]
    assert "no USB serial port /dev/ttyUSB9" in cli(capfd, "board", "identify", "/dev/ttyUSB9")[2]


def test_failed_identify(capfd, ports):
    path = boards.types_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(TYPES.replace('read_id = ["echo", "MAC on {port}"]', 'read_id = ["false"]'))
    ports.append(CH)
    assert cli(capfd, "board", "identify", "/dev/ttyUSB0", "--yes")[0] == EXIT_FAILED


def test_types_list(capfd, types_file):
    code, out, err = cli(capfd, "board", "types")
    assert "esp32c6-usb  303a:1001  id: usb-serial  (user)  ESP32-C6, built-in USB" in out
    assert "    read the id: esptool.py --port {port} read_mac" in out


def test_invalid_types_file_is_a_config_error(capfd):
    boards.types_path().parent.mkdir(parents=True, exist_ok=True)
    boards.types_path().write_text(HEAD + '[[types]]\nname = "x"\n')
    assert cli(capfd, "board", "types")[0] == EXIT_CONFIG
