# SPDX-License-Identifier: Apache-2.0
import stat

from familiar import log, paths


def mode(path):
    return stat.S_IMODE(path.stat().st_mode)


def test_one_log_per_profile_named_after_it():
    a, b = log.open_log("lab"), log.open_log("private")
    a.info("from lab")
    b.info("from private")
    log.close(a)
    log.close(b)
    assert "from lab" in log.path_of("lab").read_text()
    assert "from private" not in log.path_of("lab").read_text()
    assert log.path_of("lab").name == "familiar-lab.log"


def test_log_and_its_folder_are_private():
    logger = log.open_log("lab")
    logger.info("x")
    log.close(logger)
    assert mode(log.path_of("lab")) == 0o600
    assert mode(paths.state_dir()) == 0o700


def test_rotated_files_stay_private():
    logger = log.open_log("lab", max_kib=1, backups=2)
    for i in range(100):
        logger.info("line %d %s", i, "x" * 40)
    log.close(logger)
    files = sorted(paths.state_dir().glob("familiar-lab.log*"))
    assert [f.name for f in files] == ["familiar-lab.log", "familiar-lab.log.1", "familiar-lab.log.2"]
    assert all(mode(f) == 0o600 for f in files)


def test_debug_lines_only_in_debug_mode_and_marked():
    logger = log.open_log("lab")
    logger.debug("identifier AA:BB")
    log.close(logger)
    assert "AA:BB" not in log.path_of("lab").read_text()
    logger = log.open_log("lab", debug=True)
    logger.debug("identifier AA:BB")
    log.close(logger)
    line = log.path_of("lab").read_text().splitlines()[-1]
    assert " DEBUG identifier AA:BB" in line
