# Imp Lab — changelog

*[Wersja polska](doc/CHANGELOG.pl.md)*

Notable changes of Imp Lab, newest first. Each heading is exactly the git tag of the release
([release rules](doc/architecture.en.md#firmware-and-protocol-versions-releases)):

- `nexus/v0.1.1`, `IL-TH1/v0.1.2`: a release of one part, the usual kind; its entry has a "Works with" row;
- `v0.1.0`, `v0.2.0`, …: a rare release of the whole Imp Lab, with all its parts working together; the table of
  versions gives the tags of the parts released with it.

A fix release starts with "Fix release:" and describes the problem it fixes.

Imp Nexus and each node type have their own version numbers, and these may differ. What Imp Nexus and a node have in
common is the ImpTalk version: Imp Nexus works with every node that speaks an ImpTalk version it supports.

Categories: Added, Changed, Fixed, Removed, Security, Compatibility, and Known limitations in a release of Imp Lab.
Result codes are given as codes (e.g. `E3103`), as in the [list of codes](doc/codes.en.md#7-list-of-codes).

## Unreleased

## nexus/v0.1.1 — 2026-12-09

Imp Nexus without a screen: everything the screen does, on the local page. Released with ImpFamiliar
[`familiar/v0.0.1`](familiar/CHANGELOG.md), the first version of the command-line tool of the lab.

| What | Version |
|---|---|
| Imp Nexus | 0.1.1, ImpTalk 1 |
| Works with | IL-TH1 ≥ 0.1.0 (ImpTalk 1) |
| SD card format, settings in flash, security log format | 1, 1, 1 (unchanged) |
| Zephyr | v4.5.0 |
| Boards | Seeed XIAO ESP32-C6, with a screen and without one |
| ImpFamiliar | `familiar/v0.0.1` |

### Added

- ImpFamiliar, a command-line tool over the tools of the lab, in the folder `familiar/` (Apache-2.0, its own
  [changelog](familiar/CHANGELOG.md)); the Imp Lab configuration of it in `familiar.toml`
  ([getting started](doc/getting-started.en.md#11-impfamiliar-optional)).
- `scripts/check-variants.py`: the build variants of the Build task and of `familiar.toml` must be the same.
- Imp Nexus without a screen, a trimmed version of the same application (`app/nexus/headless.conf`,
  `headless.overlay`): the local page, an SD card reader on SPI and the AHT10 on I²C; its Build entry, Twister scenario
  `implab.nexus.headless`, familiar variant `nexus-headless` and role ([build variants](doc/firmware.en.md#build-variants),
  [wiring](doc/hardware.en.md#imp-nexus-without-a-screen)). Without a screen the local page is always on
  (`CONFIG_IMPLAB_WEB_ALWAYS_ON`); BOOT held for 5 s starts the setup mode (`lib/setup`): an open network with its own name
  (`implab-xxxx-setup`) and the settings without a login for 10 minutes, ended with *Finish* or after its time, events `setup_started` and
  `setup_ended`; the status LED shows the state ([first setup](doc/devices.en.md#first-setup)). The certificate's fingerprint is
  in the log at every start of the page, to compare with the browser without a screen. Its kernel heap is 112 KB
  (80 KB with a screen): in the own network the Wi-Fi driver needs more buffers ([firmware](doc/firmware.en.md)).
- Settings on the local page: the Wi-Fi mode, the network to join (typed by hand), the own network's password,
  the PIN, the date and time (this device's time, or typed), the time zone and the name, in one form saved at once (`POST /local/v1/settings`: every field checked first, Wi-Fi starts again once),
  with the same functions and events as the screen; the views *Home* (the card's files) and *Settings*; passwords
  are only written, never sent back, a *Show* button shows what was typed; *Settings* first shows what is set, with
  *Edit* for the form; in it what is saved is shown as a state with *Change …* buttons (*Password is set.*,
  *PIN is set.*); every change needs the header `X-Implab: 1` against requests from other sites
  ([endpoints](doc/communication.en.md#endpoints)).
- On the local page, read only, as on the screen: *Info* (without `hw_id`) and *Logs* (the latest events and log lines,
  the security log in pages) under *Settings*; on *Home* the nodes' tiles in the screen order, and a tile opens its
  node: what the node's screen and *Node info* show (`GET /local/v1/info`, `/seclog`, `/recent/events`, `/recent/log`,
  `/nodes`, `/node`; [endpoints](doc/communication.en.md#endpoints)). What is shown is read again every 2 s, only
  while the browser shows the page. The names, short names and units of the quantities and the `ALM` uptime are one
  table for the screen and the page (`implab_quantity_*()` in `lib/value`).
- *Add node* on the local page, in the nodes' section on *Home*: the same join window and functions as on the screen
  (`GET /local/v1/join`, `POST /local/v1/join/open`, `/join/close`, `/join/accept`), with the login, not in the setup
  mode; so Imp Nexus without a screen can add nodes ([joining a node](doc/devices.en.md#joining-a-node)).
- *Rename* and *Forget* in the node's view on the local page, as ✎ and 🗑 on the node's screen
  (`POST /local/v1/node/name`, `/node/forget`): a node that sends is told to forget this Imp Nexus too, a silent one (or
  one that does not answer) is forgotten only on Imp Nexus; with the login, not in the setup mode. `GET /local/v1/node`
  also gives `active`.
- *Node settings* in the node's view on the local page: the report interval (2–3600 s) and *Ping*, as on the screen
  (`POST /local/v1/node/command`); it shows the saved interval, *Edit* shows the field; the range is one pair of constants for both (`IMPLAB_NODES_INTERVAL_MIN`, `_MAX`).
- *Warnings* in the node's view on the local page, as *Node settings → Warnings* on the screen: *No data after*,
  *Offline* and the thresholds of each quantity, saved at once (`POST /local/v1/node/warnings`); it shows what is
  saved, *Edit* shows the fields; the longest delay is one constant for both (`IMPLAB_WARNING_DELAY_MAX`).
- *History* in the node's view on the local page, as the node's *History* screen: the same filters, texts and pages
  of 4 periods, read from the card when asked (`GET /local/v1/node/history`); the texts of a period are one place for
  both (`implab_period_what()`, `implab_period_when()` in `lib/events`).
- *Chart* in the node's view on the local page, as the node's *Chart* screen: the same quantities, 1 h, 24 h and 7 d,
  min, avg and max (`GET /local/v1/node/chart`); Imp Nexus reads the card, the browser draws the points. Min, avg and
  max and which quantities have a chart are one place for both (`implab_chart_stats()`,
  `implab_quantity_has_chart()`).
- The *Warnings* list on the local page, as on the screen: *⚠ n* in the header (red with an error) opens it, a row
  opens its node or *Settings*; *⚠ Set time* while the clock is not set (`GET /local/v1/warnings`, with the login, not
  in the setup mode). The list is one module for both (`lib/attention`, `implab_attention_*()`), so the screen no
  longer keeps its own copy of the whole list in RAM.
- *◀ Earlier* and *Later ▶* in the node's view on the local page: the order of the nodes, as in *Settings → Nodes* on
  the screen (`POST /local/v1/node/move`; `GET /local/v1/node` gives the node's `place` and `of`).
- The table of Imp Nexus variants: which functions there are with a screen and without one
  ([variants](doc/devices.en.md#variants)); the boards table names the variants of each board.

### Changed

- Every Build entry and familiar variant also names `EXTRA_DTC_OVERLAY_FILE` (empty without an overlay;
  `overlay` in `familiar.toml`), and `scripts/check-variants.py` compares it too.

### Fixed

- The node's *History* screen showed a warning above the maximum as `< min` (`Temperature < min, value 25.31`): the
  limit is now read from `limit=` of the event.

## v0.1.0 — 2026-12-06

The first open-source release of Imp Lab: Imp Nexus and a node type that work offline, without a server.

| Part | Version | Tag |
|---|---|---|
| Imp Nexus | 0.1.0, ImpTalk 1 | `nexus/v0.1.0` |
| IL-TH1 | 0.1.0, ImpTalk 1, Imp Nexus ≥ 0.1.0 | `IL-TH1/v0.1.0` |
| ImpTalk | 1 ([specification](doc/imptalk.en.md)) | |
| SD card format | 1 ([specification](doc/card.en.md)) | |
| Settings in flash (Imp Nexus, node) | 1 | |
| Security log format | 1 | |
| Zephyr | v4.5.0 | |
| Boards | Seeed XIAO ESP32-C6 (Imp Nexus and IL-TH1) | |

### Added

- Imp Nexus ([devices](doc/devices.en.md#imp-nexus)):
  - a 3.5" touch screen, the SD card, Wi-Fi and the time from SNTP;
  - readings and events written to the card, 15-minute summaries and charts of a day;
  - warnings from the user's thresholds, the node list and the node errors;
  - the PIN and the settings in flash, the security log in flash.
- Imp Nexus add-on `web.conf` ([local page](doc/devices.en.md#local-page)): Imp Nexus's own network and a local HTTPS
  page with the card's files to download after logging in with the PIN.
- Node type IL-TH1: temperature and humidity (AHT10), chip temperature; joining over BLE, signed ImpTalk messages,
  events queued for Imp Nexus, link report (`S0301`).
- Specifications with test vectors: [ImpTalk](doc/imptalk.en.md), [result codes](doc/codes.en.md),
  [SD card format](doc/card.en.md).
- Development: VS Code tasks, Twister tests on `native_sim` and on the board, static analysis, test coverage,
  memory budget check ([getting started](doc/getting-started.en.md)).

### Known limitations

- Firmware updates over USB only (no MCUboot yet).
- No server (ImpSync, from 0.2.0), no export, no BLE API for phones.
- IL-TH1 does not sleep; battery nodes come later.
- One board: Seeed XIAO ESP32-C6.
- The local page and the own network are an add-on (`web.conf`): they are not in the default build
  ([add-ons](doc/firmware.en.md#firmware-add-ons)).
- The flash is not encrypted: someone with physical access to the board can read the Wi-Fi passwords, the keys and the
  PIN hash ([security](doc/security.en.md)).
