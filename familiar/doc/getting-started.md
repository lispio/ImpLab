# ImpFamiliar — getting started

*[Wersja polska](getting-started.pl.md)*

This guide describes ImpFamiliar 0.0.1 as it is now: profiles, configuration files, the commands and scripts of a
project, boards and the log of each profile. It grows with every new command.

## Contents

1. [Quick start](#1-quick-start)
2. [Install](#2-install)
3. [How a run works](#3-how-a-run-works)
4. [Global options](#4-global-options)
5. [Commands](#5-commands)
6. [Profiles](#6-profiles)
7. [Configuration files](#7-configuration-files)
8. [Running commands](#8-running-commands)
9. [Boards](#9-boards)
10. [The log of a profile](#10-the-log-of-a-profile)
11. [Exit codes and JSON output](#11-exit-codes-and-json-output)
12. [Common problems](#12-common-problems)
13. [Tests](#13-tests)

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
5. opens the log of the profile ([the log](#10-the-log-of-a-profile)) and runs the command.

Every configuration file the run uses is checked before the command runs. An error in one stops the run with exit
code 3 ([exit codes](#11-exit-codes-and-json-output)).

## 4. Global options

They go **before** the command: `familiar --profile lab config check`, not `familiar config check --profile lab`.

| Option | What it does |
|---|---|
| `--help`, `-h` | Help. Also after a command or a group: `familiar profile --help`, `familiar profile create -h`. |
| `--version` | Prints `familiar 0.0.1`. |
| `--profile NAME` | Uses this profile for this run only. The profile must exist. |
| `--config FILE` | The project configuration file for this run, with any name. It must exist and be a valid configuration. |
| `--path NAME=DIR` | A path for this run only, over the project and the profile, e.g. `--path logs=/media/card` ([paths](#paths)). `DIR` is relative to the current folder. May be given several times. |
| `--json` | Prints the result as JSON instead of text ([JSON](#11-exit-codes-and-json-output)). |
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
profile file, the user configuration, the project configuration, whether you trust it ([trust](#trust)) and every
path with where it was set ([paths](#paths)):

```text
path builds:   /home/you/src/build (from default)
path scripts:  /home/you/src/my-project/scripts (from project)
path logs:     /media/card (from --path)
```

Exit code 0: all valid.

### `familiar config trust [--yes]`

Shows every command of the project configuration and asks whether to trust the file
([trust](#trust)). `--yes`: trust without asking, for scripts.

### `familiar doctor`

Checks that the environment of the profile is ready, and says what is missing and how to fix it. It only reads:
it installs nothing, changes nothing and runs no program, so it needs no trust.

| Check | What |
|---|---|
| Python | The version of Python, and whether `pyserial` is installed. |
| Configuration | The files of this run (as `familiar config check`), and whether you trust the project configuration ([trust](#trust)). |
| Programs | The first argument of every step of the commands, and of `read_id` and `reset` of the board types: in `PATH`, or, for a path, an executable file. Commands with `shell = true` are not checked: their programs cannot be told from the shell text. |
| Paths | Every path of the project ([paths](#paths)) exists and is a folder. |
| Ports | The connected serial ports can be read and written; if not, the group to join (e.g. `dialout`). |
| Boards | Connected ports without a board type, boards of the collection with an unknown type, and, when the project lists roles, connected boards without a role. |

```text
ok       python 3.12.3, pyserial 3.5
warning  familiar.toml is not trusted: its commands ask first; read its commands and trust it: familiar config trust
problem  program not found in PATH: codechecker (used by command 'analyze'); install it, or activate the virtual environment it is in
info     path builds: /home/you/src/build does not exist yet (the first build makes it)
warning  path scripts: /home/you/src/my-project/scripts does not exist: familiar script does not work; make it, or give another folder for scripts (the profile, or --path)
ok       serial ports: 1 accessible
3 to look at: 1 problem(s), 2 warning(s)
```

- **ok**: fine; **info**: nothing to do; **warning**: worth fixing, the work goes on (e.g. a missing scripts
  folder: scripts are optional); **problem**: something will not work.
- Exit code 1 when there is a problem; warnings alone give 0.
- An invalid configuration file stops the run before the doctor, as for every command (exit code 3, with the file
  and the line); an invalid board types file or collection is a problem in the list.
- The log gets only the summary (`doctor: 1 problem(s), 2 warning(s)`); with `--debug` also each message.

### `familiar run [COMMAND] [VARIANT] [options]`

Runs a command of the project configuration ([running commands](#8-running-commands)). Without `COMMAND`: the
list of commands.

| Parameter | Meaning |
|---|---|
| `COMMAND` | The command, by its `name` in the project configuration. |
| `VARIANT` | The variant, for a command that needs one, e.g. `familiar run build nexus-web`. For a command with `needs`, it may be left out when one variant is ready; with several, familiar asks ([builds](#builds-and-other-outputs)). |
| `--list` | The list of commands; with `COMMAND`: the list of its variants, for a command with `output` also which are built (time, size). |
| `--built` | Only the variants of `COMMAND` that are built, e.g. `familiar run build --built`. |
| `--dry-run` | Shows the steps with every value filled in and the folder they run in; runs nothing. |
| `--save [FILE]` | Also saves the output, every line with the time of the computer ([saving](#saving-the-output)). |
| `--duration TIME` | Stops the command after this time: `30s`, `15m`, `2h`, `2d`. |
| `--board NAME`, `--role ROLE`, `--port PORT` | For a command that works on a board: which board ([choosing a board](#choosing-a-board)). |
| `--yes` | Answers yes without asking, for scripts: trusts a new or changed configuration, and accepts what the command does to a board. |
| `-- ARGS` | At the very end: arguments for a command with `args = true`, e.g. `familiar run check-card -- /media/card` ([arguments](#arguments-after---)). |

Options with a value go after `COMMAND` and `VARIANT`: `familiar run monitor --save`, not
`familiar run --save monitor` (there `monitor` would be the file name).

### `familiar script list`, `familiar script run NAME [options] [-- ARGS]`

The scripts of the project, in the folder of the path `scripts` ([scripts](#scripts)).

| Command | What it does |
|---|---|
| `script list` | The files in the scripts folder, each with the first line that says what it does. |
| `script run NAME [-- ARGS]` | Runs one script with these arguments, e.g. `familiar script run check-card -- /media/card`. `NAME`: the file name, or without its suffix (`check-card` for `check-card.py`). |

`script run` takes `--dry-run`, `--save [FILE]` and `--duration TIME`, as `familiar run`.

### `familiar output list [COMMAND]`, `familiar output remove ...`

The folders the commands of the project make, e.g. builds ([builds](#builds-and-other-outputs)).

| Command | What it does |
|---|---|
| `output list [COMMAND]` | The outputs that exist: command, variant, folder, size, time of the last change. |
| `output remove COMMAND VARIANT...` | Removes the outputs of these variants, e.g. `familiar output remove build nexus-web il-th1`. |
| `output remove COMMAND [--all]` | All the outputs of a command (`--all` is needed when it has variants). |
| `output remove --all` | The outputs of every command. |

`output remove` shows what goes and asks first; `--yes` for scripts, `--dry-run` shows and removes nothing.

### `familiar board ...`

The boards: connected ports, your collection, board types and roles ([boards](#9-boards)).

| Command | What it does |
|---|---|
| `board list [--all]` | The connected boards: name, type and role, or how to add an unknown one. `--all`: also the boards of the collection that are not connected. |
| `board types` | The board types, where each comes from (`user` or `project`) and how to read the identifier. |
| `board add NAME [--port PORT] [--type TYPE] [--id ID]` | Adds a board to the collection. Without `--port`: the only unknown board that presents itself. Without `--type`: the type that fits its USB IDs. `--id`: for a board that does not present itself. |
| `board rename NAME NEW` | A new name; its roles in every profile follow it. |
| `board remove NAME [--yes]` | Removes a board from the collection, with its roles in every profile. Asks first. |
| `board role NAME ROLE`, `board role NAME --clear` | Sets or clears the role of a board in the profile of this run. |
| `board monitor [--board NAME \| --role ROLE \| --port PORT] [--baud N] [--save [FILE]] [--duration TIME] [--reset] [--yes]` | Shows what a board writes to its serial port ([the monitor](#the-monitor)). Never restarts the board, unless you give `--reset`: **with `--reset` the board restarts** (after your yes). |
| `board identify PORT [--type TYPE] [--yes]` | Runs `read_id` of the board type to read the identifier. **Interrupts the board:** shows what happens and asks first. |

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

[paths]                                        # optional: your own paths, over the project ([paths](#paths))
builds = "/mnt/ssd/my-project-builds"
logs = "/home/you/card-copies"

[roles]                                        # written by familiar board role
nexus-desk = "nexus"
```

familiar writes this file itself (`profile create`, `board role`, `board rename`, `board remove`): changes by hand
are kept, comments are not.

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
| `[save] warn_after` | `"24h"` | A save (`--save`) that may run longer gets a warning ([saving](#saving-the-output)). A time like `12h` or `2d`, or `"off"`. |

### The project configuration

What a project defines: its commands and their variants ([running commands](#8-running-commands)), board types
and the roles of its boards ([boards](#9-boards)). Which file:

1. `--config FILE`;
2. `config` in the profile;
3. the nearest `familiar.toml` in the current folder or in a folder above it (the way git finds `.git`).

Without any of them the run works without a project configuration. `familiar config check` shows which file is
used.

### Where the files are

| What | Where |
|---|---|
| User configuration, profiles | `$XDG_CONFIG_HOME/familiar/` (default `~/.config/familiar/`) |
| Board types, the collection of boards | `$XDG_CONFIG_HOME/familiar/board-types.toml`, `boards.toml` |
| Trust | `$XDG_CONFIG_HOME/familiar/trust/<profile>.json` |
| Logs | `$XDG_STATE_HOME/familiar/` (default `~/.local/state/familiar/`) |
| Saved output | `$XDG_DATA_HOME/familiar/<profile>/` (default `~/.local/share/familiar/<profile>/`) |

Folders made by familiar are readable only by you (`700`); profile files, the collection of boards, trust files,
logs and saved output too (`600`).

## 8. Running commands

The commands of a project are entries `[[commands]]` in its configuration:

```toml
[familiar]
format = "v1"

[project]
workdir = ".."        # where the commands run, relative to this file; default: the folder of this file

[paths]               # folders the commands use, relative to workdir ([paths](#paths))
builds = "build"      # where builds go; default: "build"
scripts = "{project}/scripts"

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
output = "{builds}/{app.name}"    # the folder it makes
run = ["west", "build", "-d", "{builds}/{app.name}", "{project}/{app.path}"]

[[commands]]
name = "test"
help = "all the tests"
low_priority = true   # the lowest CPU priority (nice 19): the computer stays usable
steps = [
    ["west", "twister", "-j", "{cpus_half}", "-T", "{project}/tests"],
    ["python3", "{scripts}/check.py"],
]

[[commands]]
name = "lines"
help = "count the lines of the logs"
shell = true
run = "cat {workdir}/logs/*.log | wc -l"
```

`familiar run build big` runs `west build -d /home/you/src/build/big /home/you/src/lab/app/big` in the folder
`workdir` (`/home/you/src`).

| Key of a command | Meaning |
|---|---|
| `name` | The name for `familiar run`: letters, digits, `-` and `_`. Required. |
| `help` | One line for the list of commands. |
| `run` | One step: a list of arguments, the program first. |
| `steps` | Several steps, run one after another; the first that fails ends the command. Give `run` or `steps`. |
| `variant` | The set of variants the command needs; `familiar run COMMAND VARIANT`. |
| `output` | The folder the command makes, e.g. `"{builds}/{app.name}"` ([builds](#builds-and-other-outputs)). |
| `needs` | A file that must exist before the command runs, e.g. the image to flash. |
| `board` | `true`: the command works on a board ([commands on a board](#commands-on-a-board)). |
| `interrupts` | With `board`: what happens to the board, e.g. `"The board restarts with the new firmware."`; shown and asked before the command runs. |
| `low_priority` | `true`: run with the lowest CPU priority. |
| `endless` | `true`: the command never ends by itself (a monitor, `tail -f`); for the warning on saving. |
| `args` | `true`: the command takes arguments after `--` ([arguments](#arguments-after---)). |
| `default_args` | With `args`: the arguments when none are given, e.g. `["{logs}"]`. |
| `shell` | `true`: `run` is a string (`steps` a list of strings) for `/bin/sh`, for what needs a shell: pipes, `*`, `$(...)`. |

**No shell by default.** Every argument goes to the program as it is: a value with spaces, `;` or `$` stays one
argument and is never run as a command. Use `shell = true` only for what needs it, and quote values there yourself.

**Values in the arguments:**

| Value | What it is |
|---|---|
| `{project}` | The folder of the configuration file. |
| `{workdir}` | The folder the commands run in. |
| `{builds}`, `{scripts}`, `{NAME}` | A path: the folder for builds, and every other path of `[paths]` ([paths](#paths)). |
| `{port}`, `{board}`, `{role}` | In a command with `board = true`: the port of the board, its name and its role (both empty for a board not in the collection). |
| `{cpus}`, `{cpus_half}` | The number of CPU cores, and half of it (at least 1). |
| `{SET.KEY}` | A key of the chosen variant, e.g. `{app.path}`, `{app.name}`. |
| `{{`, `}}` | The braces themselves. |

Every value is checked when the file is read: an unknown value, or a key missing in one of the variants, is an
error then (exit code 3), not in the middle of a long run.

### Paths

A path is a folder the commands use, by its name: `{builds}` for the builds, `{scripts}` for the scripts, `{logs}`
for the logs to check, any name you need. So the commands do not repeat it, and each place can be changed once:

```toml
[paths]
builds = "build"                # relative to workdir
scripts = "{project}/scripts"   # {project} and {workdir} may be used
logs = "card"
```

Each path comes from the last place that gives it:

1. the default: `builds` is `build` in `workdir` (the only path with a default);
2. `[paths]` of the project configuration, relative to `workdir`;
3. `[paths]` of the profile: your own places, e.g. builds on another disk, or the logs copied from a card to your
   computer (absolute, or relative to `workdir`);
4. `--path NAME=DIR` for one run, relative to the current folder, e.g. `familiar --path logs=/media/card run
   check-card`.

Names: lowercase letters, digits and `_`, not a name of another value (`project`, `workdir`, `cpus`, `cpus_half`,
`port`, `board`, `role`). A command may use only the paths the project (or the profile) gives. `familiar config
check` shows every path and where it was set. A builds folder that is `/` or holds your home folder is refused.

### Arguments after `--`

A command with `args = true` takes arguments after `--`; they go at the end of the last step:

```toml
[[commands]]
name = "check-card"
help = "check the logs of a card"
args = true
default_args = ["{logs}"]      # without --: these
run = ["python3", "{scripts}/check-card.py"]
```

```sh
familiar run check-card                          # python3 .../check-card.py /home/you/src/card
familiar run check-card -- /media/card --all     # python3 .../check-card.py /media/card --all
familiar run check-card --                       # python3 .../check-card.py
```

The arguments replace `default_args`, they are not added to them; `--` with nothing after it runs without
arguments. Every argument stays one argument; with `shell = true` they are quoted for the shell. A command without
`args = true` refuses arguments after `--`.

### Scripts

The scripts of a project are files in the folder of the path `scripts` (`[paths]` of the project or the profile,
or `--path scripts=DIR`, also without a project configuration):

```sh
familiar script list
#  check-card.py   Check the logs of an SD card.
#  check-codes.py  Check that every code is in the docs.
familiar script run check-card -- /media/card
familiar --path scripts=~/dev/my-scripts script run new-tool
```

- The description is the first comment line (after `#!` and the licence line) or the first line of a Python
  docstring.
- `NAME` is the file name, or the name without its suffix when only one file has it. Only files in that folder
  run: a name with `/` is refused. Hidden files and `__pycache__` are left out.
- An executable file runs as it is; a `.py` file runs with the Python of familiar, a `.sh` file with `bash`.
- It runs in `workdir` (without a project: the current folder). The arguments after `--` go to the script as they
  are.
- Scripts need no trust: you choose the folder and the script yourself.

### Builds and other outputs

**Outputs.** `output` says which folder a command makes, per variant. With every variant built in its own folder,
all of them can be ready at once:

```sh
familiar run build big
familiar run build small
familiar output list
#  build small  build/small  412.3 MiB  modified 2026-12-07 10:42
#  build big    build/big    298.0 MiB  modified 2026-12-07 10:51
familiar output remove build small     # one variant; several: build small big; all of build: build --all
```

The list of builds alone: `familiar run build --list` shows every variant with its state, `familiar run build
--built` only the built ones. `familiar output list` is for all the outputs of all the commands, e.g. to clean up.

familiar removes only the folders `output` describes, and only after you answer `y`. An output must be inside
`workdir` or the builds folder, never one of them itself, and must not hold the project folder or your home folder:
else the configuration is refused when it is read. A link is removed, not what it points to; a link on the way
that leads out of these folders is refused. The builds folder itself may be a link, e.g. to another disk.

**Needs.** `needs` names a file the command needs, e.g. the image of a build:

```toml
[[commands]]
name = "flash"
variant = "app"
needs = "{builds}/{app.name}/zephyr/zephyr.bin"
run = ["west", "flash", "-d", "{builds}/{app.name}"]
```

- `familiar run flash --list` shows only the variants whose file exists, with its time: the builds ready to flash.
- `familiar run flash` without a variant takes the only one ready (and says which), or asks which one when several
  are ready. Without a terminal, give the variant.
- A missing file stops the run before anything starts, with a hint: `build/small/zephyr/zephyr.bin does not exist;
  make it with: familiar run build small`.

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

There is no upper limit: a test of 2 days is `--duration 2d`. A save that may grow large gets one line of warning,
with the free space of the disk, and then runs (nothing is asked, nothing is stopped):

- `--duration` longer than `[save] warn_after` in the user configuration (default `24h`);
- a command with `endless = true` without `--duration`: its file grows until you stop it.

`warn_after = "off"` turns the warning off.

## 9. Boards

familiar knows your boards by three things, each kept where it belongs:

| What | Where | Example |
|---|---|---|
| **Board type**: how familiar recognises a board and where its identifier comes from | `~/.config/familiar/board-types.toml` (you write it), or `[[types]]` in the project configuration | `esp32c6-usb` |
| **The collection**: your name for a board, its type and identifier; one for every project | `~/.config/familiar/boards.toml` (familiar writes it) | `nexus-desk` |
| **Role**: what a board is in one project | `[roles]` in the profile; the project may list the allowed roles | `nexus` |

So one board can be the hub in one project and a test node in another. The boards familiar has been checked with
on real hardware: [tested boards](tested-boards.md).

### Board types

```toml
[familiar]
format = "v1"

[[types]]
name = "esp32c6-usb"
help = "ESP32-C6, built-in USB JTAG/serial"
vid = "303a"                    # USB vendor and product ID, hex, as lsusb shows them
pid = "1001"
id = "usb-serial"               # the board presents itself: its identifier is the USB serial number
reset = "rts"                   # how familiar board monitor --reset restarts it

[[types]]
name = "ch340"
help = "a board with a CH340 USB-serial chip"
vid = "1a86"
pid = "7523"
id = "ask"                      # it does not present itself
id_hint = "esptool.py --port {port} read_mac"               # how you read the identifier
read_id = ["esptool.py", "--port", "{port}", "read_mac"]    # what familiar board identify runs
read_id_resets = true           # reading it resets the board (default: true)
```

| Key | Meaning |
|---|---|
| `name`, `help` | The name of the type (letters, digits, `-`, `_`) and one line about it. |
| `vid`, `pid` | The USB IDs of the board: `lsusb` shows them as `303a:1001`. Required. |
| `id` | `"usb-serial"`: the board presents itself with a USB serial number (e.g. the built-in USB of ESP32-C6, where it is the MAC address). `"ask"`: it does not (e.g. CH340, CP2102): familiar cannot tell such boards apart by themselves. Required. |
| `id_hint` | How you read the identifier yourself; `{port}` is the port. |
| `read_id`, `read_id_resets` | The command `familiar board identify` runs, as a list of arguments with `{port}`, and whether it resets the board. |
| `reset` | How `familiar board monitor --reset` restarts the board: `"rts"` (familiar pulses the RTS line of the port, as esptool does: for ESP32 and boards with an auto-reset circuit), or a command as a list of arguments with `{port}`, e.g. `["picotool", "reboot", "-f"]`. Without it familiar does not restart boards of this type. |

A project may bring its own types (`[[types]]` in its configuration), e.g. the board it is made for. The same type
name in your file and in the project is an error: rename one of them.

### Adding boards

A board that presents itself: connect it, and

```sh
familiar board list
#  /dev/ttyACM0: unknown board (Espressif), type esp32c6-usb, id …; add it: familiar board add NAME --port /dev/ttyACM0
familiar board add nexus-desk
familiar board role nexus-desk nexus
familiar board list
#  /dev/ttyACM0: nexus-desk (esp32c6-usb, role nexus)
```

From then on it is recognised by itself, in any USB socket.

A board that does not present itself: read its identifier (the MAC address, a sticker, …), by hand as `id_hint`
says, or with `familiar board identify PORT`, and give it with `--id`:

```sh
familiar board add th1-balcony --port /dev/ttyUSB0 --id 58:e6:c5:00:00:00
```

When such a board is connected, `board list` shows which boards of the collection it may be. familiar never reads
the identifier by itself: reading it resets many boards. Boards are never recognised by the USB socket they are in.

**Names.** The name of a board goes to the logs; its identifier does not ([the log](#10-the-log-of-a-profile)).
So do not put the MAC address or the serial number in the name: a name like `nexus-desk` or `th1-balcony` is
safer. familiar warns when a name looks like an identifier.

**Roles.** `familiar board role NAME ROLE` gives the board a role in the profile of this run. When the project
lists its roles, only those are accepted, so a typo is caught at once:

```toml
[[roles]]
name = "nexus"
help = "the hub"
```

### Choosing a board

Every command that works on a board (a command with `board = true`, `familiar board monitor`) chooses it the same
way:

| Option | Which board |
|---|---|
| `--board NAME` | The board of the collection with this name. |
| `--role ROLE` | The board with this role in the profile. |
| `--port PORT` | The board on this port, also one not in the collection. |
| none | The board that is connected, when there is only one. |

When more than one board fits, familiar asks which one. A board that does not present itself cannot be told apart
from others of its type, so familiar asks which board of the collection it is every time, unless `--board` says
it. Without a terminal familiar never guesses: it refuses and says which option would choose.

### Commands on a board

```toml
[[variants.app]]
name = "hub"
role = "nexus"                  # the build of this variant is for boards of this role

[[commands]]
name = "flash"
variant = "app"
needs = "{builds}/{app.name}/zephyr/zephyr.bin"
board = true
interrupts = "The board restarts with the new firmware: what runs on it stops."
run = ["west", "flash", "-d", "{builds}/{app.name}", "--esp-device", "{port}"]
```

```sh
familiar run flash hub --role nexus
#  familiar: nexus-desk (role nexus): The board restarts with the new firmware: what runs on it stops.
#  flash hub on nexus-desk (role nexus)? [y/N]
```

How to flash is up to the project (west, esptool, picotool, openocd, …): familiar chooses the board, warns and
asks, and gives the command `{port}`.

- **Another role.** When the variant has a `role` and the board another one, familiar says so ("The build node is
  for il-th1, this board is nexus.") and asks. It does not refuse: you decide.
- **The port in use.** Only one program can use a serial port at a time. Before a command on a board, familiar
  checks who has the port open. Another program: familiar says which one and does nothing ("close it first"). A
  `familiar board monitor`: familiar offers to stop it, after your yes; its saved output stays.

### Actions that interrupt a board

A command with `interrupts`, `familiar board identify` and `familiar board monitor --reset` interrupt what runs on
a board. Every such command says
first what happens, runs only after you answer `y`, and writes your decision to the log as a user action (e.g.
`user action: flash hub on nexus-desk (role nexus)`), so a restart does not look like a failure later. In a script
it needs `--yes`, or it is refused. `--dry-run` shows the board and the steps, and runs nothing.

### The monitor

`familiar board monitor` shows what a board writes to its serial port, for any board:

```sh
familiar board monitor --role nexus
familiar board monitor --board th1-balcony --save --duration 12h
```

- Read only: nothing is sent to the board. Ctrl+C ends it.
- **The monitor never restarts the board by itself.** Linux turns the DTR and RTS lines on when it opens a port;
  familiar turns them off right after, RTS first, because DTR off with RTS on is the reset of ESP32 boards. So
  opening the port does not restart the board: what runs on it goes on, and the monitor shows what comes from now
  on.
- `--baud N`: the speed of the port, default 115200.
- `--save [FILE]`, `--duration TIME`: as in `familiar run` ([saving](#saving-the-output)); without `FILE` the
  file is `monitor-<board>-<date>T<time>.log`. Without `--duration`, `--save` gets a warning: a monitor never
  ends by itself.
- When the board goes away (unplugged, or its USB restarts), the monitor ends with exit code 1.

**`--reset`: the board restarts.** To see the start of a board from its first line, give `--reset`. Then familiar
**restarts the board**, and what runs on it stops. It is done only when you ask for it, the way the `reset` of the
board type says ([board types](#board-types)):

- `reset = "rts"`: familiar opens the port first, then restarts the board, so the monitor shows the start from the
  first line;
- a command: it runs first, then familiar opens the port (the first lines of the start may be missed).

As every action that interrupts a board, `--reset` says first what happens and asks (`--yes` in a script), and
writes `user action: reset of <board> for the monitor` to the log. A board type without `reset` is refused: familiar
does not guess how to restart a board.

```sh
familiar board monitor --role nexus --reset
#  familiar: nexus-desk (role nexus): --reset: familiar restarts the board right after it opens the port: what runs
#  on the board stops, and the monitor shows its start from the first line.
#  Monitor with a reset on nexus-desk (role nexus)? [y/N]
```

A monitor that decodes crashes (e.g. `west espressif monitor`) needs the build that runs on the board; it is a
command of the project with `board = true` and `endless = true`. **`west espressif monitor` always restarts the
board when it starts** (it has no option to leave it running), so such a command needs `interrupts`, which says
it:

```toml
[[commands]]
name = "monitor-decode"
variant = "app"
needs = "{builds}/{app.name}/zephyr/zephyr.elf"
board = true
endless = true
interrupts = "The monitor of Espressif restarts the board when it starts: what runs on the board stops."
shell = true
run = 'cd "{builds}/{app.name}" && west espressif monitor -p "{port}" --enable-address-decoding -e "{builds}/{app.name}/zephyr/zephyr.elf"'
```

## 10. The log of a profile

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
- **Boards** by their names in the collection; a board not in it as e.g. `unknown board on /dev/ttyACM0
  (Espressif)`.
- **Identifiers** (paths with your user name, serial numbers, MAC addresses, and later host names): only with
  `--debug`, as `DEBUG` lines, easy to find and remove before you share a log. Without `--debug` a failed command
  is logged with the kind of the error only (e.g. `UsageError`), because the message may hold a path.
- Rotation by size: `[log] max_kib` and `backups` in the user configuration.

## 11. Exit codes and JSON output

| Code | Meaning |
|---|---|
| 0 | done |
| 1 | the command failed: e.g. a step of `familiar run` ended with an error, or the file was not trusted |
| 2 | wrong arguments, an unknown profile, command or board, or an answer needed without a terminal (`--yes`) |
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
  "project_trusted": true,
  "paths": {
    "builds": {"path": "/home/you/src/my-project/build", "from": "default"},
    "scripts": {"path": "/home/you/src/my-project/scripts", "from": "project"}
  }
}
```

## 12. Common problems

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
| `no board type for USB 303a:1001` | Write a type for these USB IDs in `~/.config/familiar/board-types.toml` ([board types](#board-types)). |
| `several unknown boards connected: give --port` | Choose the board with `--port`; `familiar board list` shows the ports. |
| `does not present itself` | Read its identifier and give it with `--id` ([adding boards](#adding-boards)). |
| `type 'x' is defined in ... too` | The same type name in your board types and in the project: rename yours. |
| `no role 'x' in familiar.toml` | The project lists its roles: choose one of them. |
| `no connected board fits (...)` | No connected board has this name or role: see `familiar board list`. |
| `Which board? needs your answer` | Several boards fit, or the board does not present itself: give `--board` or `--port`. |
| `port ... is in use by ... close it first` | Close the program that uses the port (e.g. another monitor), then run again. |
| `... does not exist; make it with: ...` | The file the command needs is missing: run the command the hint names. |
| `nothing ready for 'x'` | No variant of the command has its `needs` file yet: build one first. |
| `output ... must be a folder inside workdir or builds` | Fix `output` in the project configuration: familiar removes only folders inside these two. |
| `--path X: give it as NAME=DIR` | Give the name of the path too, e.g. `--path logs=/media/card` ([paths](#paths)). |
| `invalid path name 'x'` | Lowercase letters, digits and `_`, not a name of another value such as `workdir` or `port`. |
| `takes no arguments after --` | The command has no `args = true`, or the familiar command takes no arguments ([arguments](#arguments-after---)). |
| `no scripts folder` | Give the path `scripts` in `[paths]` of the project or the profile, or `--path scripts=DIR` ([scripts](#scripts)). |
| `... is not executable: chmod +x it, or name it .py or .sh` | Make the script executable, or give it the suffix of its language. |
| `--reset: board type 'x' has no reset` | Add `reset` to the board type ([board types](#board-types)), or run the monitor without `--reset`. |
| `the reset of ... failed: the monitor was not started` | The `reset` command of the board type failed: run it by hand to see why. |

## 13. Tests

```sh
cd path/to/familiar
python -m pytest
```

Every run measures coverage too (`pytest-cov`, from `[dev]`) and prints the lines without a test. There is no
threshold: a covered line is not a checked result. HTML report: `python -m pytest --cov-report=html` (folder
`htmlcov/`). The tests run in a temporary home folder each, so they never touch your own configuration and logs.
