# Imp Lab

*[Wersja polska](doc/README.pl.md)*

Imp Lab is open-source firmware and hardware for small IoT devices that **monitor conditions**: they measure, store
the readings and warn when the conditions go outside the set limits.

> **Status: 0.1.0, the first release: early, but working.** An Imp Nexus and one node type run on the XIAO ESP32-C6,
> fully offline; there is no server yet. It is tested on one setup, so expect rough edges. Warnings only inform:
> do not rely on Imp Lab alone where a failure could cause damage. The card format, ImpTalk and the result codes
> are versioned, and changes follow their compatibility rules.

## Goal

Imp Lab is the open-source part of a larger ecosystem, [Imp Cauldron](https://impcauldron.com/). It is meant to help
monitor conditions in home food processing. It measures, among others, temperature and humidity, shows the
readings, stores them on the SD card and warns when the conditions go outside the set limits.

Imp Lab works on its own: **no server is required**. Imp Cauldron or another compatible server only extends it.

Principles:

- **Fully functional without a server.** Imp Nexus collects, stores, shows and exports data by itself.
- **A server is an optional extension**, mainly for long-term storage and data processing. Imp Nexus connects to
  any server that speaks the open ImpSync protocol: Imp Cauldron, your own, or a third party's.
- **Every communication channel is public.** The node link, the local web page and API, BLE and the server protocol
  have public specifications; no device feature is available only through closed software.
- **Many boards.** The firmware is built on Zephyr RTOS and does not use features available from only one vendor.
- **The user decides.** The system watches the conditions and warns, e.g. when a temperature limit is crossed, but
  does nothing on the user's behalf: the user takes the action.
- **The data belongs to the user.** Imp Nexus stores only raw measurements, always first on its own SD card.
  There is no server connection yet; the plan: the server is optional and never needed for the basic operation,
  so the data can stay with the user only. If the user connects one, only the data the server needs goes there,
  nothing that identifies a person, and the ImpSync specification will list exactly which fields are sent.

The target system:

- **Imp Nexus**: mains powered, with a screen (touch or rotary encoder) or without one, then used from the local web
  page; an SD card and its own sensors.
- **Nodes**: many types with different sensors, mains or battery powered (the battery ones sleep most of the time);
  linked to Imp Nexus over BLE and, for a longer range, over LoRa.
- **Local access**: the screen, a local web page and API over Wi-Fi, and BLE for phones: history, charts, export
  (CSV or a raw format), settings.
- **Server (optional)**: raw readings sent over ImpSync for long-term storage, remote access and notifications.
- **Hardware**: tested boards with wiring and pinout, and later 3D-printable enclosure models.

## What works in 0.1.0

- an Imp Nexus on the XIAO ESP32-C6 with a touch screen, an SD card and Wi-Fi: readings and events stored on the card,
  charts and warnings from thresholds on the screen;
- the node type IL-TH1 (temperature and humidity, AHT10), joined to Imp Nexus over BLE with signed ImpTalk messages;
- an optional local web page (an add-on of the build): the files of the SD card to download after logging in with
  the PIN.

The firmware is built on [Zephyr RTOS](https://www.zephyrproject.org/) and is meant to run on many boards.
The first board is the Seeed XIAO ESP32-C6.

## Part of the Imp Cauldron ecosystem

Imp Lab is the open-source **hardware and firmware** part of a larger project called
**[Imp Cauldron](https://impcauldron.com/)**.

- **Imp Lab** (this repo, open source) is the devices: measuring, storing data locally, the screen, the local
  web page and the APIs.
- **Imp Cauldron** (a separate, closed-source project) is a server with extended features built on top of the
  data from Imp Lab devices: long-term storage, charts, data processing, suggestions and predictions, remote access
  and a mobile app. A basic Imp Cauldron account is free.

Specifications ready today: [ImpTalk](doc/imptalk.en.md) (nodes ↔ Imp Nexus), the [result codes](doc/codes.en.md) and
the [SD card format](doc/card.en.md).

What a server adds: long-term storage beyond the SD card, access from outside your local
network, remote notifications, and data processing such as predictions.

**You can run your own server.** The server protocol is open, so anyone can write a compatible server and
connect their devices to it instead of Imp Cauldron.

## Documentation

All documentation is in [`doc/`](doc/), in English (`name.en.md`) and Polish (`name.md`).

| Document | Polski | Contents |
|---|---|---|
| [Changelog](CHANGELOG.md) | [Lista zmian](doc/CHANGELOG.pl.md) | the changes of each release, with the versions of the parts, protocols and formats |
| [Getting started](doc/getting-started.en.md) | [Przygotowanie środowiska](doc/getting-started.md) | set up the development environment, build and flash, step by step (Linux) |
| [Architecture](doc/architecture.en.md) | [Architektura](doc/architecture.md) | the system: principles, components, data flow and data model, repo layout, glossary |
| [Devices](doc/devices.en.md) | [Urządzenia](doc/devices.md) | Imp Nexus, nodes, warnings |
| [Hardware](doc/hardware.en.md) | [Sprzęt](doc/hardware.md) | supported hardware and its wiring: boards, Imp Nexus and node pinout, sensor, RTC |
| [Communication](doc/communication.en.md) | [Komunikacja](doc/communication.md) | Imp Nexus's local web page and its endpoints |
| [Firmware](doc/firmware.en.md) | [Firmware](doc/firmware.md) | layers, code structure, portability, tests and static analysis, updates, adding a board |
| [Security](doc/security.en.md) | [Bezpieczeństwo](doc/security.md) | security model and how to report vulnerabilities |
| [ImpTalk](doc/imptalk.en.md) | [ImpTalk](doc/imptalk.md) | specification: messages between nodes and Imp Nexus, with test vectors |
| [Result codes](doc/codes.en.md) | [Kody wyników](doc/codes.md) | specification: the `S` and `E` codes, their weights and texts |
| [SD card format](doc/card.en.md) | [Format karty SD](doc/card.md) | specification: the files on Imp Nexus's card, with an example |

## Repository layout

```text
west.yml        west manifest: Zephyr version and selected modules
app/            firmware applications: Imp Nexus and the node types (app/nodes/<type>/)
lib/, include/  shared code and its headers
ui/             LVGL screens of Imp Nexus
tests/          tests run with Twister (native_sim and boards)
zephyr/         Zephyr module definition (module.yml), not the Zephyr source;
                together with CMakeLists.txt and Kconfig it makes lib/ available to the apps and tests
scripts/        development helper scripts
familiar/       ImpFamiliar: a command-line tool over the lab's tools (Apache-2.0, its own docs)
familiar.toml   the Imp Lab configuration of ImpFamiliar: build variants, commands, board types
doc/            documentation (English *.en.md and Polish *.md)
.vscode/        VS Code settings, recommended extensions and tasks
```

## License

- Firmware and code: [GPL-3.0](LICENSE)
- ImpFamiliar (the folder `familiar/`): [Apache-2.0](familiar/LICENSE), a license other than the rest of the repo

Zephyr RTOS and its modules are fetched separately by `west` and keep their own licenses (mostly Apache-2.0).
