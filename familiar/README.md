# ImpFamiliar

*[Wersja polska](README.pl.md)*

A local, configurable interface over the tools of your lab: one place for builds, boards, flashing and logs, for
any project and any boards. ImpFamiliar does not replace your tools (west, esptool, ssh, …); it runs them, as your
configuration says.

**Status: 0.0.1, released 2026-12-09.** The CLI has all its basic functions. The next versions bring a TUI over the same
CLI and new commands (e.g. log analysis), in both modes or in one ([changelog](CHANGELOG.md)). Now: profiles (one
set of configuration per project), configuration files, the commands of a project with their variants and builds
(`familiar run`, `familiar output`), the scripts of a project (`familiar script`), a check of the environment
(`familiar doctor`), your boards with their roles and a monitor (`familiar board`), and the log of each profile.
Linux only.

## Quick start

Python 3.11 or newer, inside a virtual environment:

```sh
pip install -e "path/to/familiar[dev]"
familiar config check
familiar profile create lab --project ~/src/my-project
familiar run --list           # the commands of the project (familiar.toml)
```

Every command, option and file: [getting started](doc/getting-started.md). The boards it has been checked
with: [tested boards](doc/tested-boards.md).

## License

[Apache-2.0](LICENSE).
