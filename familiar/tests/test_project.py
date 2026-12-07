# SPDX-License-Identifier: Apache-2.0
import os
from pathlib import Path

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


BUILDS = HEAD + """
[project]
workdir = ".."

[[variants.app]]
name = "small"
path = "app/small"

[[variants.app]]
name = "big"
path = "app/big"

[[commands]]
name = "build"
variant = "app"
output = "{builds}/{app.name}"
run = ["make", "-C", "{project}/{app.path}", "O={builds}/{app.name}"]

[[commands]]
name = "flash"
variant = "app"
needs = "{builds}/{app.name}/image.bin"
run = ["flasher", "{builds}/{app.name}/image.bin"]
"""


PATHS = '\n[paths]\nbuilds = "out"\nlogs = "{project}/card"\n'


def test_builds_default_project_and_profile(home):
    proj = load(home, BUILDS)
    assert (proj.builds, proj.builds_from) == (home / "build", "default")
    proj = load(home, BUILDS + PATHS)
    assert (proj.builds, proj.builds_from) == (home / "out", "project")
    proj = project.load(home / "lab" / "familiar.toml", {"builds": str(home / "ssd")})
    assert (proj.builds, proj.builds_from) == (home / "ssd", "profile")
    build = proj.commands["build"]
    assert project.resolve(proj, build, proj.variants["app"]["big"])[0][-1] == f"O={home / 'ssd'}/big"
    assert project.output_path(proj, build, proj.variants["app"]["big"]) == home / "ssd" / "big"


def test_builds_must_not_hold_the_home_folder(home, monkeypatch):
    monkeypatch.setenv("HOME", str(home))
    load(home, BUILDS)
    with pytest.raises(ConfigError, match=r"builds \(profile\): .* holds your home folder"):
        project.load(home / "lab" / "familiar.toml", {"builds": "/"})
    assert "builds (project): " in error_of(home, BUILDS + '\n[paths]\nbuilds = "."\n')
    with pytest.raises(ConfigError, match=r"builds \(--path\): .* holds your home folder"):
        project.load(home / "lab" / "familiar.toml", flag_paths={"builds": "."}, cwd=home)


# --- paths ------------------------------------------------------------------------------------------------------

def test_paths_are_taken_from_the_last_place_that_gives_them(home):
    load(home, BUILDS + PATHS)
    proj = project.load(home / "lab" / "familiar.toml", {"logs": "/media/card"}, {"builds": "b"}, cwd=home / "work")
    assert proj.paths == {"builds": home / "work" / "b", "logs": Path("/media/card")}  # --path: from the current folder
    assert proj.paths_from == {"builds": "--path", "logs": "profile"}
    proj = project.load(home / "lab" / "familiar.toml", {"logs": "copy"})
    assert proj.paths["logs"] == home / "copy"  # the profile: from workdir, like the project
    proj = project.load(home / "lab" / "familiar.toml")
    assert (proj.paths["logs"], proj.paths_from["logs"]) == (home / "lab" / "card", "project")


def test_a_path_is_a_value_of_the_commands(home):
    text = BUILDS + PATHS + '\n[[commands]]\nname = "read"\nrun = ["cat", "{logs}/a.log"]\n'
    proj = load(home, text)
    assert project.resolve(proj, proj.commands["read"]) == [["cat", f"{home / 'lab' / 'card'}/a.log"]]
    assert "unknown value {logs}" in error_of(home, text.replace(PATHS, ""))


@pytest.mark.parametrize("paths, message", [
    ('workdir = "x"', "invalid path name 'workdir'"),
    ('port = "x"', "invalid path name 'port'"),
    ('Logs = "x"', "invalid path name 'Logs'"),
    ("logs = 1", "logs must be a folder (a string)"),
    ('logs = ""', "logs must be a folder (a string)"),
    ('logs = "{builds}/x"', "logs: unknown value {builds} (in a path: {project}, {workdir})"),
])
def test_paths_are_checked(home, paths, message):
    assert message in error_of(home, HEAD + f"\n[paths]\n{paths}\n")


def test_a_bad_path_of_the_profile_or_of_the_command_line_says_where_it_is(home):
    load(home, HEAD)
    with pytest.raises(ConfigError, match=r"\[paths\] in the profile: invalid path name 'cpus'"):
        project.load(home / "lab" / "familiar.toml", {"cpus": "x"})
    with pytest.raises(ConfigError, match="--path: invalid path name 'role'"):
        project.load(home / "lab" / "familiar.toml", flag_paths={"role": "x"})


# --- arguments after -- -----------------------------------------------------------------------------------------

ARGS = HEAD + PATHS + """
[[commands]]
name = "card"
args = true
default_args = ["{logs}", "--all"]
run = ["check-card"]

[[commands]]
name = "card-sh"
shell = true
args = true
run = "check-card"
"""


def test_arguments_replace_the_default_ones(home):
    proj = load(home, ARGS)
    card = proj.commands["card"]
    assert project.resolve(proj, card) == [["check-card", f"{home / 'lab' / 'card'}", "--all"]]
    assert project.resolve(proj, card, extra=["/media/x"]) == [["check-card", "/media/x"]]
    assert project.resolve(proj, card, extra=[]) == [["check-card"]]  # -- with nothing after it: no arguments


def test_arguments_of_a_shell_command_are_quoted(home):
    proj = load(home, ARGS)
    steps = project.resolve(proj, proj.commands["card-sh"], extra=["my card", "$x"])
    assert steps == ["check-card 'my card' '$x'"]


def test_default_args_need_args_and_are_checked(home):
    assert "default_args is for a command with args = true" in error_of(home, ARGS.replace("args = true\ndefault", "default"))
    assert "default_args is a list of arguments" in error_of(home, ARGS.replace('["{logs}", "--all"]', '"{logs}"'))
    assert "unknown value {card}" in error_of(home, ARGS.replace('"{logs}", "--all"', '"{card}"'))


@pytest.mark.parametrize("output, problem", [
    ("{builds}", "inside workdir or builds (not one of them itself)"),
    ("{workdir}", "inside workdir or builds (not one of them itself)"),
    ("/tmp/elsewhere", "inside workdir or builds"),
    ("{builds}/../..", "inside workdir or builds"),
    ("{project}", "must not hold the project folder"),
])
def test_an_output_is_checked_when_the_file_is_read(home, output, problem):
    text = BUILDS.replace('output = "{builds}/{app.name}"', f'output = "{output}"')
    assert problem in error_of(home, text)


def test_an_output_with_a_variant_is_checked_for_every_variant(home):
    text = BUILDS.replace('path = "app/big"', 'path = "app/big"\ndir = ".."').replace(
        'path = "app/small"', 'path = "app/small"\ndir = "small"').replace(
        'output = "{builds}/{app.name}"', 'output = "{builds}/{app.dir}"')
    assert "output {builds}/{app.dir} (big) must be a folder inside workdir or builds" in error_of(home, text)


def test_ready_variants_are_the_ones_with_their_needs_file(home):
    proj = load(home, BUILDS)
    flash = proj.commands["flash"]
    assert project.ready(proj, flash) == []
    (home / "build" / "big").mkdir(parents=True)
    (home / "build" / "big" / "image.bin").write_text("x")
    assert [v.name for v, made in project.ready(proj, flash)] == ["big"]
    assert project.needs_path(proj, flash, proj.variants["app"]["small"]) == home / "build" / "small" / "image.bin"


def test_unknown_value_in_output_or_needs(home):
    assert "unknown value {build}" in error_of(home, BUILDS.replace("{builds}/{app.name}/image.bin", "{build}/x"))
