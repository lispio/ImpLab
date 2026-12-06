# ImpFamiliar — getting started

*[Wersja polska](getting-started.pl.md)*

This guide describes ImpFamiliar 0.0.1 as it is now: profiles, configuration files, the commands of a project
and the log of each profile. It grows with every new command.

## Contents

1. [Quick start](#1-quick-start)
2. [Install](#2-install)
3. [How a run works](#3-how-a-run-works)
4. [Global options](#4-global-options)
5. [Commands](#5-commands)
6. [Profiles](#6-profiles)
7. [Configuration files](#7-configuration-files)
8. [Running commands](#8-running-commands)
9. [The log of a profile](#9-the-log-of-a-profile)
10. [Exit codes and JSON output](#10-exit-codes-and-json-output)
11. [Common problems](#11-common-problems)
12. [Tests](#12-tests)

## 1. Quick start

Linux, Python 3.11 or newer, inside a virtual environment:

```sh
pip install -e "path/to/familiar[dev]"
familiar config check
```

The first run makes the profile `default` and shows which files it uses:

```text
profile:        default (chosen by default)
profile file:   /home/usr/.config/familiar/profiles/default.toml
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

A project configuration: a file `familiar.toml` in the project folder, with the commands of the project:

```toml
[familiar]
format = "v1"

[[commands]]
name = "test"
help = "run the tests"
run = ["make", "test"]
```

```sh
familiar run                 # the list of commands
familiar run test --dry-run  # what would run
familiar run test            # the first time: shows the commands and asks whether to trust the file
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
5. opens the log of the profile ([the log](#9-the-log-of-a-profile)) and runs the command.

Every configuration file the run uses is checked before the command runs. An error in one stops the run with exit
code 3 ([exit codes](#10-exit-codes-and-json-output)).

## 4. Global options

They go **before** the command: `familiar --profile lab config check`, not `familiar config check --profile lab`.

| Option | What it does |
|---|---|
| `--help`, `-h` | Help. Also after a command or a group: `familiar profile --help`, `familiar profile create -h`. |
| `--version` | Prints `familiar 0.0.1`. |
| `--profile NAME` | Uses this profile for this run only. The profile must exist. |
| `--config FILE` | The project configuration file for this run, with any name. It must exist and be a valid configuration. |
| `--json` | Prints the result as JSON instead of text ([JSON](#10-exit-codes-and-json-output)). |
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
profile file, the user configuration, the project configuration and whether you trust it
([trust](#trust)). Exit code 0: all valid.

### `familiar config trust [--yes]`

Shows every command of the project configuration and asks whether to trust the file
([trust](#trust)). `--yes`: trust without asking, for scripts.

### `familiar run [COMMAND] [VARIANT] [options]`

Runs a command of the project configuration ([running commands](#8-running-commands)). Without `COMMAND`: the
list of commands.

| Parameter | Meaning |
|---|---|
| `COMMAND` | The command, by its `name` in the project configuration. |
| `VARIANT` | The variant, for a command that needs one, e.g. `familiar run build nexus-web`. |
| `--list` | The list of commands; with `COMMAND`: the list of its variants. |
| `--dry-run` | Shows the steps with every value filled in and the folder they run in; runs nothing. |
| `--save [FILE]` | Also saves the output, every line with the time of the computer ([saving](#saving-the-output)). |
| `--duration TIME` | Stops the command after this time: `30s`, `15m`, `2h`. |
| `--yes` | Trusts a new or changed configuration without asking, for scripts. |

Options with a value go after `COMMAND` and `VARIANT`: `familiar run monitor --save`, not
`familiar run --save monitor` (there `monitor` would be the file name).

## 6. Profiles

A profile is one set of configuration for one project: e.g. `implab` for a public project and `private-x` for a
private one, each with its own settings and its own log. Profiles are files
`~/.config/familiar/profiles/<name>.toml`:

```toml
[familiar]
format = "v1"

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
format = "v1"
```

- `format` is `v` and a whole number: `"v1"`, later `"v2"`, …; a new number only when old files no longer work.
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

What a project defines: its commands and their variants ([running commands](#8-running-commands)). Boards come in
the next steps. Which file:

1. `--config FILE`;
2. `config` in the profile;
3. the nearest `familiar.toml` in the current folder or in a folder above it (the way git finds `.git`).

Without any of them the run works without a project configuration. `familiar config check` shows which file is
used.

### Where the files are

| What | Where |
|---|---|
| User configuration, profiles | `$XDG_CONFIG_HOME/familiar/` (default `~/.config/familiar/`) |
| Trust | `$XDG_CONFIG_HOME/familiar/trust/<profile>.json` |
| Logs | `$XDG_STATE_HOME/familiar/` (default `~/.local/state/familiar/`) |
| Saved output | `$XDG_DATA_HOME/familiar/<profile>/` (default `~/.local/share/familiar/<profile>/`) |

Folders made by familiar are readable only by you (`700`); profile files, trust files, logs and saved output too
(`600`).

## 8. Running commands

The commands of a project are entries `[[commands]]` in its configuration:

```toml
[familiar]
format = "v1"

[project]
workdir = ".."        # where the commands run, relative to this file; default: the folder of this file

[[variants.app]]      # a set of variants named app
name = "small"        # the name you give to familiar run
help = "the small application"
path = "app/small"    # any other keys: strings for the commands, here {app.path}

[[variants.app]]
name = "big"
path = "app/big"

[[commands]]
name = "build"
help = "build an application"
variant = "app"       # the command needs a variant of the set app
run = ["west", "build", "-d", "build/{app.name}", "{project}/{app.path}"]

[[commands]]
name = "test"
help = "all the tests"
low_priority = true   # the lowest CPU priority (nice 19): the computer stays usable
steps = [
    ["west", "twister", "-j", "{cpus_half}", "-T", "{project}/tests"],
    ["python3", "{project}/scripts/check.py"],
]

[[commands]]
name = "lines"
help = "count the lines of the logs"
shell = true
run = "cat {workdir}/logs/*.log | wc -l"
```

`familiar run build big` runs `west build -d build/big /home/you/src/lab/app/big` in the folder `workdir`.

| Key of a command | Meaning |
|---|---|
| `name` | The name for `familiar run`: letters, digits, `-` and `_`. Required. |
| `help` | One line for the list of commands. |
| `run` | One step: a list of arguments, the program first. |
| `steps` | Several steps, run one after another; the first that fails ends the command. Give `run` or `steps`. |
| `variant` | The set of variants the command needs; `familiar run COMMAND VARIANT`. |
| `low_priority` | `true`: run with the lowest CPU priority. |
| `shell` | `true`: `run` is a string (`steps` a list of strings) for `/bin/sh`, for what needs a shell: pipes, `*`, `$(...)`. |

**No shell by default.** Every argument goes to the program as it is: a value with spaces, `;` or `$` stays one
argument and is never run as a command. Use `shell = true` only for what needs it, and quote values there yourself.

**Values in the arguments:**

| Value | What it is |
|---|---|
| `{project}` | The folder of the configuration file. |
| `{workdir}` | The folder the commands run in. |
| `{cpus}`, `{cpus_half}` | The number of CPU cores, and half of it (at least 1). |
| `{SET.KEY}` | A key of the chosen variant, e.g. `{app.path}`, `{app.name}`. |
| `{{`, `}}` | The braces themselves. |

Every value is checked when the file is read: an unknown value, or a key missing in one of the variants, is an
error then (exit code 3), not in the middle of a long run.

### Trust

A project configuration says which programs familiar runs, so it is code, like a script. Before familiar runs
a command of a file for the first time, it shows every command of the file and asks:

```text
Trust familiar.toml and let familiar run these commands in profile lab? [y/N]
```

The answer is kept per profile with the SHA-256 of the file. When the file changes (e.g. after `git pull`),
familiar asks again. Without a terminal (a script, a pipe) it never decides for you: the run needs `--yes`, or it
is refused. `--dry-run` needs no trust: it runs nothing.

### Saving the output

The output of the programs goes to the terminal as it comes. `--save` also saves it to a file, every line with the
time of the computer in front:

```text
2026-12-06T18:02:11.348+01:00 west build: making build/xiao
```

Without `FILE`: a new file `<command>[-<variant>]-<date>T<time>.log` in `~/.local/share/familiar/<profile>/`.
An existing file is never overwritten. With `--save` the programs write to a pipe, not to a terminal, so some
of them drop their colours.

`--duration TIME` stops the command after this time, e.g. to save 15 minutes of a monitor without filling the
disk. The program is asked to stop (SIGTERM), and after 5 seconds stopped for good (SIGKILL). Ctrl+C stops it the
same way.

## 9. The log of a profile

`~/.local/state/familiar/familiar-<profile>.log`: always named after the profile, so the work on one project never
shows up in the log of another.

```text
2026-12-06T18:02:11+01:00 INFO start: familiar 0.0.1, run, profile lab (chosen by project folder)
2026-12-06T18:02:11+01:00 INFO project configuration: familiar.toml
2026-12-06T18:02:14+01:00 INFO configuration trusted: familiar.toml
2026-12-06T18:02:14+01:00 INFO run: build big (1 step)
2026-12-06T18:03:40+01:00 INFO run: build big: done
2026-12-06T18:03:40+01:00 INFO end: run, exit code 0
```

- **What goes in:** what familiar did: the command, the profile, the result, warnings and your decisions.
- **What does not:** the output of the programs familiar runs (for it: `--save`); secrets (passwords, keys,
  tokens) never.
- **Identifiers** (paths with your user name, and later serial numbers, MAC addresses, host names): only with
  `--debug`, as `DEBUG` lines, easy to find and remove before you share a log. Without `--debug` a failed command
  is logged with the kind of the error only (e.g. `UsageError`), because the message may hold a path.
- Rotation by size: `[log] max_kib` and `backups` in the user configuration.

## 10. Exit codes and JSON output

| Code | Meaning |
|---|---|
| 0 | done |
| 1 | the command failed: e.g. a step of `familiar run` ended with an error, or the file was not trusted |
| 2 | wrong arguments, an unknown profile or command, or an answer needed without a terminal (`--yes`) |
| 3 | a configuration file is missing, invalid or of a newer format |
| 4 | stopped after the time of `--duration` |
| 130 | stopped with Ctrl+C (as in a shell) |

The codes stay the same in later versions, so scripts may rely on them. Error messages go to stderr as one line
starting with `familiar:`.

`--json` prints the result as JSON on stdout, e.g. `familiar --json config check`:

```json
{
  "profile": "lab",
  "chosen_by": "project folder",
  "profile_file": "/home/you/.config/familiar/profiles/lab.toml",
  "user_config": null,
  "project_config": "/home/you/src/my-project/familiar.toml",
  "project_trusted": true
}
```

## 11. Common problems

| Message | What to do |
|---|---|
| `error: externally-managed-environment` while installing | Install inside a virtual environment ([install](#2-install)). |
| `familiar: command not found` | Activate the virtual environment, or use its full path (`~/src/.venv/bin/familiar`). |
| `no profile 'x' (--profile)` | See `familiar profile list`; create it with `familiar profile create x`. |
| `no profile 'x' (FAMILIAR_PROFILE)` | The environment variable names a profile that does not exist: `unset FAMILIAR_PROFILE` or create it. |
| `not a familiar configuration` | The file has no `[familiar]` table with `format`, or `--config` points at another TOML file. |
| `format N is newer than this familiar knows` | The file was written for a newer familiar: update familiar. |
| `unrecognized arguments: --profile` | Global options go before the command ([global options](#4-global-options)). |
| `... needs your answer: run it in a terminal, or add --yes` | Run it in a terminal, or add `--yes` if you trust the file ([trust](#trust)). |
| `familiar.toml is not trusted: nothing was run` | You answered no. Check the file; run again to be asked again. |
| `unknown value {x}` | The command uses a value familiar does not know, or a key of another set ([values](#8-running-commands)). |
| `step N: program not found: X` | The program is not installed, or not in `PATH` (e.g. the virtual environment is not active). |
| `the file exists already` (`--save FILE`) | Give another name; familiar never overwrites a file. |

## 12. Tests

```sh
cd path/to/familiar
python -m pytest
```

Every run measures coverage too (`pytest-cov`, from `[dev]`) and prints the lines without a test. There is no
threshold: a covered line is not a checked result. HTML report: `python -m pytest --cov-report=html` (folder
`htmlcov/`). The tests run in a temporary home folder each, so they never touch your own configuration and logs.
