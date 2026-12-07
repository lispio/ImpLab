# SPDX-License-Identifier: Apache-2.0
import io
import stat

import pytest

from familiar import ask, paths, trust
from familiar.errors import UsageError


def test_a_file_is_trusted_until_it_changes(home):
    path = home / "familiar.toml"
    path.write_text("a")
    assert not trust.is_trusted("default", path)
    trust.trust("default", path)
    assert trust.is_trusted("default", path)
    path.write_text("b")
    assert not trust.is_trusted("default", path)


def test_trust_is_per_profile_and_private(home):
    path = home / "familiar.toml"
    path.write_text("a")
    trust.trust("lab", path)
    assert trust.is_trusted("lab", path) and not trust.is_trusted("default", path)
    stored = paths.config_dir() / "trust" / "lab.json"
    assert stat.S_IMODE(stored.stat().st_mode) == 0o600


class Terminal(io.StringIO):
    def isatty(self):
        return True


def test_confirm_asks_in_a_terminal():
    err = io.StringIO()
    assert ask.confirm("Trust it?", stdin=Terminal("y\n"), stderr=err)
    assert err.getvalue() == "Trust it? [y/N] "
    assert not ask.confirm("Trust it?", stdin=Terminal("\n"), stderr=io.StringIO())
    assert not ask.confirm("Trust it?", stdin=Terminal("no\n"), stderr=io.StringIO())


def test_confirm_without_a_terminal_needs_yes():
    with pytest.raises(UsageError, match="run it in a terminal, or add --yes"):
        ask.confirm("Trust it?", stdin=io.StringIO("y\n"))
    assert ask.confirm("Trust it?", yes=True, stdin=io.StringIO())


def test_choose_in_a_terminal_asks_until_the_answer_is_a_number_of_the_list():
    err = io.StringIO()
    assert ask.choose("Which one?", ["a", "b"], "give it", stdin=Terminal("x\n3\n2\n"), stderr=err) == 1
    assert "  1) a\n  2) b\n" in err.getvalue()
    with pytest.raises(UsageError, match="no answer"):
        ask.choose("Which one?", ["a"], "give it", stdin=Terminal(""), stderr=io.StringIO())


def test_choose_without_a_terminal_says_how_to_give_the_answer():
    with pytest.raises(UsageError, match="Which one\\? needs your answer: run it in a terminal, or give it"):
        ask.choose("Which one?", ["a", "b"], "give it", stdin=io.StringIO())
