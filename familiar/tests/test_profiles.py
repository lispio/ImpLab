# SPDX-License-Identifier: Apache-2.0
import stat

import pytest

from familiar import profiles
from familiar.errors import ConfigError, UsageError


@pytest.mark.parametrize("name", ["lab", "Imp-Lab_2", "default"])
def test_safe_names_are_accepted(name):
    profiles.check_name(name)


@pytest.mark.parametrize("name", ["", "a b", "../x", "a/b", "ł", "a.b", "-~"])
def test_other_names_are_refused(name):
    with pytest.raises(UsageError, match="letters, digits, - and _"):
        profiles.check_name(name)


def test_default_is_made_once_and_readable_only_by_the_user():
    profiles.ensure_default()
    profiles.ensure_default()
    assert profiles.names() == ["default"]
    assert stat.S_IMODE(profiles.path_of("default").stat().st_mode) == 0o600
    assert stat.S_IMODE(profiles.folder().stat().st_mode) == 0o700
    assert profiles.load("default") == {"familiar": {"format": "v1"}}


def test_create_stores_absolute_paths(home):
    (home / "proj").mkdir()
    (home / "proj" / "lab.toml").write_text('[familiar]\nformat = "v1"\n')
    profiles.create("lab", home / "proj", home / "proj" / "lab.toml")
    assert profiles.load("lab")["profile"] == {"project": str(home / "proj"), "config": str(home / "proj" / "lab.toml")}


def test_create_refuses_an_existing_name_a_missing_folder_and_a_bad_config(home):
    profiles.create("lab")
    with pytest.raises(UsageError, match="already exists"):
        profiles.create("lab")
    with pytest.raises(UsageError, match="no such folder"):
        profiles.create("x", home / "none")
    (home / "pyproject.toml").write_text('[project]\nname = "x"\n')
    with pytest.raises(ConfigError, match="not a familiar configuration"):
        profiles.create("y", config_file=home / "pyproject.toml")
    assert profiles.names() == ["lab"]


def test_selection_order(home):
    (home / "proj" / "sub").mkdir(parents=True)
    profiles.ensure_default()
    for name in ("a", "b", "fallback"):
        profiles.create(name)
    profiles.create("proj", home / "proj")
    cwd = home / "proj" / "sub"
    user = {"familiar": {"format": "v1", "default_profile": "fallback"}}
    env = {"FAMILIAR_PROFILE": "b"}
    assert profiles.select("a", env, cwd, user) == ("a", "--profile")
    assert profiles.select(None, env, cwd, user) == ("b", "FAMILIAR_PROFILE")
    assert profiles.select(None, {}, cwd, user) == ("proj", "project folder")
    assert profiles.select(None, {}, home, user) == ("fallback", "default_profile")
    assert profiles.select(None, {}, home, {}) == ("default", "default")


def test_the_deepest_project_folder_wins(home):
    (home / "outer" / "inner" / "x").mkdir(parents=True)
    profiles.create("outer", home / "outer")
    profiles.create("inner", home / "outer" / "inner")
    assert profiles.select(None, {}, home / "outer" / "inner" / "x", {})[0] == "inner"
    assert profiles.select(None, {}, home / "outer", {})[0] == "outer"


def test_a_named_profile_must_exist(home):
    with pytest.raises(UsageError, match="no profile 'nope' \\(--profile\\)"):
        profiles.select("nope", {}, home, {})
    with pytest.raises(UsageError, match="FAMILIAR_PROFILE"):
        profiles.select(None, {"FAMILIAR_PROFILE": "nope"}, home, {})
    with pytest.raises(UsageError, match="invalid profile name"):
        profiles.select("../etc", {}, home, {})
