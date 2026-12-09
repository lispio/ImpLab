# SPDX-License-Identifier: Apache-2.0
import io
import json
import re
import stat

import pytest

from familiar import log, paths, runner, trust
from familiar.cli import main
from familiar.errors import (EXIT_CONFIG, EXIT_FAILED, EXIT_OK, EXIT_STOPPED, EXIT_USAGE, FamiliarError,
                             UsageError)

STAMPED = re.compile(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}[+-]\d\d:\d\d (.*)")

LAB = """\
[familiar]
format = "v1"

[[variants.app]]
name = "small"
help = "the small one"
path = "app/small"

[[commands]]
name = "build"
help = "build an application"
variant = "app"
run = ["echo", "building {app.path}"]

[[commands]]
name = "make"
help = "make a file"
run = ["sh", "-c", "echo made > made.txt"]

[[commands]]
name = "hello"
run = ["sh", "-c", "echo hello; echo world"]

[[commands]]
name = "fail"
steps = [["true"], ["sh", "-c", "exit 3"], ["sh", "-c", "echo never > never.txt"]]

[[commands]]
name = "wait"
run = ["sleep", "10"]

[[commands]]
name = "follow"
run = ["sleep", "10"]
endless = true
"""


# --- runner ---------------------------------------------------------------------------------------------------

def test_duration():
    assert [runner.parse_duration(t) for t in ("30s", "15m", "2h", "2d")] == [30, 900, 7200, 172800]
    for text in ("", "0s", "1w", "1.5h", "m", "10"):
        with pytest.raises(UsageError, match="invalid duration"):
            runner.parse_duration(text)


def test_save_file_is_private_and_never_overwritten(tmp_path):
    path = tmp_path / "out.log"
    runner.open_save_file(path).close()
    assert stat.S_IMODE(path.stat().st_mode) == 0o600
    with pytest.raises(UsageError, match="exists already"):
        runner.open_save_file(path)


def run_saved(steps, tmp_path, **options):
    out, save = io.BytesIO(), io.BytesIO()
    result = runner.run(steps, tmp_path, save=save, out=out, **options)
    return result, out.getvalue().decode(), save.getvalue().decode()


def test_output_goes_out_and_to_the_save_file_with_the_time(tmp_path):
    result, out, saved = run_saved([["sh", "-c", "echo hello; echo error >&2"]], tmp_path)
    assert result == runner.Result("ok")
    assert out == "hello\nerror\n"
    assert [STAMPED.fullmatch(line)[1] for line in saved.splitlines()] == ["hello", "error"]


def test_steps_stop_at_the_first_failure(tmp_path):
    result, out, saved = run_saved([["true"], ["sh", "-c", "exit 3"], ["echo", "never"]], tmp_path)
    assert result == runner.Result("failed", 2, 3)
    assert "never" not in out


def test_shell_steps(tmp_path):
    result, out, saved = run_saved(["echo abc | tr a x"], tmp_path, shell=True)
    assert result.status == "ok" and out == "xbc\n"


def test_steps_run_in_the_workdir(tmp_path):
    assert run_saved([["pwd"]], tmp_path)[1] == f"{tmp_path}\n"


def test_low_priority(tmp_path):
    assert run_saved([["nice"]], tmp_path, low_priority=True)[1] == "19\n"


def test_duration_stops_the_program(tmp_path):
    result, out, saved = run_saved([["sleep", "10"], ["echo", "never"]], tmp_path, duration=1)
    assert result.status == "stopped" and result.step == 1
    assert "never" not in out


def test_missing_program(tmp_path):
    with pytest.raises(FamiliarError, match="step 1: program not found: no-such-program-here"):
        runner.run([["no-such-program-here"]], tmp_path)


def test_without_a_save_file_the_program_writes_to_the_terminal_itself(tmp_path, capfd):
    assert runner.run([["echo", "direct"]], tmp_path) == runner.Result("ok")
    assert capfd.readouterr().out == "direct\n"


# --- familiar run -----------------------------------------------------------------------------------------------

@pytest.fixture
def lab(home):
    path = home / "work" / "familiar.toml"
    path.write_text(LAB)
    return path


