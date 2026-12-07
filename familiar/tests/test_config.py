# SPDX-License-Identifier: Apache-2.0
import pytest

from familiar import config
from familiar.errors import ConfigError

GOOD_USER = """\
[familiar]
format = "v1"
default_profile = "lab"

[log]
max_kib = 64
backups = 2
"""


def error_of(text, kind="user"):
    with pytest.raises(ConfigError) as e:
        config.parse(text, "f.toml", kind)
    return str(e.value)


def test_valid_file_is_read():
    data = config.parse(GOOD_USER, "f.toml", "user")
    assert data["log"] == {"max_kib": 64, "backups": 2}


def test_file_without_familiar_table_is_refused():
    # e.g. pyproject.toml pointed at by mistake
    assert "not a familiar configuration" in error_of('[project]\nname = "x"\n', "project")


def test_familiar_table_without_format_is_refused():
    assert "not a familiar configuration" in error_of("[familiar]\n")


def test_newer_format_is_refused():
    message = error_of('[familiar]\nformat = "v2"\n')
    assert "newer than this familiar knows" in message and "update familiar" in message


@pytest.mark.parametrize("value", ["1", '"1"', '"v0"', '"v1.1"', '"V1"', "true"])
def test_format_must_be_v_and_a_whole_number_from_1(value):
    assert error_of(f"[familiar]\nformat = {value}\n").startswith("f.toml:2: format must be v1, v2, ...")


def test_toml_syntax_error_has_the_line():
    message = error_of('[familiar]\nformat = "v1"\nbroken =\n')
    assert "invalid TOML" in message and "line 3" in message


def test_unknown_table_is_reported_with_its_line_and_the_allowed_ones():
    message = error_of('[familiar]\nformat = "v1"\n\n[logs]\nmax_kib = 1\n')
    assert message == "f.toml:4: unknown table [logs] (allowed: familiar, log, save)"


def test_unknown_key_is_reported_with_its_line_and_the_allowed_ones():
    message = error_of('[familiar]\nformat = "v1"\n[log]\nmax_kb = 64\n')
    assert message == "f.toml:4: unknown key 'max_kb' in [log] (allowed: backups, max_kib)"


def test_wrong_type_is_reported_with_its_line():
    assert error_of('[familiar]\nformat = "v1"\n[log]\nbackups = "2"\n') == (
        "f.toml:4: log.backups must be a whole number")
    assert error_of('[familiar]\nformat = "v1"\n[log]\nbackups = true\n') == (
        "f.toml:4: log.backups must be a whole number")


def test_project_file_has_its_own_schema():
    assert "unknown table [log]" in error_of('[familiar]\nformat = "v1"\n[log]\nbackups = 1\n', "project")


def test_missing_file(tmp_path):
    with pytest.raises(ConfigError, match="no such file"):
        config.load(tmp_path / "none.toml", "project")


def test_project_file_is_found_here_or_above(tmp_path):
    (tmp_path / "repo" / "a" / "b").mkdir(parents=True)
    (tmp_path / "repo" / config.PROJECT_FILE).write_text('[familiar]\nformat = "v1"\n')
    assert config.find_project_file(tmp_path / "repo" / "a" / "b") == tmp_path / "repo" / config.PROJECT_FILE
    assert config.find_project_file(tmp_path) is None
