# SPDX-License-Identifier: Apache-2.0
"""familiar output list / remove, and familiar run with needs: the builds of a project."""

import json

import pytest

from familiar import log
from familiar.cli import main
from familiar.errors import EXIT_CONFIG, EXIT_FAILED, EXIT_OK, EXIT_USAGE

LAB = """\
[familiar]
format = "v1"

[[variants.app]]
name = "small"
help = "the small one"

[[variants.app]]
name = "big"

[[commands]]
name = "build"
variant = "app"
output = "{builds}/{app.name}"
run = ["sh", "-c", "mkdir -p \\"$0\\" && echo image > \\"$0/image.bin\\"", "{builds}/{app.name}"]

[[commands]]
name = "flash"
variant = "app"
needs = "{builds}/{app.name}/image.bin"
run = ["cat", "{builds}/{app.name}/image.bin"]

[[commands]]
name = "pc"
output = "{builds}/pc"
run = ["true"]
"""


@pytest.fixture
def lab(home):
    path = home / "work" / "familiar.toml"
    path.write_text(LAB)
    return path


def cli(capfd, *argv):
    code = main(list(argv))
    out, err = capfd.readouterr()
    return code, out, err


def built(home, *names):
    for name in names:
        (home / "work" / "build" / name).mkdir(parents=True, exist_ok=True)
        (home / "work" / "build" / name / "image.bin").write_text("image " * 100)


def test_list_shows_the_outputs_that_exist(capfd, lab, home):
    assert cli(capfd, "output", "list")[1].strip() == "no outputs"
    built(home, "big", "pc")
    rows = json.loads(cli(capfd, "--json", "output", "list")[1])
    assert [(r["command"], r["variant"], r["size"]) for r in rows] == [("build", "big", 600), ("pc", None, 600)]
    code, out, err = cli(capfd, "output", "list", "build")
    assert out.startswith("build big  build/big  0.0 MiB  modified ")
    assert "has no output" in cli(capfd, "output", "list", "flash")[2]


def test_remove_some_variants(capfd, lab, home):
    built(home, "big", "small")
    code, out, err = cli(capfd, "output", "remove", "build", "big", "--yes")
    assert code == EXIT_OK and "removed 1 folder(s)" in out
    assert not (home / "work" / "build" / "big").exists() and (home / "work" / "build" / "small").exists()
    text = log.path_of("default").read_text()
    assert "outputs removed: build big (1 folder(s), 0.0 MiB)" in text and str(home) not in text
    code, out, err = cli(capfd, "output", "remove", "build", "big", "small", "--yes")
    assert "build big: no output, nothing to remove" in err and not (home / "work" / "build" / "small").exists()
    assert "no variant 'huge'" in cli(capfd, "output", "remove", "build", "huge", "--yes")[2]


def test_remove_all_of_a_command_or_of_every_command(capfd, lab, home):
    built(home, "big", "small", "pc")
    assert "give the variants of 'build' to remove, or --all" in cli(capfd, "output", "remove", "build")[2]
    assert cli(capfd, "output", "remove", "build", "--all", "--yes")[0] == EXIT_OK
    assert sorted(p.name for p in (home / "work" / "build").iterdir()) == ["pc"]
    built(home, "big")
    assert "give a COMMAND, or --all" in cli(capfd, "output", "remove")[2]
    assert cli(capfd, "output", "remove", "--all", "--yes")[0] == EXIT_OK
    assert list((home / "work" / "build").iterdir()) == []  # the builds folder itself stays
    assert cli(capfd, "output", "remove", "--all", "--yes")[1].strip() == "nothing to remove"


def test_remove_asks_first_and_dry_run_removes_nothing(capfd, lab, home):
    built(home, "big")
    code, out, err = cli(capfd, "output", "remove", "build", "big", "--dry-run")
    assert code == EXIT_OK and "would remove 1 folder(s)" in out
    code, out, err = cli(capfd, "output", "remove", "build", "big")
    assert code == EXIT_USAGE and "add --yes" in err
    assert (home / "work" / "build" / "big" / "image.bin").exists()


def test_a_link_is_removed_but_not_what_it_points_to(capfd, lab, home):
    (home / "keep").mkdir()
    (home / "keep" / "data").write_text("x")
    (home / "work" / "build").mkdir()
    (home / "work" / "build" / "big").symlink_to(home / "keep")
    assert cli(capfd, "output", "remove", "build", "big", "--yes")[0] == EXIT_OK
    assert not (home / "work" / "build" / "big").is_symlink() and (home / "keep" / "data").exists()


def test_the_builds_folder_may_be_a_link_to_another_disk(capfd, lab, home):
    (home / "ssd" / "big").mkdir(parents=True)
    (home / "work" / "build").symlink_to(home / "ssd")
    assert cli(capfd, "output", "remove", "build", "big", "--yes")[0] == EXIT_OK
    assert not (home / "ssd" / "big").exists() and (home / "ssd").is_dir()


