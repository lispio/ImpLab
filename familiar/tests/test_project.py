# SPDX-License-Identifier: Apache-2.0
import os

import pytest

from familiar import project
from familiar.errors import ConfigError, UsageError

HEAD = '[familiar]\nformat = "v1"\n'

LAB = HEAD + """
[project]
workdir = ".."

[[variants.app]]
name = "small"
help = "the small one"
path = "app/small"

[[variants.app]]
name = "big"
path = "app/big"

[[commands]]
name = "build"
help = "build an application"
variant = "app"
run = ["west", "build", "{project}/{app.path}", "--name={app.name}"]

[[commands]]
name = "test"
steps = [["true"], ["make", "-j", "{cpus_half}", "{{literal}}"]]
low_priority = true

[[commands]]
name = "count"
shell = true
run = "ls {workdir} | wc -l"
"""


def load(home, text, name="familiar.toml"):
    path = home / "lab" / name
    path.parent.mkdir(exist_ok=True)
    path.write_text(text)
    return project.load(path)


def error_of(home, text):
    with pytest.raises(ConfigError) as e:
        load(home, text)
    return str(e.value)


def test_valid_file_is_read(home):
    proj = load(home, LAB)
    assert proj.folder == home / "lab" and proj.workdir == home
    assert list(proj.variants["app"]) == ["small", "big"]
    assert proj.variants["app"]["small"].help == "the small one"
    assert list(proj.commands) == ["build", "test", "count"]
    assert proj.commands["test"].low_priority and proj.commands["count"].shell


def test_file_without_commands_is_valid(home):
    proj = load(home, HEAD)
    assert proj.commands == {} and proj.variants == {} and proj.workdir == home / "lab"


def test_values_are_filled_in(home):
    proj = load(home, LAB)
    build = proj.commands["build"]
    steps = project.resolve(proj, build, project.choose_variant(proj, build, "big"))
    assert steps == [["west", "build", f"{home / 'lab'}/app/big", "--name=big"]]
    half = str(max(1, (os.cpu_count() or 1) // 2))
    assert project.resolve(proj, proj.commands["test"]) == [["true"], ["make", "-j", half, "{literal}"]]
    assert project.resolve(proj, proj.commands["count"]) == [f"ls {home} | wc -l"]


def test_a_value_with_spaces_stays_one_argument(home):
    proj = load(home, LAB.replace('path = "app/big"', 'path = "my app; rm -rf x"'))
    build = proj.commands["build"]
    step = project.resolve(proj, build, proj.variants["app"]["big"])[0]
    assert step[2] == f"{home / 'lab'}/my app; rm -rf x"
    assert f"'{step[2]}'" in project.show(step)


def test_variant_is_required_or_refused(home):
    proj = load(home, LAB)
    with pytest.raises(UsageError, match="needs a variant of 'app'"):
        project.choose_variant(proj, proj.commands["build"], None)
    with pytest.raises(UsageError, match="no variant 'huge'"):
        project.choose_variant(proj, proj.commands["build"], "huge")
    with pytest.raises(UsageError, match="takes no variant"):
        project.choose_variant(proj, proj.commands["test"], "big")


def test_a_key_missing_in_one_variant_is_an_error_when_the_file_is_read(home):
    text = LAB.replace('"--name={app.name}"', '"{app.conf}"').replace(
        'path = "app/small"', 'path = "app/small"\nconf = "x.conf"')
    assert error_of(home, text).endswith("command 'build': {app.conf}: no 'conf' in variant big")


def test_unknown_value_is_an_error(home):
    message = error_of(home, LAB.replace("{cpus_half}", "{cores}"))
    assert "command 'test': unknown value {cores}" in message and "{cpus_half}" in message


def test_value_of_another_set_is_an_error(home):
    assert "unknown value {app.path}" in error_of(home, LAB.replace("{workdir}", "{app.path}"))


def test_run_or_steps(home):
    both = HEAD + '[[commands]]\nname = "x"\nrun = ["a"]\nsteps = [["b"]]\n'
    assert error_of(home, both).endswith("command 'x': give either run or steps")
    assert "give either run or steps" in error_of(home, HEAD + '[[commands]]\nname = "x"\n')


@pytest.mark.parametrize("run", ['"make all"', "[]", "[1]", '[["a"]]'])
def test_run_must_be_a_list_of_strings(home, run):
    assert "run is a list of arguments" in error_of(home, HEAD + f'[[commands]]\nname = "x"\nrun = {run}\n')


def test_shell_run_must_be_a_string(home):
    text = HEAD + '[[commands]]\nname = "x"\nshell = true\nrun = ["a"]\n'
    assert "with shell = true, run is a string" in error_of(home, text)


def test_command_keys_and_types_are_checked(home):
    assert "unknown key 'nice'" in error_of(home, HEAD + '[[commands]]\nname = "x"\nrun = ["a"]\nnice = 19\n')
    assert "shell must be true or false" in error_of(home, HEAD + '[[commands]]\nname = "x"\nrun = ["a"]\nshell = 1\n')
    assert "no set of variants 'board'" in error_of(home, HEAD + '[[commands]]\nname = "x"\nrun = ["a"]\n'
                                                                  'variant = "board"\n')


def test_names_are_checked(home):
    assert "name is required" in error_of(home, HEAD + '[[commands]]\nrun = ["a"]\n')
    assert "name is required" in error_of(home, HEAD + '[[commands]]\nname = "a b"\nrun = ["a"]\n')
    twice = HEAD + '[[commands]]\nname = "x"\nrun = ["a"]\n[[commands]]\nname = "x"\nrun = ["b"]\n'
    assert error_of(home, twice).endswith("command 'x': this name is used twice")
    twice = HEAD + '[[variants.app]]\nname = "a"\n[[variants.app]]\nname = "a"\n'
    assert error_of(home, twice).endswith("variants.app 'a': this name is used twice")


def test_variant_values_are_strings_with_simple_keys(home):
    assert "path must be a string" in error_of(home, HEAD + '[[variants.app]]\nname = "a"\npath = 1\n')
    assert "invalid key 'Path'" in error_of(home, HEAD + '[[variants.app]]\nname = "a"\nPath = "x"\n')


def test_project_table_is_checked(home):
    assert "unknown key 'dir'" in error_of(home, HEAD + '[project]\ndir = ".."\n')
    assert "workdir must be a string" in error_of(home, HEAD + "[project]\nworkdir = 1\n")


def test_show_quotes_like_a_shell():
    assert project.show(["echo", "a b", "$x"]) == "echo 'a b' '$x'"
    assert project.show("ls | wc -l") == "ls | wc -l"
