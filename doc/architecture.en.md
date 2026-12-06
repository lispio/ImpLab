# Imp Lab — architecture

*[Wersja polska](architecture.md)*

> This document gives an overview of the architecture of Imp Lab. Details of each part are in separate documents
> ([list](#documents)).

## What Imp Lab is

Imp Lab is open-source firmware for IoT devices for **measurement** in uses such as fermentation, cheese and meat
curing chambers, wine cellars, greenhouses, smokehouses or small weather stations. In 0.1.0 it measures temperature
and humidity.

## Principles

- **KISS (Keep It Simple, Stupid).** We choose the simplest solution that works, in code, tools, documentation
  and architecture. No layers, options or features "just in case"; standard Zephyr mechanisms instead of our own.
- **Security is the exception to KISS.** We don't simplify it at the cost of protection, but we don't
  overcomplicate it either: proven standards and well-known mechanisms, no home-made cryptography, no layers
  without a concrete threat.
- **Works without a server.** Imp Nexus collects, stores and shows data on its own.
- **The links and formats have public specifications** ([ImpTalk](imptalk.en.md), [codes](codes.en.md),
  [card format](card.en.md)); no device feature is available only through closed software.
- **Many boards.** The firmware is built on Zephyr RTOS and does not use features available from only one vendor.
  The only board in 0.1.0 is the Seeed XIAO ESP32-C6.
- **The data belongs to the user.** Imp Nexus stores raw measurements, always first on its own SD card.

## System components

```mermaid
flowchart LR
  N1[Node] -- "ImpTalk (BLE)" --> M[Imp Nexus]
  N2[Node] -- "ImpTalk (BLE)" --> M
  M -- "local page (Wi-Fi)" --> B[Browser]
```

| Component | Role | Details |
|---|---|---|
| **Imp Nexus** | touch screen, SD card, Wi-Fi, mains powered; collects data from the nodes, stores it and shows it | [devices: Imp Nexus](devices.en.md#imp-nexus) |
| **Node** | sensors only, no screen; mains powered (IL-TH1); reports to Imp Nexus over BLE | [devices: nodes](devices.en.md#nodes) |
| **Browser** | the local page served by Imp Nexus (the `web.conf` add-on): downloading the card's files | [communication: local page](communication.en.md#local-page) |

| | Imp Nexus | Node |
|---|---|---|
| IP network | for the time from SNTP and the local page; without it Imp Nexus keeps working | not needed |
| Screen | required | none |
| Sensors | the sensor `sys` (Imp Nexus's state) | any set of sensors (IL-TH1: AHT10 and `sys`) |
| Data storage | SD card | none |
| Identifier | `hw_id` (local only) | `node_uuid` + `node_id` assigned by Imp Nexus |
| Power | mains | mains (IL-TH1) |

## Data flow

1. A sensor on Imp Nexus or a node takes a measurement periodically.
2. The node passes the readings to Imp Nexus over `ImpTalk`.
3. Imp Nexus assigns the reading an increasing number `seq` and **stores it on the SD card**.
4. Readings are available locally: on the screen, on the card and as files to download from the local page.

Imp Nexus stores the raw readings unchanged; the 15-minute summaries for the charts are separate `.SUM` files next
to them ([card format](card.en.md)). It does not calibrate or convert units. Details: [data model](#data-model),
[storage on the card](devices.en.md#data-storage-on-the-sd-card).

## Data model

### Hierarchy

Data is described by the hierarchy **Imp Nexus → node → sensor → quantity**:

```
Imp Nexus
 ├── node 0 = Imp Nexus itself
 │     └── sensor "sys"                    → mcu_temperature, uptime, heap_free, …, sd_free_mb
 └── node 1 (IL-TH1)
       ├── sensor "i2c0-38"     (aht10)    → temperature, relative_humidity
       └── sensor "sys"                    → mcu_temperature, uptime
```

- `sensor_id` is **fixed and derived from the hardware**, so it survives a restart: `i2c<bus>-<address>`, `sys`
  for diagnostics. A new sensor = a new `sensor_id`.
- The list of sensor types is open. Quantities come from a catalog in the protocol specification;
  quantities outside the catalog have the `x_` prefix.

### Raw data

- **Imp Nexus stores raw values only.** It does not average them when storing, calibrate or convert units; the
  summaries for the charts are separate files.

### Format versions

- Data stored on the device has a format number: the settings in flash (`implab/format`) and the files on
  the card (`IMPLAB/FORMAT.TXT`). The number grows only with a change an older firmware would read wrong.
- An older firmware does not write a card of a newer format, and of newer settings it uses those it knows
  ([files on the card](devices.en.md#files-on-the-card), [settings](devices.en.md#settings-and-pin)).

### Firmware and protocol versions, releases

- **Every part has its own version.** Imp Nexus and every node type (e.g. `IL-TH1`, also the types of other
  authors) have a number of their own in their `VERSION` file (`app/nexus/VERSION`, `app/nodes/IL-TH1/VERSION`).
  Imp Nexus can stay on a stable version while the work goes on the nodes.
- **Numbers by semver** (`major.minor.patch`):

  | Change | Number | Examples |
  |---|---|---|
  | **incompatible**: old devices or data stop working with the new one | **major** | a new ImpTalk version an old firmware does not understand; data a new firmware does not read without the user acting (e.g. the node has to be joined again) |
  | **a new function**, and the old still works | **minor** | a new node type, UI changes, **a compatible extension of the protocol**: a new field of the node information, a new event code, a new message type from the reserved range, a new link for the same messages |
  | **a fix** with no new functions | **patch** | a bug fix, a font change |

  Before 1.0.0 the releases of Imp Lab are minor (0.1.0, 0.2.0, …); the compatibility rules apply from 0.1.0 (e.g.
  0.2.0 reads the data of 0.1.0).
- **Imp Nexus–node compatibility is set by the ImpTalk version, not by firmware numbers.** The ImpTalk version
  (1, the first byte of every message and the join information) grows **only with an incompatible change**;
  compatible extensions, also a new link, leave it as it is.
  - Imp Nexus serves every node that speaks an ImpTalk version it supports, whatever the node's firmware number
    (Imp Nexus does not know the numbering of other authors' types and does not need to).
  - The release's changelog entry gives the ImpTalk versions Imp Nexus supports (e.g. "ImpTalk 1") and, for a node
    type, the one it needs (e.g. "ImpTalk 1, Imp Nexus ≥ 0.1.0"). Raising the ImpTalk version is a major of the firmware that
    stops understanding the previous one.
- **Releases as git tags** (annotated `git tag -a`, only on the `main` branch, created only by the repo owner):
  - `nexus/v0.1.1`, `IL-TH1/v0.1.2`: a release of **one part**, the usual kind of release. The prefix is `nexus` or
    the node type code, the number is the one in that part's `VERSION` file.
  - `v0.1.0`, `v0.2.0`, …: a rare release of **the whole Imp Lab**; the parts in that commit work together. The same
    commit also has the tags of the parts that changed. The first open-source release has three tags: `v0.1.0`,
    `nexus/v0.1.0` and `IL-TH1/v0.1.0`.
  - A fix release is made on a `fix/<released version>-<name>` branch from the tag of that version and gets the
    next free number.
- **The build identifier** is computed only from the tags of its own part and has no prefix
  ([firmware version number](firmware.en.md#firmware-version-number)), e.g. `v0.1.0-3-g0123456789ab`.
- Every release has an entry in the [changelog](../CHANGELOG.md) (PL: [`CHANGELOG.pl.md`](CHANGELOG.pl.md)); the
  heading of the entry is exactly the tag, e.g. `## nexus/v0.1.1 — 2027-01-15`.

### Value representation

- Data is mostly integers and low-precision floating-point numbers; the amounts sent are small.
- Values are stored as **integers with a scale** (e.g. `2481` with scale `0.01` = 24.81).
  This avoids rounding errors and makes messages smaller.
- The scale is the number of decimals **per quantity** in the list of quantities
  ([`lib/sensors/models.c`](../lib/sensors/models.c)), because one precision does not fit all.
  Examples:

  | Quantity | Example scale | Reason |
  |---|---|---|
  | `temperature` | `0.01` | 24.81 °C |
  | `specific_gravity` | `0.0001` | 1.0480; with 2 decimals 1.048 and 1.052 give the same value |
  | `co2` | `1` | ppm, integer |

- Implementation: `implab_value_from_sensor()` in [`lib/value`](../lib/value/value.c)
  ([header](../include/implab/value.h)) converts a Zephyr sensor reading to an integer with a scale, rounded to the
  nearest value; tests in [`tests/lib/value`](../tests/lib/value/src/main.c).

### Error and command codes

- Results, errors and system commands are sent as **numbers**, not as text.
- **One result code everywhere:** the same code is seen on Imp Nexus's screen, in the log, in the events
  on the card and on the server, with no translation of one code into another. It is written as a letter and
  4 digits: `E` for errors, `S` for success:

  ```text
  E 1 101                                     S 0 000
    │  └── the error within the area (101)      │  └── the kind of success (000 = done)
    └───── the area, that is the group of       └───── area 0 = success
           errors (1 = sensor)
  ```

  The first of the three digits is the kind (of cause or of success), e.g. `E12xx` is a sensor reading, and `x00`
  is the general code of that kind. Messages (ImpTalk, ImpSync) carry only the number (2 bytes); the letter
  follows from the number: below 1000 `S`, from 1000 `E`. In a database `code = 0` is done, `code < 1000` is a
  success and `code >= 1000` is an error.

  | Area | What it is about | Kinds |
  |---|---|---|
  | S0xxx | success | the kind is the area the success is about, as for errors: 0 done (`S0000`, 0 in messages, the same as "no error"), 2 node (`S0201` a node started), 3 link node ↔ Imp Nexus (`S0301` link report), 8 own results of a node type (`S0801`–`S0899`), 9 successful actions about security; the rest reserved |
  | E1xxx | sensor | 1 not available, 2 reading, 3 calibration and settings, 4 the user's thresholds |
  | E2xxx | the node itself | 1 power, 2 memory and settings, 3 firmware, 4 configuration, 5 hardware and system (as Imp Nexus's 45: restart, temperature), 8 own codes of a node type (`E2801`–`E2899`), 9 security (`E2901`–`E2949` common, `E2950`–`E2999` own of a node type); the texts of the own codes are in the node type's table, not in messages ([codes](codes.en.md#8-own-codes-and-extensions)) |
  | E3xxx | link node ↔ Imp Nexus (ImpTalk) | 1 radio and range, 2 joining, 4 commands, 9 security |
  | E4xxx | Imp Nexus itself | 1 SD card, 2 memory and settings, 3 time, 4 limits, 5 hardware and system |
  | E5xxx | link Imp Nexus ↔ server (ImpSync) | 1 network, 2 TLS and certificate, 3 pairing, 4 protocol, 5 server commands, 9 security |
  | E6xxx | Imp Nexus ↔ local network and user | 1 Wi-Fi, 2 Imp Nexus's own network, 3 local page, 9 security (PIN) |
  | E7xxx, E8xxx | reserved for future areas | — |
  | E9xxx | extensions from outside the project (own nodes, servers) | — |

- `S0001`–`S0999` are kinds of success by area (e.g. `S02xx` node, `S03xx` link) and steps of longer
  operations: e.g. for an update one code for the transfer and one for the installation, and an error code only at
  the step that failed. Codes get their numbers when they are needed.
- Every code has a **severity** in the code table: `S` codes always **info**, `E` codes **warning** or
  **error**. The severity does not change the code and is not sent separately; the server takes it from the code
  table. A code unknown to the firmware or the server has the severity **error**, so a new problem is not missed.
- **Kind 9 is, in every area, security and suspicious behaviour**: a wrong PIN, a lockout after several
  wrong PINs, a message with a bad signature, a replayed (recorded) message, a command not on the consent list.
  **The golden rule:** kind 9 always and only means security, in every area, on Imp Nexus and the nodes, in `E`
  codes (errors and suspicious behaviour, `Ex9xx`) and `S` codes (successful actions about security, e.g. a PIN
  change, `S09xx`), also in the own codes of node types and in extensions (`E99xx`). Kinds 1–8 never mean
  security.

  ```text
  E 3 9 01
    │ │ └── the case
    │ └──── kind 9 = security (the same in every area)
    └────── area 3 = link node ↔ Imp Nexus
  ```

  A security code is seen from the number alone, also when the firmware or the server does not know it (an
  unknown code of kind 9 has the text `security alert`); in a database `(code / 100) % 10 = 9` is enough. The
  area tells where it happened. Security codes have at least the severity **warning** (a single event, e.g. one
  wrong PIN), and repeated or dangerous ones, e.g. a lockout or a command not on the consent list, **error**.
  Like all codes they carry no data: "wrong PIN" without the digits, "bad signature" without the key or the
  message.
- `S` and `E` codes are **system** codes. Warnings set by the user (thresholds, e.g. a temperature above
  its maximum) are separate: they are the user's rules with their own events ([warnings](devices.en.md#warnings)).
- The **code** is what matters: it is always shown in full and first. The text next to it is only a short
  hint: at most **48 characters**, ASCII, no data of a device (`IMPLAB_ERROR_TEXT_MAX` in
  [`errors.h`](../include/implab/errors.h); a test checks every text). Where room is short the text may be cut,
  the code never. The full cause and what to do are in the docs at that code. A new code gets a text within the
  limit and a severity, and its description and advice go into the table in the docs.
- A code this firmware does not know (e.g. from a newer version) is shown with the text of its kind or
  area, e.g. `E1250 sensor reading error`; the server stores an unknown code without interpreting it.
  The codes: [node errors](devices.en.md#node-errors), [join errors](devices.en.md#join-errors),
  [command results](devices.en.md#commands-to-a-node). The full list of codes with their weight,
  text and what to do: [codes specification](codes.en.md#7-list-of-codes); in the firmware:
  [`include/implab/errors.h`](../include/implab/errors.h).
- The node rejects an unknown command code with `E3401` (command not supported).

### Event details

An event's detail is `name=value` fields (e.g. `node=3 repeats=56`). The code is in a column of its own, and
a field name means the same everywhere:

| Field | Meaning | Example |
|---|---|---|
| `devices=N` | a state: how many **now** | `wifi_ap_joined devices=2` |
| `count=N` | how many items | `values_lost count=5` |
| `repeats=K` | how many times the same thing was **not** written since the previous entry | `node_refused E3901 node=3 repeats=56` |

- An event that may come again and again is written at most once per `IMPLAB_EVENT_REPEAT_EVERY_MS` (1 h)
  for each source (node and code, device in the network). `repeats` then always means "per hour" and can be
  compared across events. This is how `node_refused`, `wifi_ap_joined`, and in the node `E3103` work.
- A new event uses these names instead of making its own.
### Reporting modes

Nodes send readings at a set interval (`interval`); Imp Nexus can change the interval with a command.

### Sensor errors and presence

A failed reading gives the event `E1201` at once, without retries; a sensor that did not start gives `E1101` and
stays unavailable until a restart.

## Access channels

| Channel | Role |
|---|---|
| Imp Nexus **screen** | main interface: all information, settings and operations, including sensitive ones |
| **Local web page** (Wi-Fi) | an add-on: the list of the card's files and their download after logging in with the PIN |

Settings and sensitive operations (e.g. the PIN, forgetting a node) are on Imp Nexus's screen only. Details:
[Imp Nexus interface](devices.en.md#user-interface).

## Identity

- A node has its own `node_uuid`; in communication with Imp Nexus it uses a short `node_id`.
- A UUID identifies but does not protect; the node's identity towards Imp Nexus is proven by a signature with the
  pair's key.

Details: [node UUID](devices.en.md#node-uuid).

## Security

- The code is public, so the firmware contains no shared secrets; secrets are created on the device.
- In 0.1.0 the firmware is flashed over USB only.

Details: [security.en.md](security.en.md).

## Firmware

The firmware is built on **Zephyr RTOS**, which provides most of the hardware layer: drivers, file systems,
networking, cryptography, BLE and LVGL. Board features are described by devicetree and Kconfig, not by code, so the
same firmware builds for different boards. Portability, tests and static analysis are checked locally (Twister, GCC
analyzer).

Dependencies are fetched by `west` from the [`west.yml`](../west.yml) manifest. How to set up the environment,
build and flash: [getting-started.en.md](getting-started.en.md).

Details: [firmware.en.md](firmware.en.md).

## Repository layout

```text
ImpLab/
├── west.yml                 # west manifest: exact Zephyr version and required modules
├── zephyr/module.yml        # the repo as a Zephyr module (makes lib/ and include/ available to apps and tests)
├── app/
│   ├── nexus/               # Imp Nexus application: assembles the modules from lib/
│   └── nodes/IL-TH1/        # the IL-TH1 node application (a folder per type family): assembles the modules from lib/
├── lib/                     # logic: modules shared by the applications and tests
├── include/implab/          # headers of the shared code
├── ui/                      # LVGL screens (touch and encoder)
├── tests/                   # ztest + Twister
├── scripts/                 # development helper scripts (e.g. choosing the board to flash)
├── .vscode/                 # VS Code settings, recommended extensions and tasks
└── doc/                     # documentation (list below)
```

The `app/`, `lib/` and other directories grow with the code and may change.
The split rule (the application assembles, the logic lives in `lib/`) and the list of modules:
[firmware.en.md](firmware.en.md#code-structure).

## Documents

Every document exists in Polish (`name.md`) and English (`name.en.md`), and both are updated together.
When a part of a document grows a lot, it will be moved to a separate file.

| Document | Contents |
|---|---|
| [getting-started.en.md](getting-started.en.md) | setting up the environment, building and flashing, step by step |
| [architecture.en.md](architecture.en.md) | this document: principles, components, data flow and data model, repo layout, glossary, licenses |
| [devices.en.md](devices.en.md) | Imp Nexus (required parts, interface, SD card), nodes (types, ImpTalk in Imp Lab, joining, commands), warnings |
| [hardware.en.md](hardware.en.md) | supported hardware and its wiring: boards, Imp Nexus and node pinout, sensor, RTC |
| [imptalk.en.md](imptalk.en.md) | the ImpTalk v1 specification (node ↔ Imp Nexus): messages byte by byte, cryptography, joining, BLE, test vectors |
| [card.en.md](card.en.md) | the SD card format 1 specification: files, fields, CRC, events, compatibility, an example card as test vectors |
| [codes.en.md](codes.en.md) | the result codes v1 specification: the layout of a code, weight, an unknown code, the full list of codes |
| [communication.en.md](communication.en.md) | the local page: endpoints, login, HTTPS |
| [firmware.en.md](firmware.en.md) | layers, code structure, portability, tests and static analysis, updates, adding a board |
| [security.en.md](security.en.md) | security assumptions and mechanisms, vulnerability reporting |
| [CHANGELOG.md](../CHANGELOG.md) | changelog: an entry for each release, with the versions of the parts, protocols and formats |

Specifications: [ImpTalk](imptalk.en.md), [codes](codes.en.md), [card format](card.en.md).

## Glossary

| Term | Meaning |
|---|---|
| **Imp Nexus** | Device with a touch screen, an SD card and Wi-Fi, mains powered. Collects data from the nodes and from its own sensor `sys`, stores it on the card and shows it. |
| **Node** | Device with sensors only (no screen) that reports to Imp Nexus over BLE (ImpTalk). Does not need an IP network. |
| **Sensor** | Physical measuring chip connected to an Imp Nexus or a node. |
| **Quantity** | Measured value with a unit, e.g. `temperature` in `C`. One sensor can measure several quantities. |
| **`node_uuid`** | Persistent UUID of a node. |
| **`node_id`** | Short node number assigned by Imp Nexus when the node joins; `0` = Imp Nexus itself. |
| **`hw_id`** | Hardware identifier read from the chip. Used only locally (e.g. in the device's network name). |
| **`seq`** | Increasing reading number assigned by Imp Nexus and stored on the card; it never repeats. |
| **LMT** | *Last message time*: the time of the node's last message (Imp Nexus's clock). |
| **ALM** | *At last message*: the value from the node's last message, not counted on by Imp Nexus between messages (e.g. the node's uptime). |

## Licenses

- Firmware: **GPL-3.0** (`LICENSE` file).
- Zephyr RTOS and its modules have their own licenses (mostly Apache-2.0); the list of dependencies is in
  [`THIRD_PARTY.md`](../THIRD_PARTY.md).