def test_a_link_below_the_builds_folder_that_leads_out_is_refused(capfd, lab, home):
    lab.write_text(LAB.replace('output = "{builds}/{app.name}"', 'output = "{builds}/deep/{app.name}"'))
    (home / "elsewhere" / "big").mkdir(parents=True)
    (home / "work" / "build").mkdir()
    (home / "work" / "build" / "deep").symlink_to(home / "elsewhere")
    code, out, err = cli(capfd, "output", "remove", "build", "big", "--yes")
    assert code == EXIT_CONFIG and "nothing was removed" in err
    assert (home / "elsewhere" / "big").exists()


def test_builds_from_the_profile(capfd, lab, home):
    from familiar import profiles
    profiles.create("lab", home / "work")
    path = profiles.path_of("lab")
    path.write_text(path.read_text() + f'\n[paths]\nbuilds = "{home / "ssd"}"\n')
    data = json.loads(cli(capfd, "--json", "config", "check")[1])
    assert data["paths"]["builds"] == {"path": str(home / "ssd"), "from": "profile"}
    assert "path builds: " in cli(capfd, "config", "check")[1]
    assert cli(capfd, "run", "build", "big", "--yes")[0] == EXIT_OK
    assert (home / "ssd" / "big" / "image.bin").exists()


def test_builds_from_the_command_line(capfd, lab, home):
    assert cli(capfd, "--path", "builds=../usb", "run", "build", "small", "--yes")[0] == EXIT_OK
    assert (home / "usb" / "small" / "image.bin").exists()
    data = json.loads(cli(capfd, "--json", "--path", "builds=../usb", "config", "check")[1])
    assert data["paths"]["builds"] == {"path": str(home / "usb"), "from": "--path"}
    assert "paths from --path: builds" in log.path_of("default").read_text()


def test_a_path_flag_without_a_name_is_a_usage_error(capfd, lab):
    code, out, err = cli(capfd, "--path", "../usb", "run", "--list")
    assert code == EXIT_USAGE and "NAME=DIR" in err


def test_build_list_shows_every_variant_and_which_are_built(capfd, lab, home):
    built(home, "big")
    code, out, err = cli(capfd, "run", "build", "--list")
    lines = out.splitlines()
    state_width = len("built 2026-12-07 10:42  0.0 MiB")
    assert lines[0] == "small  " + "-".ljust(state_width) + "  the small one"
    assert lines[1].startswith("big    built ") and lines[1].endswith("  0.0 MiB")
    rows = json.loads(cli(capfd, "--json", "run", "build", "--built")[1])
    assert [(r["name"], r["size"]) for r in rows] == [("big", 600)]
    assert cli(capfd, "run", "build", "--built")[1].startswith("big  built ")
    assert cli(capfd, "run", "build", "--list", "--built")[1].startswith("big  built ")  # the same


def test_built_needs_a_command_with_an_output(capfd, lab, home):
    assert "nothing built for 'build'" in cli(capfd, "run", "build", "--built")[1]
    assert "--built needs a command" in cli(capfd, "run", "--built")[2]
    assert "has no output" in cli(capfd, "run", "flash", "--built")[2]


# --- run with needs ---------------------------------------------------------------------------------------------

def test_flash_list_shows_only_what_is_ready(capfd, lab, home):
    assert "nothing ready for 'flash'" in cli(capfd, "run", "flash", "--list")[1]
    built(home, "big")
    rows = json.loads(cli(capfd, "--json", "run", "flash", "--list")[1])
    assert [r["name"] for r in rows] == ["big"]


def test_a_missing_needs_file_says_how_to_make_it(capfd, lab, home):
    code, out, err = cli(capfd, "run", "flash", "small", "--yes")
    assert code == EXIT_USAGE
    assert "build/small/image.bin does not exist; make it with: familiar run build small" in err


def test_the_only_ready_variant_is_taken_and_several_need_a_choice(capfd, lab, home):
    assert "nothing ready for 'flash'" in cli(capfd, "run", "flash", "--yes")[2]
    assert cli(capfd, "run", "build", "big", "--yes")[0] == EXIT_OK
    code, out, err = cli(capfd, "run", "flash", "--yes")
    assert code == EXIT_OK and "flash: big (the only one ready)" in err and out == "image\n"
    built(home, "small")
    code, out, err = cli(capfd, "run", "flash", "--yes")
    assert code == EXIT_USAGE and "give it: familiar run flash VARIANT" in err


def test_remove_refused_by_the_user_is_a_failure(capfd, lab, home, monkeypatch):
    from familiar import ask
    built(home, "big")
    assert cli(capfd, "config", "trust", "--yes")[0] == EXIT_OK
    monkeypatch.setattr(ask, "confirm", lambda question, yes=False, **k: False)
    assert cli(capfd, "output", "remove", "build", "big")[0] == EXIT_FAILED
    assert (home / "work" / "build" / "big").exists()
