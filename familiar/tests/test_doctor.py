# SPDX-License-Identifier: Apache-2.0
"""familiar doctor: it reads and checks only. Ports are put in place of the real ones; the access to real ports and
the groups of a real system are a manual test."""

import json

import pytest

from familiar import boards, doctor, log, profiles
from familiar.cli import main
from familiar.errors import EXIT_FAILED, EXIT_OK

ESP = boards.Port("/dev/ttyACM0", "303a", "1001", "AA:BB:CC:00:00:01", "Espressif")
CH = boards.Port("/dev/ttyUSB0", "1a86", "7523", None, "QinHeng")

LAB = """\
[familiar]
format = "v1"

[paths]
scripts = "{project}/scripts"
logs = "card"

[[types]]
name = "esp"
vid = "303a"
pid = "1001"
id = "usb-serial"
reset = ["no-such-reboot-x", "{port}"]

[[roles]]
name = "nexus"

[[variants.app]]
name = "small"
tool = "sh"

[[variants.app]]
name = "big"
tool = "no-such-tool-x"

[[commands]]
name = "build"
variant = "app"
run = ["{app.tool}", "-c", "true"]

[[commands]]
name = "local"
run = ["./tools/make-it"]

[[commands]]
name = "flash"
board = true
run = ["{workdir}/tools/flash", "{port}"]

[[commands]]
name = "count"
shell = true
run = "ls | wc -l"
"""


@pytest.fixture
def lab(home, monkeypatch):
    (home / "work" / "familiar.toml").write_text(LAB)
    connected = []
    monkeypatch.setattr(boards, "scan", lambda: list(connected))
    return connected


def cli(capfd, *argv):
    code = main(list(argv))
    out, err = capfd.readouterr()
    return code, out, err


def findings(capfd, *argv):
    return json.loads(cli(capfd, "--json", "doctor", *argv)[1])


def of(rows, check):
    return [(r["status"], r["message"]) for r in rows if r["check"] == check]


def tool(home, name, executable=True):
    path = home / "work" / "tools" / name
    path.parent.mkdir(exist_ok=True)
    path.write_text("#!/bin/sh\n")
    path.chmod(0o755 if executable else 0o644)


def test_without_a_project_everything_is_fine(capfd, home, monkeypatch):
    monkeypatch.setattr(boards, "scan", lambda: [])
    code, out, err = cli(capfd, "doctor")
    assert code == EXIT_OK and out.splitlines()[-1] == "all OK"
    assert "info     no project configuration" in out and "info     no USB serial port connected" in out


def test_programs_are_found_or_named_with_who_uses_them(capfd, lab, home):
    tool(home, "flash", executable=False)
    rows = of(findings(capfd), "programs")
    assert ("problem", "program not found in PATH: no-such-tool-x (used by command 'build')") in rows
    assert ("problem", f"program not executable: {home / 'work' / 'tools' / 'flash'} (used by command 'flash')") in rows
    assert ("problem", "program not found in PATH: no-such-reboot-x (used by board type 'esp' (reset))") in rows
    assert ("problem", "program not found: ./tools/make-it (used by command 'local')") in rows
    assert ("info", "not checked (shell = true): count") in rows
    assert not any(": sh (" in message for _, message in rows)  # the variant small uses sh: it is there


ALL_FOUND = LAB.replace("no-such-tool-x", "sh").replace("no-such-reboot-x", "true")


def test_all_programs_found(capfd, lab, home):
    (home / "work" / "familiar.toml").write_text(ALL_FOUND)
    for name in ("make-it", "flash"):
        tool(home, name)
    assert ("ok", "programs: all 4 found") in of(findings(capfd), "programs")


def test_missing_paths_builds_is_only_info_scripts_a_warning(capfd, lab, home):
    rows = of(findings(capfd), "paths")
    assert ("info", f"path builds: {home / 'work' / 'build'} does not exist yet (the first build makes it)") in rows
    assert ("warning", f"path scripts: {home / 'work' / 'scripts'} does not exist: familiar script does not "
                       "work") in rows
    assert ("warning", f"path logs: {home / 'work' / 'card'} does not exist: the commands with {{logs}} may "
                       "fail") in rows
    (home / "work" / "scripts").mkdir()
    (home / "work" / "card").write_text("a file")
    rows = of(findings(capfd), "paths")
    assert ("ok", f"path scripts: {home / 'work' / 'scripts'}") in rows
    assert ("problem", f"path logs: {home / 'work' / 'card'} is not a folder") in rows


def test_trust_is_a_warning_and_problems_fail_the_run(capfd, lab, home):
    code, out, err = cli(capfd, "doctor")
    assert code == EXIT_FAILED and "warning  familiar.toml is not trusted" in out
    assert "; read its commands and trust it: familiar config trust" in out
    assert out.splitlines()[-1].endswith("problem(s), 3 warning(s)")
    assert cli(capfd, "config", "trust", "--yes")[0] == EXIT_OK
    assert ("ok", "familiar.toml is trusted") in of(findings(capfd), "trust")


def test_only_warnings_do_not_fail_the_run(capfd, lab, home):
    (home / "work" / "familiar.toml").write_text(ALL_FOUND)
    for name in ("make-it", "flash"):
        tool(home, name)
    code, out, err = cli(capfd, "doctor")
    assert code == EXIT_OK and "0 problem(s)" in out


def test_ports_and_boards(capfd, lab, home, monkeypatch):
    lab += [ESP, CH]
    monkeypatch.setattr(doctor, "_accessible", lambda device: device != "/dev/ttyUSB0")
    boards.save({"desk": boards.Board("desk", "esp", ESP.serial), "old": boards.Board("old", "gone", "x")})
    rows = findings(capfd)
    assert ("problem", "no access to /dev/ttyUSB0") in of(rows, "ports")
    hint = [r["hint"] for r in rows if r["message"] == "no access to /dev/ttyUSB0"][0]
    assert "log in again" in hint or "ls -l /dev/ttyUSB0" in hint
    assert of(rows, "boards") == [
        ("warning", "board old: its type 'gone' is not defined"),
        ("info", "board desk has no role in profile default"),
        ("warning", "/dev/ttyUSB0: no board type for USB 1a86:7523")]
    profiles.set_role("default", "desk", "nexus")
    assert ("info", "board desk has no role in profile default") not in of(findings(capfd), "boards")


def test_an_invalid_board_types_file_is_a_problem_not_a_stop(capfd, lab, home):
    path = boards.types_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('[familiar]\nformat = "v1"\n[[types]]\nname = "x"\n')
    code, out, err = cli(capfd, "doctor")
    assert code == EXIT_FAILED and "problem  " in out and "vid is required" in out
    assert "python " in out  # the other checks still ran


def test_missing_pyserial_skips_ports(monkeypatch, home):
    import importlib.metadata

    def version(name):
        raise importlib.metadata.PackageNotFoundError(name)
    monkeypatch.setattr(importlib.metadata, "version", version)
    [finding] = doctor.check_python()
    assert finding.status == "problem" and "pyserial not installed" in finding.message


def test_the_log_has_the_summary_and_no_paths(capfd, lab, home):
    cli(capfd, "doctor")
    text = log.path_of("default").read_text()
    assert "doctor: 4 problem(s), 3 warning(s)" in text and str(home) not in text
