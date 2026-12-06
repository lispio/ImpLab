# ImpFamiliar — getting started

*[Wersja polska](getting-started.pl.md)*

This guide describes ImpFamiliar 0.0.1 as it is now: profiles, configuration files and the log of each profile.
It grows with every new command.

## Contents

1. [Quick start](#1-quick-start)
2. [Install](#2-install)
3. [How a run works](#3-how-a-run-works)
4. [Global options](#4-global-options)
5. [Commands](#5-commands)
6. [Profiles](#6-profiles)
7. [Configuration files](#7-configuration-files)
8. [The log of a profile](#8-the-log-of-a-profile)
9. [Exit codes and JSON output](#9-exit-codes-and-json-output)
10. [Common problems](#10-common-problems)
11. [Tests](#11-tests)

## 1. Quick start

Linux, Python 3.11 or newer, inside a virtual environment:

```sh
pip install -e "path/to/familiar[dev]"
familiar config check
```

The first run makes the profile `default` and shows which files it uses:

```text
profile:        default (chosen by default)
profile file:   /home/you/.config/familiar/profiles/default.toml
user config:    none, defaults used
project config: none found (familiar.toml here or above, or --config FILE)
configuration OK
```

A profile for your project, chosen by itself whenever you work in its folder:

```sh
familiar profile create lab --project ~/src/my-project
cd ~/src/my-project
familiar config check        # profile: lab (chosen by project folder)
```

A project configuration: a file `familiar.toml` in the project folder:

```toml
[familiar]
format = 1
```

## 2. Install

- **Python 3.11 or newer** (the configuration is read with `tomllib`, part of Python since 3.11).
- **One package:** `pyserial` (serial ports; installed with familiar).
- **A virtual environment.** On Ubuntu 24.04 `pip` outside a virtual environment is refused by the system. In a
  Zephyr workspace use its environment (e.g. `~/src/.venv`), where `west` lives too.

```sh
pip install -e "path/to/familiar[dev]"    # [dev]: also pytest and pytest-cov for the tests
```

`-e` (editable): changes in the code work at once, without installing again. The command `familiar` is there while
the environment is active (`source ~/src/.venv/bin/activate`), or as `~/src/.venv/bin/familiar`.
`python -m familiar` works too.

## 3. How a run works

Every run of `familiar`:

1. reads the user configuration `~/.config/familiar/config.toml`, if there is one;
2. makes the profile `default` if it does not exist yet;
3. chooses the profile ([profiles](#6-profiles));
4. finds and checks the project configuration ([configuration files](#7-configuration-files));
5. opens the log of the profile ([the log](#8-the-log-of-a-profile)) and runs the command.

Every configuration file the run uses is checked before the command runs. An error in one stops the run with exit
code 3 ([exit codes](#9-exit-codes-and-json-output)).

## 4. Global options

They go **before** the command: `familiar --profile lab config check`, not `familiar config check --profile lab`.

| Option | What it does |
|---|---|
| `--help`, `-h` | Help. Also after a command or a group: `familiar profile --help`, `familiar profile create -h`. |
| `--version` | Prints `familiar 0.0.1`. |
| `--profile NAME` | Uses this profile for this run only. The profile must exist. |
| `--config FILE` | The project configuration file for this run, with any name. It must exist and be a valid configuration. |
| `--json` | Prints the result as JSON instead of text ([JSON](#9-exit-codes-and-json-output)). |
| `--debug` | Also writes identifiers to the log: paths, and later serial numbers, MAC addresses and host names. Prints a warning. Do not share such a log publicly as it is. |

## 5. Commands

### `familiar profile list`

Lists the profiles. `*` marks the one this run uses; a profile with a project folder shows it.

```text
* default
  lab  (project: /home/you/src/my-project)
```

### `familiar profile create NAME [--project DIR] [--project-config FILE]`

Creates a profile.

| Parameter | Meaning |
|---|---|
| `NAME` | The name: letters, digits, `-` and `_` only. It must not exist yet. |
| `--project DIR` | The project folder. In it and in every folder below it, this profile is chosen by itself. The folder must exist. |
| `--project-config FILE` | The project configuration file, when it is not `familiar.toml` in the project, e.g. a file with another name or outside the project. It is checked when the profile is made. |

Paths are stored as absolute paths. The profile file is readable only by you.

### `familiar profile show [NAME]`

Shows one profile: its file, project folder and configuration file. Without `NAME`: the profile this run uses.

### `familiar config check`

Checks every configuration file this run uses and shows which ones they are: the profile and why it was chosen, the
profile file, the user configuration, the project configuration. Exit code 0: all valid.

## 6. Profiles

A profile is one set of configuration for one project: e.g. `implab` for a public project and `private-x` for a
private one, each with its own settings and its own log. Profiles are files
`~/.config/familiar/profiles/<name>.toml`:

```toml
[familiar]
format = 1

[profile]
project = "/home/you/src/my-project"           # optional
config = "/home/you/configs/my-project.toml"   # optional
```

**Which profile a run uses**, in this order:

1. `--profile NAME`;
2. the environment variable `FAMILIAR_PROFILE` (for one terminal: `export FAMILIAR_PROFILE=lab`);
3. the profile whose `project` folder holds the current folder; if several do, the deepest one;
4. `default_profile` in `~/.config/familiar/config.toml`;
5. `default`.

The profile is chosen on every run, never switched for the whole system, so several profiles can work at the same
time, e.g. one in each terminal.

**Names:** letters, digits, `-` and `_` only. The name is part of file names (the profile, its log), so other
characters are refused.

## 7. Configuration files

Every configuration file is TOML and starts with:

```toml
[familiar]
format = 1
```

- A file without this is refused: `not a familiar configuration`. So another TOML file, e.g. `pyproject.toml`, is
  never taken for a configuration by mistake.
- A format newer than this version of familiar knows is refused: the file stays as it is, familiar has to be
  updated.
- An unknown table or key, or a value of the wrong type, is an error with the file and the line, e.g.
  `familiar.toml:4: unknown key 'max_kb' in [log] (allowed: backups, max_kib)`.

### The user configuration: `~/.config/familiar/config.toml`

Optional; without it the defaults are used.

| Key | Default | Meaning |
|---|---|---|
| `[familiar] default_profile` | — | The profile used when nothing else chooses one ([profiles](#6-profiles)). |
| `[log] max_kib` | `1024` | Size of the log of a profile, in KiB, before it is rotated. At least 1. |
| `[log] backups` | `3` | How many rotated logs are kept (`.1`, `.2`, …). |

### The project configuration

What a project defines. In 0.0.1 only `[familiar] format`; builds and boards come in the next steps. Which file:

1. `--config FILE`;
2. `config` in the profile;
3. the nearest `familiar.toml` in the current folder or in a folder above it (the way git finds `.git`).

Without any of them the run works without a project configuration. `familiar config check` shows which file is
used.

### Where the files are

| What | Where |
|---|---|
| User configuration, profiles | `$XDG_CONFIG_HOME/familiar/` (default `~/.config/familiar/`) |
| Logs | `$XDG_STATE_HOME/familiar/` (default `~/.local/state/familiar/`) |

Folders made by familiar are readable only by you (`700`); profile files and logs too (`600`).

## 8. The log of a profile

`~/.local/state/familiar/familiar-<profile>.log`: always named after the profile, so the work on one project never
shows up in the log of another.

```text
2026-12-06T18:02:11+01:00 INFO start: familiar 0.0.1, config check, profile lab (chosen by project folder)
2026-12-06T18:02:11+01:00 INFO project configuration: familiar.toml
2026-12-06T18:02:11+01:00 INFO end: config check, exit code 0
```

- **What goes in:** what familiar did: the command, the profile, the result, warnings and your decisions.
- **What does not:** the output of the programs familiar runs; secrets (passwords, keys, tokens) never.
- **Identifiers** (paths with your user name, and later serial numbers, MAC addresses, host names): only with
  `--debug`, as `DEBUG` lines, easy to find and remove before you share a log. Without `--debug` a failed command
  is logged with the kind of the error only (e.g. `UsageError`), because the message may hold a path.
- Rotation by size: `[log] max_kib` and `backups` in the user configuration.

## 9. Exit codes and JSON output

| Code | Meaning |
|---|---|
| 0 | done |
| 1 | the command failed |
| 2 | wrong arguments, an unknown profile or an invalid profile name |
| 3 | a configuration file is missing, invalid or of a newer format |

The codes stay the same in later versions, so scripts may rely on them. Error messages go to stderr as one line
starting with `familiar:`.

`--json` prints the result as JSON on stdout, e.g. `familiar --json config check`:

```json
{
  "profile": "lab",
  "chosen_by": "project folder",
  "profile_file": "/home/you/.config/familiar/profiles/lab.toml",
  "user_config": null,
  "project_config": "/home/you/src/my-project/familiar.toml"
}
```

## 10. Common problems

| Message | What to do |
|---|---|
| `error: externally-managed-environment` while installing | Install inside a virtual environment ([install](#2-install)). |
| `familiar: command not found` | Activate the virtual environment, or use its full path (`~/src/.venv/bin/familiar`). |
| `no profile 'x' (--profile)` | See `familiar profile list`; create it with `familiar profile create x`. |
| `no profile 'x' (FAMILIAR_PROFILE)` | The environment variable names a profile that does not exist: `unset FAMILIAR_PROFILE` or create it. |
| `not a familiar configuration` | The file has no `[familiar]` table with `format`, or `--config` points at another TOML file. |
| `format N is newer than this familiar knows` | The file was written for a newer familiar: update familiar. |
| `unrecognized arguments: --profile` | Global options go before the command ([global options](#4-global-options)). |

## 11. Tests

```sh
cd path/to/familiar
python -m pytest
```

Every run measures coverage too (`pytest-cov`, from `[dev]`) and prints the lines without a test. There is no
threshold: a covered line is not a checked result. HTML report: `python -m pytest --cov-report=html` (folder
`htmlcov/`). The tests run in a temporary home folder each, so they never touch your own configuration and logs.
