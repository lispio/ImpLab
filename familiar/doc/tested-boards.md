# ImpFamiliar — tested boards

*[Wersja polska](tested-boards.pl.md)*

The boards ImpFamiliar has been checked with, by hand, on real hardware. The tests on a PC (`python -m pytest`)
use virtual ports: they cannot show how a real board behaves.

| Board | USB connection | Type in familiar | What was checked | familiar version, date | Status | Additional comments |
|---|---|---|---|---|---|---|
| Seeed XIAO ESP32-C6 | built-in USB JTAG/serial (`303a:1001`) | `id = "usb-serial"`, `reset = "rts"` | list, add, role, monitor, `--reset`, flash, monitor-decode; builds and tests through `familiar run`. Not checked yet: `flash-erase`, `board identify`, a port used by another program, a board unplugged during the monitor, `doctor` without access to the port | 0.0.1, 2026-12-09 | partly tested | Found and fixed while checking: `familiar board monitor` restarted the board when it opened the port (DTR was turned off before RTS). |

**Status:**

- **tested:** checked by hand on a real board; the column *What was checked* says what.
- **partly tested:** some functions checked; the column *What was checked* says which.
- **checking in progress:** the checks have started and are not finished: nothing here is confirmed yet.

Other boards with a USB serial port (e.g. STM32, Nordic) should work too: their USB IDs in a board type, the
monitor, a reset through a command (`reset = [...]`). Until they are checked on a real board, this is an
assumption, not a result, so they are not in the table.
