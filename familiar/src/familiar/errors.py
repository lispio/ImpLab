# SPDX-License-Identifier: Apache-2.0
"""Errors and exit codes. The exit codes are stable: scripts may rely on them."""

EXIT_OK = 0
EXIT_FAILED = 1  # the command ran and failed
EXIT_USAGE = 2  # wrong arguments (also argparse's own code)
EXIT_CONFIG = 3  # a configuration file is missing, invalid or of a newer format
EXIT_STOPPED = 4  # stopped after the time given with --duration
EXIT_INTERRUPTED = 130  # stopped by the user (Ctrl+C), as in a shell


class FamiliarError(Exception):
    """An error shown to the user as one line, without a traceback."""

    exit_code = EXIT_FAILED


class UsageError(FamiliarError):
    exit_code = EXIT_USAGE


class ConfigError(FamiliarError):
    exit_code = EXIT_CONFIG