def cli(capfd, *argv):
    code = main(list(argv))
    out, err = capfd.readouterr()
    return code, out, err


def test_without_a_project_there_is_nothing_to_run(capfd):
    code, out, err = cli(capfd, "run")
    assert code == EXIT_CONFIG and "no project configuration" in err


def test_list_of_commands_and_variants(capfd, lab):
    code, out, err = cli(capfd, "run")
    assert code == EXIT_OK and out.splitlines()[0] == "build   build an application"
    rows = json.loads(cli(capfd, "--json", "run", "--list")[1])
    assert [r["name"] for r in rows] == ["build", "make", "hello", "fail", "wait", "follow"]
    code, out, err = cli(capfd, "run", "build", "--list")
    assert out.strip() == "small  the small one"


def test_dry_run_shows_the_steps_and_runs_nothing(capfd, lab, home):
    code, out, err = cli(capfd, "run", "make", "--dry-run")
    assert code == EXIT_OK and "sh -c 'echo made > made.txt'" in out
    data = json.loads(cli(capfd, "--json", "run", "build", "small", "--dry-run")[1])
    assert data["steps"] == [["echo", "building app/small"]]
    assert not (home / "work" / "made.txt").exists()
    assert not trust.is_trusted("default", lab)


def test_wrong_command_or_variant_is_a_usage_error(capfd, lab):
    assert "no command 'nope'" in cli(capfd, "run", "nope")[2]
    assert cli(capfd, "run", "build")[0] == EXIT_USAGE
    assert "no variant 'big'" in cli(capfd, "run", "build", "big")[2]


def test_an_untrusted_file_is_not_run_without_a_terminal(capfd, lab, home):
    code, out, err = cli(capfd, "run", "make")
    assert code == EXIT_USAGE and "add --yes" in err
    assert "defines these commands" in err and "sh -c 'echo made > made.txt'" in err
    assert not (home / "work" / "made.txt").exists()


def test_yes_trusts_the_file_until_it_changes(capfd, lab, home):
    assert cli(capfd, "run", "make", "--yes")[0] == EXIT_OK
    assert (home / "work" / "made.txt").read_text() == "made\n"
    assert cli(capfd, "run", "make")[0] == EXIT_OK
    lab.write_text(LAB + "\n# changed\n")
    assert cli(capfd, "run", "make")[0] == EXIT_USAGE
    assert "configuration trusted: familiar.toml" in log.path_of("default").read_text()


def test_config_trust_and_check(capfd, lab):
    assert json.loads(cli(capfd, "--json", "config", "check")[1])["project_trusted"] is False
    assert cli(capfd, "config", "trust")[0] == EXIT_USAGE
    code, out, err = cli(capfd, "config", "trust", "--yes")
    assert code == EXIT_OK and "is trusted now" in out
    assert "is trusted already" in cli(capfd, "config", "trust")[1]
    assert json.loads(cli(capfd, "--json", "config", "check")[1])["project_trusted"] is True


def test_a_failing_step_fails_the_run(capfd, lab, home):
    code, out, err = cli(capfd, "run", "fail", "--yes")
    assert code == EXIT_FAILED and "fail: step 2 of 3 failed with exit code 3" in err
    assert not (home / "work" / "never.txt").exists()


def test_save_to_a_new_file_of_the_profile(capfd, lab, home):
    code, out, err = cli(capfd, "run", "hello", "--yes", "--save")
    assert code == EXIT_OK and out == "hello\nworld\n"
    [saved] = (paths.data_dir() / "default").iterdir()
    assert re.fullmatch(r"hello-\d{4}-\d\d-\d\dT\d\d-\d\d-\d\d\.log", saved.name)
    assert stat.S_IMODE(saved.stat().st_mode) == 0o600
    assert [STAMPED.fullmatch(line)[1] for line in saved.read_text().splitlines()] == ["hello", "world"]
    text = log.path_of("default").read_text()
    assert f"output saved to {saved.name}" in text and str(home) not in text


