# SPDX-License-Identifier: Apache-2.0
"""familiar script list / run: the scripts of a project, from the path scripts."""

import json
import re

import pytest

from familiar import log, paths
from familiar.cli import main
from familiar.errors import EXIT_CONFIG, EXIT_FAILED, EXIT_OK, EXIT_STOPPED, EXIT_USAGE

LAB = """\
[familiar]
format = "v1"

[paths]
scripts = "{project}/scripts"
"""


@pytest.fixture
def scripts(home):
    (home / "work" / "familiar.toml").write_text(LAB)
    folder = home / "work" / "scripts"
    folder.mkdir()
    (folder / "hello.sh").write_text("#!/bin/bash\n# SPDX-License-Identifier: GPL-3.0-or-later\n"
                                     "# Say hello and the arguments.\necho hello \"$@\"\n")
    (folder / "count.py").write_text('#!/usr/bin/env python3\n"""Count the arguments.\n\nMore.\n"""\n'
                                     "import sys\nprint(len(sys.argv) - 1)\n")
    (folder / ".hidden.sh").write_text("echo hidden\n")
    (folder / "__pycache__").mkdir()
    (folder / "count.cpython-311.pyc").write_bytes(b"")
    return folder


def cli(capfd, *argv):
    code = main(list(argv))
    out, err = capfd.readouterr()
    return code, out, err


def test_list_shows_the_names_and_what_they_do(capfd, scripts):
    code, out, err = cli(capfd, "script", "list")
    assert code == EXIT_OK and out.splitlines() == ["count.py  Count the arguments.",
                                                    "hello.sh  Say hello and the arguments."]
    rows = json.loads(cli(capfd, "--json", "script", "list")[1])
    assert [r["name"] for r in rows] == ["count.py", "hello.sh"]


def test_a_script_without_a_description(capfd, scripts):
    (scripts / "bare.sh").write_text("echo bare\n")
    assert "bare.sh\n" in cli(capfd, "script", "list")[1]


def test_run_by_the_whole_name_or_without_the_suffix(capfd, scripts):
    code, out, err = cli(capfd, "script", "run", "hello.sh", "--", "a b", "c")
    assert code == EXIT_OK and out == "hello a b c\n"
    assert cli(capfd, "script", "run", "count", "--", "1", "2", "3")[1] == "3\n"  # .py without x: python
    assert "script: count.py (3 arguments)" in log.path_of("default").read_text()


def test_a_script_runs_in_the_workdir(capfd, scripts, home):
    (scripts / "where.sh").write_text("pwd\n")
    assert cli(capfd, "script", "run", "where")[1] == f"{home / 'work'}\n"


def test_names_that_are_not_one_script(capfd, scripts):
    (scripts / "count.sh").write_text("echo sh\n")
    assert "several scripts are named 'count': count.py, count.sh" in cli(capfd, "script", "run", "count")[2]
    assert "no script 'nope'" in cli(capfd, "script", "run", "nope")[2]
    code, out, err = cli(capfd, "script", "run", "../work/scripts/hello.sh")
    assert code == EXIT_USAGE and "give the name of a script in" in err


def test_a_script_that_cannot_be_run(capfd, scripts):
    (scripts / "notes.txt").write_text("text\n")
    code, out, err = cli(capfd, "script", "run", "notes.txt")
    assert code == EXIT_USAGE and "notes.txt is not executable: chmod +x it, or name it .py or .sh" in err
    (scripts / "notes.txt").chmod(0o755)
    (scripts / "notes.txt").write_text("#!/bin/sh\necho run\n")
    assert cli(capfd, "script", "run", "notes.txt")[1] == "run\n"


def test_dry_run_failure_save_and_duration(capfd, scripts, home):
    (scripts / "fail.sh").write_text("exit 5\n")
    (scripts / "slow.sh").write_text("sleep 10\n")
    code, out, err = cli(capfd, "script", "run", "hello", "--dry-run", "--", "x")
    assert code == EXIT_OK and out == f"in {home / 'work'}:\n  bash {scripts / 'hello.sh'} x\n"
    code, out, err = cli(capfd, "script", "run", "fail")
    assert code == EXIT_FAILED and "fail.sh: failed with exit code 5" in err
    assert cli(capfd, "script", "run", "slow", "--duration", "1s")[0] == EXIT_STOPPED
    assert cli(capfd, "script", "run", "hello", "--save")[0] == EXIT_OK
    [saved] = (paths.data_dir() / "default").iterdir()
    assert re.fullmatch(r"script-hello-.*\.log", saved.name) and saved.read_text().endswith(" hello\n")


def test_without_a_scripts_folder(capfd, home):
    code, out, err = cli(capfd, "script", "list")
    assert code == EXIT_CONFIG and "no scripts folder" in err
    (home / "work" / "familiar.toml").write_text(LAB)
    code, out, err = cli(capfd, "script", "list")
    assert code == EXIT_CONFIG and "is not a folder" in err


def test_another_folder_from_the_command_line_also_without_a_project(capfd, home):
    (home / "mine").mkdir()
    (home / "mine" / "own.sh").write_text("# My own script.\necho own\n")
    assert cli(capfd, "--path", "scripts=../mine", "script", "list")[1] == "own.sh  My own script.\n"
    assert cli(capfd, "--path", "scripts=../mine", "script", "run", "own")[1] == "own\n"
