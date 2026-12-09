# ImpFamiliar — changelog

*[Wersja polska](doc/CHANGELOG.pl.md)*

Notable changes of ImpFamiliar, newest first. Each heading is exactly the git tag of the release. While familiar
lives in the Imp Lab repo, its tags are `familiar/v…`.

Categories: Added, Changed, Fixed, Removed, Security, Compatibility, Known limitations.

## familiar/v0.0.1 — 2026-12-09

The first release: the command-line interface (CLI) with all its basic functions. Released together with Imp Nexus
`nexus/v0.1.1`.

| What | Version |
|---|---|
| ImpFamiliar | 0.0.1 |
| Configuration format | `v1` (`[familiar] format = "v1"`) |
| Python | 3.11 or newer |
| System | Linux |
| Tested boards | [list](doc/tested-boards.md) |

### Added

- Profiles: one set of configuration per project, chosen by `--profile`, `FAMILIAR_PROFILE`, the project folder or
  the default; a log for each profile, without secrets and, without `--debug`, without identifiers.
- Configuration files in TOML with a format number, checked with the file and the line; `familiar config check`.
- Trust in a project configuration (SHA-256 per profile): its commands run only after a yes, or `--yes`.
- `familiar run`: the commands of a project, with variants, steps, values in the arguments, no shell unless asked
  for, arguments after `--`, `--dry-run`, `--save` (every line with the time), `--duration`.
- Paths (`[paths]`): builds, scripts, logs and any other folder, from the project, the profile or `--path`.
- Builds: `output` and `needs`, `familiar run COMMAND --list` / `--built`, `familiar output list` and
  `familiar output remove`, which removes only folders inside workdir or the builds folder.
- `familiar script list` and `familiar script run`: the scripts of a project.
- Boards: board types, your collection (by USB serial or by asking), roles per profile, `familiar board list`,
  `add`, `rename`, `remove`, `role`, `types`, `identify`; choosing a board by name, role or port.
- Commands on a board: `{port}`, `{board}`, `{role}`; an action that interrupts a board says what happens, asks and
  is logged as a user action; a port used by another program is refused.
- `familiar board monitor`: any board, read only, without a restart; `--reset` restarts it on purpose, after a yes.
- `familiar doctor`: Python, configuration, trust, programs, paths, access to the ports and boards; it changes
  nothing and runs no program.
- Exit codes that stay the same, and `--json` for the results (lists, checks, dry runs).

### Known limitations

- Linux only.
- Only the CLI; the TUI comes in a later version.
- Boards checked on real hardware: see the [list of tested boards](doc/tested-boards.md). The XIAO ESP32-C6 is
  partly tested: the rare paths (`flash-erase`, `board identify`, a port used by another program, a board unplugged
  during the monitor, `doctor` without access to the port) are not checked on the board yet.