def test_save_to_a_given_file_never_overwrites(capfd, lab, home):
    target = home / "out.log"
    assert cli(capfd, "run", "hello", "--yes", "--save", str(target))[0] == EXIT_OK
    code, out, err = cli(capfd, "run", "hello", "--yes", "--save", str(target))
    assert code == EXIT_USAGE and "exists already" in err


def test_duration_stops_the_run(capfd, lab):
    code, out, err = cli(capfd, "run", "wait", "--yes", "--duration", "1s")
    assert code == EXIT_STOPPED and "stopped after 1s (--duration)" in err
    assert cli(capfd, "run", "wait", "--yes", "--duration", "1w")[0] == EXIT_USAGE


def test_a_long_save_gets_a_warning_with_the_free_space(capfd, lab):
    code, out, err = cli(capfd, "run", "wait", "--yes", "--save", "--duration", "1s")
    assert code == EXIT_STOPPED and "may grow large" not in err
    code, out, err = cli(capfd, "run", "follow", "--yes", "--save", "--duration", "1s")
    assert "may grow large" not in err  # endless, but with an end given
    write_user_config('[save]\nwarn_after = "1s"\n')
    code, out, err = cli(capfd, "run", "wait", "--yes", "--save", "--duration", "2s")
    assert code == EXIT_STOPPED
    assert "warning: the saved output may grow large: it may run for a long time" in err and "GiB" in err
    assert "long save: longer than warn_after" in log.path_of("default").read_text()


def test_an_endless_save_without_duration_gets_a_warning(capfd, lab, home, monkeypatch):
    monkeypatch.setattr(runner, "run", lambda *a, **k: runner.Result("ok"))  # it would never end
    code, out, err = cli(capfd, "run", "follow", "--yes", "--save", str(home / "1.log"))
    assert code == EXIT_OK and "the file grows until you stop it (Ctrl+C)" in err
    code, out, err = cli(capfd, "run", "hello", "--yes", "--save", str(home / "2.log"))
    assert "may grow large" not in err  # it ends by itself
    write_user_config('[save]\nwarn_after = "off"\n')
    assert "may grow large" not in cli(capfd, "run", "follow", "--yes", "--save", str(home / "3.log"))[2]


def test_warn_after_is_checked(capfd, lab):
    write_user_config('[save]\nwarn_after = "a day"\n')
    code, out, err = cli(capfd, "run")
    assert code == EXIT_CONFIG and "[save] warn_after must be a time like 24h or 2d" in err


def write_user_config(text):
    path = paths.config_dir() / "config.toml"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('[familiar]\nformat = "v1"\n' + text)


# --- arguments after -- -----------------------------------------------------------------------------------------

ARGS = LAB + """
[paths]
logs = "card"

[[commands]]
name = "show"
args = true
default_args = ["{logs}"]
run = ["echo", "show"]
"""


def test_arguments_after_two_dashes_replace_the_default_ones(capfd, lab, home):
    lab.write_text(ARGS)
    assert cli(capfd, "run", "show", "--yes")[1] == f"show {home / 'work' / 'card'}\n"
    assert cli(capfd, "run", "show", "--yes", "--", "/media/x", "--all")[1] == "show /media/x --all\n"
    assert cli(capfd, "run", "show", "--yes", "--")[1] == "show\n"
    assert cli(capfd, "--path", "logs=copy", "run", "show")[1] == f"show {home / 'work' / 'copy'}\n"


def test_arguments_only_for_a_command_with_args(capfd, lab):
    code, out, err = cli(capfd, "run", "hello", "--yes", "--", "x")
    assert code == EXIT_USAGE and "command 'hello' takes no arguments after --" in err


def test_two_dashes_only_for_familiar_commands_that_take_arguments(capfd, lab):
    code, out, err = cli(capfd, "config", "check", "--", "x")
    assert code == EXIT_USAGE and "takes no arguments after --" in err


def test_a_single_step_that_fails_says_its_exit_code(capfd, lab):
    lab.write_text(LAB + '\n[[commands]]\nname = "one"\nrun = ["sh", "-c", "exit 4"]\n')
    code, out, err = cli(capfd, "run", "one", "--yes")
    assert code == EXIT_FAILED and "one: failed with exit code 4" in err
