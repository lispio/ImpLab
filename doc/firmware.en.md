# Imp Lab — firmware

*[Wersja polska](firmware.md)*

> Part of the [architecture](architecture.en.md).

## Layers

```mermaid
flowchart TB
  APP[app: assembles the device<br/>start-up, threads, wiring of modules and hardware]
  LIB[lib: logic<br/>storage, sensors, ImpTalk, nodes, events, local page]
  UI[ui: LVGL screens<br/>touch / encoder]
  Z[Zephyr RTOS<br/>sensor, fs, settings, net, crypto, LVGL, BLE]
  BRD[boards: devicetree overlays and Kconfig]

  APP --> LIB
  APP --> UI
  LIB --> Z
  UI --> Z
  BRD -. configures .-> Z
```

Most of the hardware layer is provided by Zephyr:

| Need | Zephyr subsystem |
|---|---|
| Sensors | Sensor API and drivers from the Zephyr tree |
| Storing readings | file system on the SD card (FATFS) |
| Identity and secrets | `settings` subsystem |
| Cryptography | mbedTLS / PSA Crypto, `entropy` |
| Networking | Zephyr network stack, TLS sockets |
| Time | SNTP |
| Screen, touch, encoder | LVGL, `input` subsystem (touch controllers, `gpio-qdec`) |
| Local page | Zephyr HTTP server, mDNS |
| BLE (phone, nodes) | Zephyr Bluetooth stack |
| Tests | ztest, Twister, `native_sim` |

One repo with two Zephyr applications (`app/nexus`, `app/nodes/IL-TH1`) and shared sensor code and node message format.

## Code structure

**The application only assembles the parts; the logic lives in `lib/`.**

- `app/nexus/` and `app/nodes/IL-TH1/` contain the start-up, configuration (`prj.conf`, `boards/`), threads, and the wiring of
  the modules to each other and to the hardware from devicetree. They contain no logic that needs testing.
- `lib/<module>/` contains the logic: each module is a separate library enabled by a Kconfig option
  (`CONFIG_IMPLAB_<MODULE>`), with a public header in `include/implab/<module>.h` and tests in `tests/lib/<module>/`.
- This way the same logic is available to Imp Nexus, the node and the tests, and `native_sim` tests check a module
  without building the whole application.
- A module in `lib/` does not depend on an application or a specific board; it gets hardware through the Zephyr API
  or as parameters from the application.

The overall repo layout is in the [architecture](architecture.en.md#repository-layout). The split into modules:

```text
app/
├── nexus/                   # assembles Imp Nexus: start-up, threads, wiring of modules and hardware
│   ├── CMakeLists.txt
│   ├── prj.conf
│   ├── VERSION
│   ├── *.conf               # add-ons and measurements (build configuration)
│   ├── boards/              # <board>.overlay + <board>.conf
│   └── src/
└── nodes/IL-TH1/            # assembles the node IL-TH1: its table of sensors and its own loop
    ├── prj.conf, Kconfig, VERSION, *.conf
    ├── boards/
    └── src/

lib/                         # logic (each directory = a module with tests in tests/lib/<module>/)
├── value/                   # integers with a scale
├── boot_delay/              # start-up delay for tests on a board
├── clock/                   # UTC clock, time zone and daylight saving time, ISO 8601 time text
├── config/                  # settings in flash, PIN
├── wifi/                    # Wi-Fi connection, DHCP, SNTP
├── web/                     # local page: HTTPS server, own key and certificate
├── setup/                   # without a screen: the setup mode (BOOT 5 s), the status LED
├── events/                  # events and the log in RAM, log backend, node history periods
├── seclog/                  # security log in flash
├── reset/                   # reset cause as one of a few reasons, codes E4501-E4503 and E2501-E2503
├── warnings/                # warning rules: thresholds, hysteresis, delay
├── sysmon/                  # Imp Nexus state as readings of the sensor sys
├── storage/                 # writing to the card, seq, limit, card thread, reading from the end, .SUM summaries,
│                            # charts
├── sensors/                 # sensors as quantities: models, reading, list of quantities
├── imptalk/                # node message format and crypto
├── nodes/                   # node registry, NODES.CSV history, error state
├── nodes_ble/               # Imp Nexus side: BLE listening, joining
├── node/                    # the common life of a node: functions for its own loop, BLE transport
├── node_state/              # node side: node_uuid, key, counter
├── node_events/             # the node's queue of events waiting for Imp Nexus
└── rf_switch/               # XIAO ESP32-C6 antenna switch
```

### Node: `lib/node` and `lib/sensors`

**The common node code is a set of functions, not a framework.** A node application writes its own loop and
calls the functions of [`include/implab/node.h`](../include/implab/node.h) where it needs them:

| Function | What it does |
|---|---|
| `implab_node_start(build, list, len)` | the state in flash, the version, build and `node_uuid` in the log, the radio, the LED and the BOOT button; another list of quantities than at joining means joining again |
| `implab_node_join()` | asks to join until the user accepts the node on Imp Nexus |
| `implab_node_measure(sensors, n, &r)` | reads the sensors into a message: the values, or an error entry for each sensor |
| `implab_node_send(&r)` | first what is waiting: the node information, events from the queue, the link report; then signs and sends the readings |
| `implab_node_listen()` | up to 3 receive windows: an acknowledgement or a command of Imp Nexus (answered with a status) |
| `implab_node_interval(default)` | the interval Imp Nexus set, else the default |

- The transport (BLE) is hidden behind the internal `lib/node/transport.h` and chosen in
  Kconfig (`CONFIG_IMPLAB_NODE_BLE`); the node functions have nothing about the radio in their names or
  parameters.
- `lib/sensors` describes sensors as quantities: a *quantity* (name, a Zephyr channel or a function,
  decimals, range of valid values), a *model* (e.g. AHT10 with its quantities, written once in
  [`lib/sensors/models.c`](../lib/sensors/models.c)) and a *sensor* (the device from the devicetree, where it is,
  like `i2c0-38`, and its model). The table of sensors gives the list of quantities sent at joining.
- A sensor works as a whole or not at all: when one of its quantities cannot be read or is out of range,
  the node sends one error entry (e.g. `E1201`) instead of that sensor's values, and the other sensors send their
  values as usual. E.g. the sensor `sys` (chip temperature and uptime) without the chip temperature sensor sends
  `E1101`.
- The list of quantities comes from the build configuration, not from which sensors answered: a sensor
  missing at start gives the error `E1101`, not a shorter list (another list would mean joining again).

#### A new node type

1. A new directory `app/nodes/<type code>/` (model: [`app/nodes/IL-TH1/`](../app/nodes/IL-TH1/)): `CMakeLists.txt`, `prj.conf` with
   `CONFIG_IMPLAB_NODE=y`, the type code `CONFIG_IMPLAB_NODE_TYPE` ([type names](devices.en.md#node-types-and-their-names);
   a wrong code stops the build) and the sensor drivers, `boards/<board>.overlay` with the sensors and aliases,
   `src/main.c` with the table of sensors and the loop.
2. A sensor of a new model: the model in [`lib/sensors/models.c`](../lib/sensors/models.c) (quantities, channels,
   decimals, range) and its declaration in [`include/implab/sensors.h`](../include/implab/sensors.h). A source that
   is not a Zephyr channel (a counter, a duration) is a read function in the model.
3. Another rhythm than a fixed interval (an event, a batch of readings): an own loop with the same functions; the
   common code imposes no schedule.
4. An entry in the list of applications of the **Build** task (the `app` list in
   [`.vscode/tasks.json`](../.vscode/tasks.json), with the type code in its name) and a scenario
   `implab.node.<type code>` in `sample.yaml` (a build for the board).
5. An entry in the table of node types ([devices](devices.en.md#node-types-and-their-names): code, description,
   sensors, board, versions).

- A node can also be made without `lib/node` (another system, another microcontroller): it only has to
  speak ImpTalk with Imp Nexus. The format of messages and joining is in
  [`include/implab/imptalk.h`](../include/implab/imptalk.h) and [`imptalk_ble.h`](../include/implab/imptalk_ble.h),
  the result codes in [`errors.h`](../include/implab/errors.h).

## Build configuration

A build puts its configuration together from several files in this order, and a later file overrides a value of an
earlier one:

1. the application's `prj.conf`: common to all boards;
2. `boards/<board>.conf`: only for that board (hardware, memory, stacks from measurement);
3. the files of `EXTRA_CONF_FILE`: add-ons and measurements, in the given order.

Pins and hardware are in a separate devicetree file, `boards/<board>.overlay` ([hardware](hardware.en.md)). The
defaults of the Imp Lab options are in the `Kconfig` of the modules (`lib/<module>/Kconfig`, `ui/Kconfig`) and of the
application. Every Zephyr option in the `.conf` files has a comment with its reason or measurement.

**`EXTRA_CONF_FILE`** is a list of files separated by `;`, and with several files the whole value is quoted:
`"-DEXTRA_CONF_FILE=stacks.conf;web.conf;web_probe.conf"`. The order matters, because the later file wins:
`web_probe.conf` shortens the stack report of `stacks.conf` from 10 min to 1 min. **An empty value**
(`-DEXTRA_CONF_FILE=`) means the basic build, without add-ons. CMake remembers `EXTRA_CONF_FILE` in the build
directory, so every entry of the **Build** list names it, also when empty; otherwise a build without it would keep the
add-on of the build before. With a plain `west build` by hand, switching the variant needs `-p always`.

**`EXTRA_DTC_OVERLAY_FILE`** is the same for the devicetree: overlay files of the application applied after
`boards/<board>.overlay`, empty without one. Imp Nexus without a screen has one (`headless.overlay`). CMake remembers
it too, so every entry of the **Build** list names it, also when empty.

### Configuration files

**Imp Nexus** ([`app/nexus/`](../app/nexus/)):

| File | Kind | What it sets |
|---|---|---|
| `prj.conf` | common | logging; the screen and LVGL (22 KB pool, only the widgets and draw formats in use); Imp Lab modules: UI, events, settings in flash, security log, nodes; stack canaries |
| `boards/xiao_esp32c6_esp32c6_hpcore.conf` | board | hardware stack protection; SPI and I2C of the screen; the SD card without automatic formatting; writing to the card and the `sys` readings; Wi-Fi as a client; BLE to the nodes; 80 KB kernel heap; thread stacks from measurement; security log of 64 entries |
| `boards/native_sim_native_64.conf` | board (PC) | a larger LVGL pool for the UI preview on the PC (64-bit pointers) |
| `boards/<board>.overlay` | devicetree | pins of the screen, touch, card and the Imp Lab aliases ([hardware](hardware.en.md#imp-nexus)) |
| `web.conf` | add-on | the local HTTPS page and the own network: TLS (versions, ciphers), HTTP server, the name `implab-xxxx.local` (mDNS), more network buffers, larger stacks ([add-ons](#firmware-add-ons)) |
| `headless.conf` | add-on, with `web.conf` and `headless.overlay` | Imp Nexus without a screen: no display, touch, LVGL and screens (`ui/`), the page always on, the setup mode (BOOT 5 s) ([add-ons](#firmware-add-ons)) |
| `headless.overlay` | devicetree add-on | without the display module: the card reader alone on SPI (CS D7), the AHT10 on I2C ([hardware](hardware.en.md#imp-nexus-without-a-screen)) |
| `budget.conf` | build only, never flashed | with `web.conf` adds the server's TLS client, DNS, SNTP and full BLE, so the build report shows the RAM and flash of the full Imp Nexus (`CONFIG_IMPLAB_BUDGET_PROBE`, [memory budget](#tests-and-analysis)) |
| `stacks.conf` | measurement | every 10 min the stack use of every thread in the log; larger log buffers |
| `web_probe.conf` | measurement, with `stacks.conf` and `web.conf` | every 30 s the libc heap (mbedTLS) and the network buffers in the log; stacks every minute |
| `tls_probe.conf` | measurement | connects to `https://impcauldron.com/` (TLS 1.2 and 1.3) and gives the peak of the mbedTLS heap (`CONFIG_IMPLAB_TLS_PROBE`) |
| `Kconfig` | application options | `IMPLAB_BUDGET_PROBE`, `IMPLAB_TLS_PROBE`, turned on only by the files above |
| `sample.yaml` | Twister scenarios | [build variants](#build-variants) |

**Node IL-TH1** ([`app/nodes/IL-TH1/`](../app/nodes/IL-TH1/)):

| File | Kind | What it sets |
|---|---|---|
| `prj.conf` | common | type code `IL-TH1` and description; the node module; BLE: advertising the readings, listening for commands, a connection for joining; stack canaries |
| `boards/xiao_esp32c6_esp32c6_hpcore.conf` | board | hardware stack protection |
| `boards/<board>.overlay` | devicetree | sensor, LED, BOOT ([hardware](hardware.en.md#node-il-th1)) |
| `link.conf` | measurement | the link report (`S0301`) every minute instead of every hour |
| `stacks.conf` | measurement | every 10 min the stack use in the log |
| `Kconfig` | application options | `IMPLAB_NODE_SEND_S` ([options](#imp-lab-options-to-change)) |
| `sample.yaml` | Twister scenarios | [build variants](#build-variants) |

### Build variants

| Application | `EXTRA_CONF_FILE` | `EXTRA_DTC_OVERLAY_FILE` | Entry of the **Build** list | Twister scenario | What for | Notes |
|---|---|---|---|---|---|---|
| Imp Nexus | empty | empty | *Imp Nexus* | `implab.nexus` (XIAO and native_sim) | the normal firmware | on the PC the same in the **UI on PC** task |
| Imp Nexus | `web.conf` | empty | *Imp Nexus + web page and own network (web.conf)* | `implab.nexus.web` | firmware with the local page and the own network | an add-on, more RAM ([add-ons](#firmware-add-ons)) |
| Imp Nexus | `web.conf;headless.conf` | `headless.overlay` | *Imp Nexus without a screen: web page, card reader and AHT10 (…)* | `implab.nexus.headless` | Imp Nexus without a screen | a trimmed version of the same application, the same version number; other hardware, so its own role in familiar (`nexus-headless`) |
| Imp Nexus | `stacks.conf;web.conf;web_probe.conf` | empty | *Imp Nexus + web.conf, measurement: memory and stacks in the log (…)* | `implab.nexus.web_probe` | memory of the page | a measurement: flashed only for the test |
| Imp Nexus | `stacks.conf` | empty | *Imp Nexus, measurement: stacks in the log (stacks.conf)* | `implab.nexus.stacks` | stack use | a measurement: only for the test, after changes to threads, Wi-Fi or BLE |
| Imp Nexus | `tls_probe.conf` | empty | *Imp Nexus, measurement: TLS client memory (tls_probe.conf)* | `implab.nexus.tls_probe` | memory of the TLS client | a measurement: only for the test; needs Wi-Fi with internet |
| Imp Nexus | `web.conf;budget.conf` | empty | none | `implab.nexus.budget` | memory budget | build only, in the **Test** task, never flashed, so no **Build** entry |
| node | empty | empty | *node IL-TH1 (temperature and humidity, AHT10)* | `implab.node.IL-TH1` | the normal firmware | |
| node | `link.conf` | empty | *node IL-TH1, measurement: link every minute (link.conf)* | `implab.node.IL-TH1.link` | the link report every minute | a measurement: to check the link at a place |
| node | `stacks.conf` | empty | *node IL-TH1, measurement: stacks in the log (stacks.conf)* | `implab.node.IL-TH1.stacks` | stack use | a measurement: only for the test |

### Firmware add-ons

Features a smaller board has no memory for are an add-on: a separate `.conf` file in the application that turns them on
in Kconfig together with their settings. The core has them off by default. For Imp Nexus it is the local page with the
own network (`app/nexus/web.conf`):

```
west build -p always -b xiao_esp32c6/esp32c6/hpcore ImpLab/app/nexus -d build/xiao -- -DEXTRA_CONF_FILE=web.conf
```

In VS Code it is the entry *Imp Nexus + web page and own network (web.conf)* of the **Build** task. The screens show only
what is in the firmware (`CONFIG_IMPLAB_UI_WEB`, `CONFIG_IMPLAB_UI_WIFI_AP`); without the Wi-Fi library, in the UI
preview and the tests, they show everything. Twister builds both variants (`implab.nexus`, `implab.nexus.web`) and
tests both screens and Wi-Fi (`implab.ui.screens.basic`, `implab.lib.wifi.no_ap`). The memory budget
(`implab.nexus.budget`) counts the full Imp Nexus, with `web.conf`.

**Imp Nexus without a screen** is a trimmed version of the same application, with the same version number: the
add-ons `web.conf` and `headless.conf` and the devicetree `headless.overlay`. `headless.conf` turns off the display,
touch, LVGL and the screens (`CONFIG_IMPLAB_UI`); `main.c` then starts the card without pausing the screen (the card
is alone on its bus). Everything else is the same as in Imp Nexus with the page, but the page is always on
(`CONFIG_IMPLAB_WEB_ALWAYS_ON`): without a screen there is no switch, and the page is the only way to the settings.
The setup mode leads to it (`CONFIG_IMPLAB_SETUP`, [`lib/setup`](../lib/setup/)): BOOT held for 5 s opens an open
network and the settings without a login ([first setup](devices.en.md#first-setup)); this module also drives the
LED. The LVGL lines of `prj.conf` have no
effect there: Kconfig warns that they were assigned but got `n`, which is expected and does not stop the build.

```
west build -p always -b xiao_esp32c6/esp32c6/hpcore ImpLab/app/nexus -d build/xiao -- \
  "-DEXTRA_CONF_FILE=web.conf;headless.conf" -DEXTRA_DTC_OVERLAY_FILE=headless.overlay
```

**A new add-on or build variant** always gets: a `.conf` file in the application, an entry in the list of the **Build**
task (with `EXTRA_CONF_FILE` and `EXTRA_DTC_OVERLAY_FILE` named; without one only a build that is never flashed, like
`budget.conf`), a Twister
scenario, a row in the tables above, a description in the docs (what it turns on, how much RAM and flash it costs,
what is missing from the screens without it, how to build it) and an entry `[[variants.app]]` in
[`familiar.toml`](../familiar.toml) with the same folder, `EXTRA_CONF_FILE` (`conf`), `EXTRA_DTC_OVERLAY_FILE`
(`overlay`) and description as the Build entry
(`scripts/check-variants.py` compares the two lists).

### Imp Lab options to change

Modules are turned on in the files of the table above. Here are the values that can be changed in an own `.conf` or
in `boards/<board>.conf` (each option with the prefix `CONFIG_`).

| Option | Default (range) | What it does | Notes |
|---|---|---|---|
| **Node** | | | |
| `IMPLAB_NODE_SEND_S` | 10 s (2–3600) | interval of the readings | Imp Nexus can change it by a command, the node keeps the new value in flash |
| `IMPLAB_NODE_RX_WINDOW_MS` | 1000 (100–10000) | receive window for commands after each message | |
| `IMPLAB_NODE_LINK_REPORT_S` | 3600 (10–86400) | interval of the link report `S0301` | 60 in `link.conf` |
| `IMPLAB_NODE_TEMP_MAX_C` | 75 (0–150) | safe chip temperature of the node | 0 = not watched |
| `IMPLAB_NODE_TYPE`, `IMPLAB_NODE_DESCRIPTION` | none, `""` | type code and description, sent when joining | in the node's `prj.conf`; a wrong code stops the build |
| **Nodes on Imp Nexus** | | | |
| `IMPLAB_NODES_MAX` | 8 (1–64) | most known nodes | |
| `IMPLAB_NODES_ACTIVE_S` | 60 (5–86400) | after this many seconds without data a node is silent | while the node's interval is not known |
| `IMPLAB_NODES_BLE_COMMAND_MS` | 1000 (100–10000) | how long a command to a node is on the air | |
| **SD card** | | | |
| `IMPLAB_STORAGE_SYNC_INTERVAL_S` | 5 (1–3600) | how often data in RAM goes to the card | |
| `IMPLAB_STORAGE_QUEUE_VALUES` | 64 (8–4096) | values in RAM waiting to be written | |
| `IMPLAB_STORAGE_SUMMARY_CELLS` | 40 (4–512) | quantities counted at the same time in the 15 min summaries (`.SUM`) | |
| `IMPLAB_STORAGE_SUMMARY_WRITE_S` | 300 (10–900) | how often the summary being counted is written | |
| `IMPLAB_STORAGE_POLL_S` | 5 (1–3600) | how often card removal and insertion are checked | |
| `IMPLAB_STORAGE_LOG_FILES` | 4 (2–100) | log files on the card | `LOG0.LOG` is the newest |
| `IMPLAB_STORAGE_LOG_FILE_KB` | 1024 (1–65536) | size of one log file in KB | |
| `IMPLAB_STORAGE_LIMIT_MB` | 0 | data limit on the card in MB | 0 = the whole card except the reserve |
| `IMPLAB_STORAGE_RESERVE_MB` | 64 | space kept free on the card in MB | |
| **Events, logs, security log** | | | |
| `IMPLAB_EVENTS_QUEUE` | 16 (4–256) | latest events in RAM | |
| `IMPLAB_LOG_BUFFER` | 2048 B (512–65536) | latest log text in RAM, also the text written to the card | 12288 in `stacks.conf` |
| `IMPLAB_LOG_LEVEL` | 3 (1–4) | highest log level kept | 1 error, 2 warning, 3 info, 4 debug |
| `IMPLAB_SECLOG_ENTRIES` | 128 (8–1024) | entries of the security log in flash | 64 on the XIAO ESP32-C6 |
| `IMPLAB_SYSMON_INTERVAL_S` | 600 (1–86400) | interval of Imp Nexus's `sys` readings | |
| **Clock, Wi-Fi** | | | |
| `IMPLAB_CLOCK_UTC_OFFSET` | 0 min (−720–840) | default time zone | |
| `IMPLAB_CLOCK_DST` | 0 (0–2) | default daylight saving time | 0 none, 1 EU, 2 US |
| `IMPLAB_WIFI_SNTP_SERVER` | `pool.ntp.org` | time server | |
| `IMPLAB_WIFI_SNTP_INTERVAL_H` | 6 (1–168) | hours between time updates | |
| `IMPLAB_WIFI_RETRY_MAX_S` | 300 | longest wait between connection attempts | |
| `IMPLAB_WIFI_AP_CHANNEL` | 6 (1–13) | channel of the own network | with `web.conf` |
| **Local page** | | | with `web.conf` |
| `IMPLAB_WEB_PORT` | 443 | port of the page | |
| `IMPLAB_WEB_SESSION_IDLE_S` | 600 (1–86400) | the session ends after this many seconds without requests | |
| `IMPLAB_WEB_SEND_TIMEOUT_S` | 15 (1–300) | closes a connection without sending progress | |
| **PIN** | | | |
| `IMPLAB_PIN_ITERATIONS` | 4000 | PBKDF2 iterations for a new PIN | |
| **Thread stacks** | | | |
| `IMPLAB_*_THREAD_STACK` | 3072 or 4096 | stacks of the Imp Lab threads | from measurement in `boards/<board>.conf` |

Not in the table: the chart colours `IMPLAB_UI_CHART_COLOR_*` ([`ui/Kconfig`](../ui/Kconfig)) and the options for
tests (`IMPLAB_BOOT_DELAY_MS`, `IMPLAB_STORAGE_TIMING`, `IMPLAB_STORAGE_BUS_LOCK_ALL`).

## Portability across boards

The code must build and run on different boards supported by Zephyr.

Rules:

1. **Board features are described by devicetree and Kconfig, not by the board name in the code.** The application
   uses Imp Lab aliases and Zephyr `chosen` nodes, e.g.:

   ```dts
   / {
       chosen {
           zephyr,display = &st7796;            /* Imp Nexus's screen, required */
       };
       aliases {
           implab-status-led = &yellow_led;     /* Imp Nexus's status LED, optional */
           implab-rejoin-button = &boot_button; /* the node's rejoin button, optional */
           implab-node-sensor = &aht10;         /* the sensor of node IL-TH1, required */
       };
   };
   ```

   Optional features are disabled at build time (`DT_HAS_ALIAS(...)`, `IS_ENABLED(CONFIG_...)`);
   a missing required part makes the build fail.
2. **No vendor headers in the application code**, only the Zephyr API.
3. **No protocols available from only one vendor** (e.g. ESP-NOW).
4. **`hw_id` from `hwinfo_get_device_id()`.** If the board doesn't provide it, the log shows `unknown` and the
   network name is just `implab`.
5. **Imp Nexus requires a hardware entropy source** (keys, `nonce`, UUID).

Adding a board step by step: [below](#adding-a-board).

### Lessons from hardware tests

Stage 1 (XIAO ESP32-C6 + display module, [hardware](hardware.en.md#display-module)):

- **Touch:** the `focaltech,ft5336` driver already swaps the panel axes (Y register → x). Zephyr inverts the raw axes
  before swapping them (`drivers/input/input_touch.c`). For a landscape screen with this module: no `swapped-x-y`,
  `inverted-y`, `screen-width`/`screen-height` = 480/320.
- **The touch interrupt line needs a pull-up** (`GPIO_PULL_UP`). Without it, noise caused a storm of false interrupts:
  drawing took minutes and touch events were lost.
- **LVGL starts after the SD card check** (`CONFIG_LV_Z_AUTO_INIT=n`, `lvgl_init()` in the application). Since
  stage 4 drawing is paused only while the card is started (below).
- **SPI DMA is disabled.** Enabling it (`dma-enabled`, `dmas`) gave a white screen and a hung bus; it also needs
  `CONFIG_HEAP_MEM_POOL_SIZE` for temporary buffers. Without DMA the screen draws in < 1 s.
- **Stack sizes from measurement:** LVGL thread 8 KB (was 4 KB, 93% used), log thread 2 KB (was 768 B, 98% used).
- **Fonts cut down to the needed glyphs** ([`ui/fonts/`](../ui/fonts/README.md)): reading values in a 36 px font
  with only digits and units take 4.4 KB of flash; the full built-in 48 px LVGL font takes about 129 KB.
- **On ESP32 the image file grows in 64 KB steps** (segments are aligned to flash pages): a small change can make
  `zephyr.bin` 64 KB larger. The real cost is measured by symbol sizes or in the budget build.
- **Memory budget (stage 2):** the largest RAM savings are the LVGL pool and buffer (−31 KB) and Wi-Fi library code in
  flash instead of RAM (`CONFIG_ESP32_WIFI_EXTRA_IRAM_OPT=n`, `CONFIG_ESP32_WIFI_SLP_IRAM_OPT=n`). Shrinking the TLS heap
  (60 → 40 KB, −19 KB) needs a run-time measurement: a server may send TLS records of up to 16 KB.

Stage 3 (user interface):

- **One screen in memory at a time.** When the screen changes, the old screen is deleted first and only then the new
  one is built; building the new one before deleting the old one briefly needed memory for two full screens. Pool use
  therefore depends on the largest screen, not on the number of screens.
- **A screen change after a click is deferred** (`lv_async_call`). Changing the screen directly in the click handler
  deleted the clicked button while LVGL was still using it (crash).
- **A 16 KB LVGL pool is enough:** the largest screen (Date & time) takes about 10 KB, with a peak of about 12 KB while
  drawing. Rollers (`lv_roller`) were rejected: a screen with five rollers took 14.4 KB and reached 15.9 KB while
  drawing (rounded-corner masks). The number keypad (`lv_buttonmatrix`) is a single object with its keys in a constant
  table in flash.
- **When the LVGL pool runs out, the program crashes** (some allocations are not checked). So the `tests/ui/screens`
  test checks every screen and the peak use against a 90% pool limit, and clicks the buttons like a user.
- **The screen refreshes every 250 ms**, so the seconds of the clock change on time; labels are changed only when their
  text changes, so an unchanged screen is not redrawn.

Stage 4 (SD card):

- **Before the CMD0 command the card is in SD mode and ignores CS.** It takes the display traffic on the shared bus for
  its own commands, so starting the card while the screen was drawing failed (stage 1). In SPI mode the card listens
  only while CS is low. So the bus lock (pausing the drawing) covers only the card start, and writes and reads run
  alongside the screen (`CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL` brings back the lock for every operation).
- **The card has one thread of its own** (`implab_card`), its only user. The rest of the code hands measurements to a
  RAM queue. Before, checking the card in the screen thread froze it for up to over ten seconds (the driver retries
  with long timeouts).
- **Own card presence probe** (CMD0 + CMD8 through the `sdhc` API, about 20 ms). Without it the SD stack assumed an old
  card when there was none and waited about 2.2 s at every check.
- **Touches were lost** because the input thread had the lowest priority. `CONFIG_INPUT_MODE_SYNCHRONOUS` and an LVGL
  event queue of 32 (`CONFIG_LV_Z_POINTER_INPUT_MSGQ_COUNT`) fixed it.
- **A key looked held down** while drawing was paused. So the keypad has `LV_BUTTONMATRIX_CTRL_NO_REPEAT`, and a test
  checks that holding a key gives one digit.
- **The own log backend needs a log mode other than minimal** (`!LOG_MODE_MINIMAL`). The tests use
  `CONFIG_LOG_MODE_DEFERRED` and `log_flush()`.

Stage 7 (settings, Wi-Fi, time, TLS):

- **Settings in ZMS.** Erasing the flash under a mounted ZMS breaks its state. The tests erase the flash only once,
  before the settings are first loaded.
- **PBKDF2 on the ESP32-C6:** 10000 iterations took 1.8 s, and the screen waits meanwhile. 4000 iterations chosen
  (0.74 s, `CONFIG_IMPLAB_PIN_ITERATIONS`). The iteration count is stored with the hash.
- **Log timestamps are 64-bit** (`LOG_TIMESTAMP_64BIT`). A 32-bit counter at 16 MHz wraps every 268 s, so the date in
  log lines was wrong after 4.5 min.
- **LVGL pool 20 KB.** *Settings* has 7 rows and scrolls, and the peak reached about 16 KB. With a 16 KB pool the
  memory ran out.
- **Own keyboard layouts.** LVGL's default keyboard repeats held letters, and an unknown key types its name as text.
- **ESP32 Wi-Fi:**
  - the driver starts Wi-Fi at boot and has no function to stop it,
  - it runs DHCP itself (`WIFI_STA_AUTO_DHCPV4`) and reports the connection only after it has the address; the first
    version of `lib/wifi` waited for an address after that report and never got one,
  - the fake driver in the tests (`tests/lib/wifi`) reports events in the same order as the ESP32 one.
- **SNTP:** the first DNS query right after connecting sometimes gets no answer (`-101`). Hence the retry after 30 s.
- **mbedTLS 4:**
  - the Cloudflare chain contains an RSA-signed certificate, and the RSA signature names are known only with RSA key
    pairs enabled (`PSA_WANT_KEY_TYPE_RSA_KEY_PAIR_IMPORT`); without it the error is `-0x2100`
    (`MBEDTLS_ERR_X509_UNKNOWN_OID`),
  - BLE suggests the p256-m driver, and mbedTLS does not allow TLS with only some curves on a driver; so the driver is
    off (`CONFIG_MBEDTLS_PSA_P256M_DRIVER_ENABLED=n`),
  - with TLS 1.2 and 1.3 enabled the server chose 1.3.
- **TLS measurement:** test build [`tls_probe.conf`](../app/nexus/tls_probe.conf) (Twister scenario
  `implab.nexus.tls_probe`, build only): mbedTLS heap at most 35.7 KB, handshake 2.6 s. Budget (`budget.conf`): heap
  44 KB, incoming buffer 16 KB, outgoing 4 KB.

Node stage (BLE, first node):

- **XIAO ESP32-C6 antenna switch:** Zephyr sets it (GPIO3, GPIO14) only with `CONFIG_XIAO_ESP32C6_EXT_ANTENNA`. With
  the built-in antenna the switch was left unset: RSSI −91 dBm right next to Imp Nexus and 12% lost messages.
  `lib/rf_switch` sets it at start; after the fix −62…−70 dBm and no losses. It also affects Imp Nexus's Wi-Fi.
- **The key is worked out in the `main` thread,** not in the Bluetooth receive thread: that one has a small stack.
- **Smaller BLE buffers** (events 8, ACL TX 3, L2CAP TX 3, one connection in the controller): Imp Nexus RAM
  77.4% → 76.2%.
- **Kernel heap from measurement.** The ESP32 drivers reserve 105.7 KB in it (BLE 50000 B, Wi-Fi 51200 B, board
  4096 B), and the `sys` readings `kheap_peak` and `kheap_free` showed at most 61–66 KB used (15 h of work, joining
  a node, reconnecting Wi-Fi). `CONFIG_HEAP_MEM_POOL_IGNORE_MIN` + `CONFIG_HEAP_MEM_POOL_SIZE` = 80 KB (the peak
  + about 20%): Imp Nexus RAM −23.6 KB, budget 88.2% → 83.6%. After changes to Wi-Fi, Bluetooth or TLS, check
  `kheap_free`.
  - **This measurement was in the Wi-Fi client mode only.** In the board test of 2026-12-02 (own network, a PC and a
    phone at once, the page) the heap ran out: `kheap_peak` 76.8 KB of 80 KB, and `esp32c6_wifi_adapter: memory
    allocation failed` in the log. The devices joined the network but got no address, and the page did not answer.
    In the client mode the page worked, as the router then handles DHCP, broadcasts and frames for sleeping devices.
  - **Cause:** the Wi-Fi driver takes its buffers from this heap (`k_malloc`, up to about 1.6 KB each). By default it
    may have 32 dynamic RX and 32 TX buffers, about 100 KB at worst, more than the whole heap.
  - **Upper bound:** `CONFIG_ESP32_WIFI_DYNAMIC_RX_BUFFER_NUM=16` and `CONFIG_ESP32_WIFI_DYNAMIC_TX_BUFFER_NUM=16`, at
    most about 51 KB, with room for Bluetooth. RX must not be fewer than the static RX buffers (10).
  - **Imp Nexus without a screen: 112 KB** (`app/nexus/headless.conf`). There the page is the only way in, usually in
    the own network. Measured 2026-12-08 (one browser, the page read every 2 s, one node): `kheap_peak` 79.3 KB of
    80 KB and `memory allocation failed` again; the libc heap had room (`heap_free` 130.8 KB of 149 KB, `heap_peak`
    23.3 KB), as there is no LVGL. The extra 32 KB come from it, about 117 KB stay for TLS.
  - **Measured with 112 KB, about 12 h** (2026-12-08/09; the page used at the start and at the end, the rest of the
    time a node sending): `kheap_peak` 70.9 KB of 112 KB, `kheap_free` steady at about 50.5 KB (no leak), `heap_free`
    111.6 KB, `heap_peak` 23.3 KB, no `memory allocation failed`. With 80 KB the demand went above 79.3 KB, so with
    the rule peak + about 20% at least about 95 KB is needed: 112 KB covers it with room and stays.
- **LVGL memory of the tiles:** a style property set on one object takes that object's memory (about 2.5 KB per
  tile). With shared `lv_style_t` it is about 0.84 KB, and pages of 6 tiles bound the memory whatever the number of
  nodes.
- **The DHT20 driver works with the AHT10** (the same measurement command, no CRC). A sensor that did not start stays
  unavailable until a restart, because Zephyr starts a device once.
- **LVGL pool 22 KB.** Home with node tiles of 5 lines (values, LMT, contact time) peaks at about 18.4 KB, 89.7% of
  a 20 KB pool with the test limit at 90%.
- **A pointer to a widget of the previous screen** crashed Imp Nexus: the edit screen wrote to a label that no
  longer existed (a write to freed memory, empty keys, then a crash in the LVGL heap). A screen clears its widget
  pointers at the start of building. The screen test has `CONFIG_LV_USE_ASSERT_OBJ`: a call with a deleted object
  stops the test (without the fix the test crashes).
- **LVGL memory depends mostly on the number of objects and on styles set on each of them.** Editing 8 fields at
  once took 16.1 KB; one quantity at a time, a field as one button with one label and a shared style: 13.3 KB (the PIN
  screen 11.5 KB).
- **LVGL logs** (`CONFIG_LV_USE_LOG`) cost about 110 KB of image: for diagnosis only, not in the normal firmware.
- **Changing the list of quantities without joining again** gave silently wrong values (28.03 °C shown as 280.3).
  Hence the list CRC in the node.

Stage 8 (target screen):

- **The card is read only in the card thread.** A screen asks for a reading (`implab_storage_read_start()`), and the
  thread serves it between its chores every 1 s. The screen checks the result when it refreshes. The request and the
  buffers are static, so leaving the screen during a reading breaks nothing. On the board, reading the history, the
  logs and the charts is fast.
- **Files are read from the end**, in chunks of 512 B (`implab_storage_lines_back()`). Pages go from the newest, and
  the last, unfinished line is skipped. Zephyr's newlib has no `memrchr()`.
- **`.SUM` summaries instead of the whole day's file.** A 24 h chart from the data alone would read the whole day (up to
  about 2 MB with a node sending every 10 s). Counting the summaries takes about 2.9 KB of RAM
  (`CONFIG_IMPLAB_STORAGE_SUMMARY_CELLS` = 40).
- **`lv_chart`:**
  - the series use static arrays (`lv_chart_set_series_ext_y_array()`), so the points take nothing from the LVGL pool;
  - LVGL draws the series from the last one added;
  - it does not fill the area between series, so the minimum and maximum are lines;
  - the chart screen takes 12.8 KB of the pool;
  - Imp Nexus's RAM grew by about 1.5 percentage points (arrays 6.7 KB and the chart code), to 87.4%.
- **A short tap is `LV_EVENT_SHORT_CLICKED`**, not `LV_EVENT_CLICKED`: `CLICKED` also comes after holding
  (`LV_EVENT_LONG_PRESSED`).
- **The largest screen:** *Settings → Nodes* while moving a node, 18.6 KB of the 22 KB pool (test limit 90%). The tiles
  and buttons share styles; with styles on each object five rows took about 1 KB more.
- **The periodic refresh does not run in the screen tests**, so a click handler refreshes the screen at once. On the
  board the result then also shows at once, not a second later.

Imp Nexus optimisation (step O, before stage 7):

- **Thread stacks from measurement.** The test build `app/nexus/stacks.conf` (scenario `implab.nexus.stacks`) writes
  the stack use of every thread to the log, also on the card, every 10 min (`thread_analyzer`). The measurement ran
  for 24 h and 3 h, plus a check run with joining a node and the PIN. It covered all screens, charts, removing the
  card, Wi-Fi off/on and commands to the nodes.
  - The size in `boards/<board>.conf` is the most used + 25%, rounded up to 256 B. The Espressif driver threads
    (closed code) keep a larger margin.
  - Imp Nexus RAM 87.7% → 85.1% (about 13 KB).
  - After changes that may need more stack, measure again.
- **The card thread reached the end of its stack** (3072/3072 B).
  - The write path (queue → `implab_storage_append()` → `.SUM` → FAT → SD → SPI) had large local buffers, among
    them 8 records in `write_queue()` (1.2 KB).
  - The buffers moved to static memory: 1764 B used.
  - The compiler shows the frame of each function: `-DEXTRA_CFLAGS=-fstack-usage` gives `.su` files.
- **The Wi-Fi task stack** is taken by the ESP32 driver from the kernel heap, in the size the library asks for
  (3584 B). `CONFIG_ESP32_WIFI_TASK_STACK_SIZE` does not make it smaller.
- **One work buffer in `lib/storage`** (1025 B) instead of four: the tail of a file, reading back, the log to the card,
  the card presence check. All run in one thread and none calls another: −1.8 KB.
- **Shared memory for the screens that read the card** (chart, logs, node history) and one reading request: −3.4 KB.
  - Changing the screen stops the reading at its next line (`implab_storage_read_cancel()`).
  - The screen does not wait for the reading to end: the card thread takes the LVGL lock when a card is inserted,
    so waiting while holding it could deadlock.
  - The new screen writes into the memory only once the reading before has ended.
- **Unused LVGL widgets and drawing formats** (on by default) are turned off in `prj.conf`: image 1468 → 1373 KB.
  - The screen tests use the same file, so a screen that needs a turned-off widget does not build.
  - ARGB8888 stays (about 10 KB): LVGL draws the layers of objects with clipping and opacity in it.
- **Budget after the optimisation: static RAM 84.0%, image 82% of the slot.**

Local page (step W1):

- **Zephyr's network logs are off by default** (level 0). `CONFIG_NET_LOG` turns them on only for all network
  modules at once.
  - So the server's error could not be seen. Only a one-off build with network logs showed the cause.
  - `http_server_start()` only wakes the server thread. A failed `listen()` shows only in that thread's log, so the
    screen may show the address while nothing listens.
- **`CONFIG_NET_MAX_CONN=4` from stage 2 was too few.** Every incoming TCP connection takes a place at its first
  packet, and the browser was refused. Now 8 (44 B each).
- **Network buffers:** 12 × 128 B each way did not hold the TLS handshake:
  - the certificate stays in the buffers until acknowledged;
  - a `ClientHello` is about 1.8 KB;
  - the browser opens two connections at once.

  Now 32 buffers and 10 packets each way (+6.8 KB).
- **The TLS handshake runs in `accept()`** and blocks the server thread, at most until
  `CONFIG_NET_SOCKETS_TLS_CONNECT_TIMEOUT`.
- **Sending without a timeout blocked the page** (2026-12-02, Zephyr 4.5.0). The server has one thread, and
  `http_server_sendall()` waits for the client without end. TCP probes a zero window without a limit of tries
  (`tcp_send_zwp()`), so a client that stopped reading kept the page to itself until a restart. Reproduced on the PC
  (`test_stalled_client`) before the fix was made:
  - `SO_SNDTIMEO` on a TLS socket sets the TLS layer's timeout (no Kconfig option) and means "no progress", not the
    time of the whole download;
  - the connections the server accepts inherit the TLS options of the listening socket (`tls_clone()`), so the
    service's `socket_create` hook sets the timeout once (`lib/web/web.c`, `CONFIG_IMPLAB_WEB_SEND_TIMEOUT_S` = 15 s);
  - after a connection with a zero window is closed, TCP ends it after 9 retries (about 15 s) and gives the buffers
    back.
- **The certificate with mbedTLS 4:**
  - the key is made with PSA, then `mbedtls_pk_copy_from_psa()` and written with `x509write`;
  - in the Zephyr configuration the X.509 writing core is turned on only together with
    `CONFIG_MBEDTLS_X509_CSR_WRITE_C`.
- **The loopback test on `native_sim`** (`tests/lib/web`, scenario `server`) makes a real TLS connection. It did not
  find the network limits, though: it has no DHCP, no DNS and no real browser.
- **Measurement** (`app/nexus/web_probe.conf`, three browsers):
  - mbedTLS heap: at most 23.1 KB, nearly all the buffers of one session (16 KB in, 4 KB out);
  - stacks: server 2808 B → 3584 B, `rx_q` 1128 B → 1536 B, `tcp_work` 724 B → 1024 B;
  - kernel heap: peak 68.2 KB of 80 KB.
- **The budget guard skipped RAM** when the linker gave the size in KB (it happens for a multiple of 1024). Fixed: no
  RAM line now fails.
- **Budget: static RAM 88.2%, image 83% of the slot.**

Local page (step W2):

- **Zephyr's HTTP server drops header values longer than `CONFIG_HTTP_SERVER_MAX_HEADER_LEN`** (32 B by default), so
  the session cookie (71 characters) did not arrive. Now 128 B, and a `BUILD_ASSERT` checks it at build time.
- **A closed TCP connection keeps its place for a moment:** the page's next requests need room in
  `CONFIG_NET_MAX_CONN`. Now 10, with mDNS.
- **Work on the card from another thread:** `implab_storage_job()` runs a function in the card thread and waits for
  it. Never from the LVGL thread: the card thread takes the LVGL lock while it starts a card.
- **A download keeps its file open:** a 1 KB part is only a read, with no path lookup and no walk through the FAT
  cluster chain. Clearly faster on the board.
- **A Kconfig dependency loop:** `IMPLAB_WEB` must not depend on `IMPLAB_EVENTS` (events → log mode → sockets → HTTP
  server).
- **The ESP32 image grows in steps of 64 KB** (flash is mapped in pages). Code growth is judged by the sections
  (`.text`, `.flash.rodata`), not by the `.bin` file: W2 added about 12 KB, the file grew by 72 KB.
- **Budget: static RAM 88.6%, image 87% of the slot.**

Local page (step W3, own network):

- **The ESP32 driver in Zephyr switches one interface** between client and access point, never both at once. Its
  limit of 5 devices is fixed, and joining a network sets the client mode again.
- **WPA3 in the driver needs `CONFIG_ESP32_WIFI_ENABLE_WPA3_SAE`**, which brings in the driver's mbedTLS crypto.
  Without it a WPA2/WPA3 access point ends with `-EINVAL`. The own network uses WPA2.
  - The client too: joining a WPA3-only (SAE) network ends with `-EINVAL` ("WPA3 not supported for STA mode"), and
    a mixed WPA2/WPA3 network is joined as WPA2. `CONFIG_IMPLAB_WIFI_WPA3_ONLY` (by default together with the
    driver's option) tells `lib/wifi` whether WPA3-only networks can be chosen; for other drivers it is set in the
    board configuration.
- **The DHCP headers** (`dhcpv4.h`, `dhcpv4_server.h`) use `struct net_if` without including `net_if.h`, so it has to
  be included before them.
- **`CONFIG_ZVFS_POLL_MAX`** (3 by default): one thread serves the sockets of the DNS client, mDNS and the DHCP server,
  plus its own wake-up, so 4 entries are needed. With fewer the thread does not start: the DHCP server returns `-EIO`,
  and mDNS stops working, which cannot be seen without the network logs.
- **The Wi-Fi work went to the system work queue** (1280 B) instead of `implab_net`, and starting the own network
  overflowed its stack. Now all the Wi-Fi work goes through `implab_net`.
- **The thread analyzer at 100% does not tell how much is needed.** The first measurement showed three full stacks.
  The second, with larger stacks, gave: `sysworkq` 1636 B, Wi-Fi driver events 1188 B, `net_socket_service` 2512 B.
  The default 2400 with the DHCP server was too small. In `web.conf` the stacks are now 2048, 1536 and 3328 B.
- **Network pools from measurement** (`CONFIG_NET_BUF_POOL_USAGE`, `CONFIG_MEM_SLAB_TRACE_MAX_UTILIZATION` in
  `web_probe.conf`): at most packets RX 4 and TX 2, buffers RX 14 and TX 24. Now packets 6/6, buffers 18/32 (−2.7 KB).
- **The page as an add-on:** static RAM 72.8% without it, 87.6% with it (about 74 KB). Since 2026-12-02 without its
  own mbedTLS heap (44 KB, moved to the libc heap): about 30 KB static ([heaps](#tests-and-analysis)).
  **Budget: static RAM 89.6% → 80.8%, libc heap 95 KB (threshold 72 KB), image 89% of the slot.**

## Tests and analysis

The claim "works on many boards" easily stops being true: someone adds code for one board and nobody notices until
someone else tries to build the firmware for theirs. That's why every change is run through **Twister**, the Zephyr
tool that builds applications and tests for a list of boards and, where possible, runs the tests right away.

**Building, testing and analysis are done locally** (VS Code tasks). There is no automatic CI (e.g.
GitHub Actions); the tasks are plain scripts and commands, so they also run outside VS Code.

| Target | What it checks | Build | Test run |
|---|---|---|---|
| `native_sim` | the device logic (modules from `lib/`) | ✓ | ✓: the firmware runs as a normal Linux program, no board needed |
| `native_sim/native/64` | that Imp Nexus application with its screen builds on the PC (UI preview in an SDL window, task **UI on PC**) | ✓ | manually, in the window |
| XIAO ESP32-C6 | that the applications and tests build for the target board and fit in memory | ✓ | on the board, periodically (below) |

Twister treats compiler warnings as errors.

**Memory budget on every test run.** The scenario `implab.nexus.budget` (`app/nexus/budget.conf`) builds
Imp Nexus with the full feature set — display, SD card, Wi-Fi, TLS, BLE, mDNS — build only; a probe
(`CONFIG_IMPLAB_BUDGET_PROBE`) keeps the network and BLE functions in the image that the linker would otherwise
remove. After Twister, [`scripts/check-budget.sh`](../scripts/check-budget.sh) checks that static RAM stays at or
below **90%**, that the rest of RAM (the libc heap for mbedTLS) has at least **72 KB**, and that the image fits in the
**update slot**; failing any of them fails the **Test** task. 72 KB is TLS of the page and the server at once
(about 59 KB) + 20%. Growing
memory use shows up immediately instead of on the board.

**Codes in the docs on every test run.** At the end of the **Test** task
[`scripts/check-codes.py`](../scripts/check-codes.py) compares the tables of [codes](codes.en.md) (PL and EN) with
[`errors.h`](../include/implab/errors.h): every code with the same text, the texts of kinds and areas, a weight that
fits the letter and is the same in both languages. A difference fails the task, so the specification does not drift
away from the firmware.

**Heaps while working on the board.** Static RAM is not all: the rest of RAM is the libc heap
(`CONFIG_COMMON_LIBC_MALLOC_ARENA_SIZE=-1`). Every 10 min the `sys` readings show how much of each heap was really
used since start: `heap_peak` (libc), `kheap_peak` (kernel: the Wi-Fi and Bluetooth drivers), `lvgl_peak` (the LVGL
pool). The `web_probe.conf` build (in the **Build** list:
*Imp Nexus + web.conf, measurement*) shows the peak of the libc heap, and every 30 s also what is free now: the
network packets and buffers and the kernel heap.
- **The libc heap is for mbedTLS only** (TLS and the PSA crypto): the page's key and certificate, the own network's
  password, the node keys. Measurement of 2026-12-02 (`Imp Nexus + web.conf`, about 2 h): nothing else used `malloc`
  (`heap_peak` 0). So mbedTLS no longer has its own 44 KB heap (`CONFIG_MBEDTLS_ENABLE_HEAP=n` in `web.conf`), and the PSA keys have no
  static buffers (`CONFIG_MBEDTLS_PSA_STATIC_KEY_SLOTS=n`: Zephyr turns them on by default without the mbedTLS heap,
  16 buffers the size of the largest key, RSA, 38.4 KB). The add-on's static RAM dropped by those 44 KB, and TLS is still isolated from the rest, as nothing else uses this heap.
- **New features do not use `malloc`:** they get static memory or their own pool (`k_heap`, `k_mem_slab`) sized from
  measurement. An exception, e.g. an external library that needs `malloc`, only as a deliberate decision depending on
  the board (`boards/<board>.conf`), with the guard's threshold in `check-budget.sh` raised by its measured peak.
- **The LVGL pool stays separate:** LVGL crashes after a failed allocation, so a network client cannot take its
  memory.
- The libc heap is "the rest of RAM", so every new static feature makes it smaller; the guard in `check-budget.sh`
  (above) watches it. The real size is in the start log (`libc heap size … kB`).

**No secrets in the logs at every test run.** The scenario `implab.security.secrets`
([`tests/security`](../tests/security/)) goes through everything that has secrets (the PIN, passwords, the network
name, the page's session, node keys) with made-up values, and its own log backend looks for them in every log line,
in the events and in the log for the card (keys also as hex and as a hex dump). The first test checks that the
detector finds a secret written on purpose; a lost log line fails the test too. A new secret in the firmware (e.g.
the server's API key) gets its own case here ([security](security.en.md#security-tests)).

**Thread stacks measured on the board.** The build `app/nexus/stacks.conf` (and `app/nodes/IL-TH1/stacks.conf`), scenarios
`implab.nexus.stacks` and `implab.node.IL-TH1.stacks` (build only), turns on `thread_analyzer`. Every 10 min it goes to the
log, and so to the card, with a larger log buffer. After a few hours of normal use the stack sizes in
`boards/<board>.conf` are set to the most used + 25%.
- They are measured **in every mode of work**, also in the own network with several devices and the page. In the
  board test of 2026-12-02 the thread `net_mgmt` had 1280 of 1280 B used in the own network mode, against 836 B
  measured in the client mode.
- **`net_mgmt` and Bluetooth callbacks only do light work.** They run in Zephyr threads with small stacks. They do
  not write to the flash and do not send audit events, as those go to the security log in the flash at once. Such
  work goes to the module's own thread. For example, a device joining the own network goes from the callback to a
  queue, and the count and the event `wifi_ap_joined` are made in the thread `implab_net` (`lib/wifi`).

**The link report every minute.** The build `app/nodes/IL-TH1/link.conf` (scenario `implab.node.IL-TH1.link`,
build only; in the **Build** list: *node IL-TH1, measurement: link every minute*) sets
`CONFIG_IMPLAB_NODE_LINK_REPORT_S=60`: the node sends its link report (`S0301`) every minute instead of every hour (or
every 240 messages), to check the link at a place ([node events](devices.en.md#imptalk-in-imp-lab)).

**Test strategy:**

| Where | When | How |
|---|---|---|
| `native_sim` | on every change | VS Code task **Test** |
| board (XIAO ESP32-C6) | periodically and **always before a new version** | manually: VS Code task **Test on board** (Twister `--device-testing`) |

Most tests run on `native_sim`; on the board we check what the simulator cannot show (hardware, memory, timing).
Tests that run on the board have it in `platform_allow` in `testcase.yaml`.

Tests on the board are run by [`scripts/test-on-board.sh`](../scripts/test-on-board.sh): it selects the board,
creates a hardware map for Twister (runner `esp32`, flash before opening the port) and enables
`CONFIG_IMPLAB_BOOT_DELAY_MS=3000`. Boards with a built-in USB port (USB Serial/JTAG) reconnect to the computer after
flashing; without the delay the first lines of the test output are lost before Twister opens the port.
Automatic tests on a board (hardware connected to a CI machine) are not planned.

**Manual tests on the board** (before a new version and after changes in the area), what the automatic tests
do not check:
- **Screens that read the flash or the card** (the security log, a node's history, the logs): opened on the board,
  with a full log and a card with data. On a PC the flash and the card are fast; on the board a read can block the
  screen.
- **The own network and the page with every new kind of device:** a phone with mobile data and without, a computer
  with internet from a cable. Check that the page opens, that the device still has internet from its other way, and
  that the number of devices on the screen is right. Devices checked: [devices](devices.en.md#wi-fi).
- **Needing particular devices** (when they are at hand; not checked until then):
  - a router set to **WPA3 only**: the network is greyed out in the scan list with *WPA3 only: not supported* and
    cannot be chosen; a router in the mixed WPA2/WPA3 mode: Imp Nexus joins;
  - other phones with the own network and the page (other Android versions, iOS), [devices](devices.en.md#wi-fi).

### Static analysis

Imp Lab code is checked with the GCC static analyzer (`-fanalyzer`, in Zephyr: `ZEPHYR_SCA_VARIANT=gcc`):
it detects among others NULL dereferences, memory leaks and double frees, use after free. It needs no extra tools.
It is run by [`scripts/analyze.sh`](../scripts/analyze.sh) (VS Code task **Analyze**): it builds all applications and
tests for the XIAO ESP32-C6 with the analyzer and reports **only findings in Imp Lab code** (findings in Zephyr and
modules are only counted). The analysis should pass without findings before every commit.
How to read the result and what to do with a finding: [setting up, "Results of the Test and Analyze tasks"](getting-started.en.md#results-of-the-test-and-analyze-tasks).

The analyzer does not detect everything (e.g. some cases of uninitialised variables): it complements the tests,
it does not replace them.

Example test description in the repo (`tests/lib/value/testcase.yaml`):

```yaml
tests:
  implab.lib.value:
    platform_allow:
      - native_sim
      - xiao_esp32c6/esp32c6/hpcore
    integration_platforms:
      - native_sim
    tags:
      - implab
      - value
```

Example application description (`app/nexus/sample.yaml`), build only, here the memory budget of the full Imp Nexus:

```yaml
tests:
  implab.nexus.budget:
    build_only: true
    extra_args:
      - EXTRA_CONF_FILE="web.conf;budget.conf"
    platform_allow:
      - xiao_esp32c6/esp32c6/hpcore
    integration_platforms:
      - xiao_esp32c6/esp32c6/hpcore
```

The **Test** task runs, in the workspace directory:

```sh
west twister -T ImpLab/tests -T ImpLab/app -p native_sim -p native_sim/native/64 -p xiao_esp32c6/esp32c6/hpcore -O build/twister
```

The **Test**, **Analyze** and **Test on board** tasks run at low priority with a limited number of builds at
once; to fit it to your PC, see [setting up, step 10](getting-started.en.md#10-vs-code).

### Test coverage

The task **Coverage** ([`scripts/coverage.sh`](../scripts/coverage.sh)) runs the tests in `tests/` on
`native_sim` with coverage (Twister `--coverage`, `gcov` of the system GCC) and makes a report of Imp Lab code only:
`lib/`, `ui/`, `app/`, not the tests and not Zephyr. Report: `build/coverage/report/index.html`, a summary in the
terminal. It is not part of **Test**, as the instrumented build and the tests take longer; now and then and before a
release is enough.

- **How to read it:** for every file the share of lines and branches run; in a file's details the lines without a
  test are red, and the branches a test took only one way are yellow. The untested error paths say the most (a card
  that cannot be written, a full queue, a refused message): that is where bugs usually are.
- **Limits:**
  - coverage is not correctness: a line run by a test does not mean the test checked its result;
  - code that runs only on the board (drivers, the real Bluetooth and Wi-Fi, the ESP32) is replaced by fake drivers
    on the PC, so the report does not cover it; bugs like a full stack or no memory on the board only show in the
    tests on the board ([manual tests](#tests-and-analysis)).
- **No percentage threshold and no tests for the percentage.** The report is for finding untested paths, not for
  a number. A test must check the behaviour honestly (the result, not only that a line ran). What cannot be checked
  simply and automatically on the PC goes to the [manual tests](#tests-and-analysis) on the board, not to an
  artificial test: tests written for the percentage soon hide the real problems.
- **State of 2026-12-02** (a reference: a drop in later runs means new code came without tests): lines 86.7% (6412
  of 7397), functions 93.6% (610 of 652), branches 67.6% (3325 of 4918). Lowest are the screens that depend on the
  hardware: `ui/screens/node_join.c` 34.5% (joining over Bluetooth), `node_history.c` 45.5% (periods from the card),
  `wifi_scan.c` 50% (the Wi-Fi scan); all other files above 60%. Joining and the history are checked by hand on the
  board; cases for the UI test are added at the next change of those screens, if they can be reproduced honestly
  on the PC.

## Zephyr version and building

- Dependencies are fetched automatically by `west` from the `west.yml` manifest. The Imp Lab repo is the
  manifest repository; `west update` fetches Zephyr and the modules.
- The manifest points to an **exact Zephyr version** (tag or commit) and fetches **only selected modules**
  (an allowlist, e.g. `hal_espressif`, `lvgl`, `mbedtls`, `fatfs`): faster download and reproducible builds. The list
  also has modules the firmware does not use (`mcuboot`, `zcbor`, `littlefs`).
- The Imp Lab repo and Zephyr sit side by side in one workspace directory (`ImpLab/`, `zephyr/`, `modules/`, …);
  the workspace is created with `west init -l ImpLab`.
- Zephyr version: v4.5.0, the latest release, because the current LTS (3.7) does not support the XIAO ESP32-C6.
- The repo contains a full step-by-step guide: [`getting-started.en.md`](getting-started.en.md).

### Firmware version number

- The application version is in its `VERSION` file (e.g. `app/nexus/VERSION`), in the format `X.Y.Z-dev`
  for development versions, e.g. `0.0.1-dev`.
- Every build also has a **git identifier**: `git describe --always --dirty --abbrev=12 --match '<prefix>/v*'`
  computed only from the release tags of its own part (prefix `nexus` or the node type code,
  [release tags](architecture.en.md#firmware-and-protocol-versions-releases)), with `<prefix>/` cut off: `v0.1.0` on
  the release commit, `v0.1.0-3-g0123456789ab` three commits after it, only the abbreviated commit
  (`0123456789ab`) when the part has no tag yet, and a `-dirty` suffix when the build contains uncommitted changes.
  The firmware shows it in the start-up
  log, e.g. `0.0.1-dev (build 0123456789ab)`, so it is clear exactly which code is on the board. Imp Nexus also shows
  its own on the screen, and a node sends its own in the node information (field `build`, up to 40 characters,
  [ImpTalk](imptalk.en.md#6-messages)), so Imp Nexus shows it in *Node info*, e.g. `0.0.1 (0123456789ab)`. The
  identifier is computed on every build ([`scripts/build_id.cmake`](../scripts/build_id.cmake)), so it is always up
  to date.

## Firmware updates

- In 0.1.0 firmware is flashed **over USB only** (the **Flash** task). Images are not signed: without secure boot
  signing does not protect against someone with a USB cable.
- The flash layout has a bootloader partition (0x0), two image slots and the settings partition (0x3B0000), and the
  image budget (`check-budget.sh`) is counted for one slot, so that adding a bootloader moves neither the settings
  nor the security log.

## Adding a board

> Portability rules: [firmware.en.md](firmware.en.md#portability-across-boards).

Imp Lab code does not depend on the board: board features are described by devicetree and Kconfig. What does depend
on the board is the configuration, the list of boards in the tests and the helper tools (scripts, VS Code tasks),
which support only Espressif boards.

In the examples `<board>` is the full Zephyr target name, e.g. `xiao_esp32c6/esp32c6/hpcore`, and `<board_>` the same
name with `/` replaced by `_`, e.g. `xiao_esp32c6_esp32c6_hpcore` (Zephyr names board files this way).

### Steps

#### 1. Checking the board

- [ ] The board is supported by the Zephyr version in [`west.yml`](../west.yml) (`west boards | grep <name>`).
- [ ] It has a **hardware entropy source**: required for Imp Nexus (keys, UUID) and by the stack canaries.
- [ ] It has the parts required for its role ([Imp Nexus](devices.en.md#required-and-optional-parts), [node](devices.en.md#nodes)).
- [ ] The vendor modules (HAL) are in `name-allowlist` in [`west.yml`](../west.yml); after a change, `west update`.
- [ ] The compiler for the board's architecture is installed (`west sdk install -t <toolchain>`,
      [getting-started](getting-started.en.md#7-toolchain-zephyr-sdk)).

#### 2. Application configuration

In every application that should run on the board (`app/nexus/`, `app/nodes/IL-TH1/`):

- [ ] `boards/<board_>.overlay`: Imp Lab aliases (e.g. `implab-status-led`) and Zephyr `chosen` nodes pointing to the
      board's parts. Without them a feature is disabled (optional ones) or the build fails (required ones).
- [ ] `boards/<board_>.conf`: **hardware stack protection** `CONFIG_HW_STACK_PROTECTION=y` if the board supports it
      (RISC-V PMP, ARM MPU). The stack canaries from `prj.conf` work on every board without changes.
- [ ] Wiring and pin assignment described in [hardware](hardware.en.md) (e.g. [Imp Nexus](hardware.en.md#pin-assignment-on-the-xiao-esp32-c6)).

#### 3. Tests and building

- [ ] The board added to `platform_allow` (and `integration_platforms`) in the application's `sample.yaml`.
- [ ] The board added to `platform_allow` in `testcase.yaml` of the tests that should run on the board.
- [ ] The board added to the **Test** task in [`.vscode/tasks.json`](../.vscode/tasks.json) (`-p <board>`),
      so every change is also built for it.
- [ ] **Test** passes without warnings.
- [ ] **Analyze** for the new board (`ImpLab/scripts/analyze.sh <board>`) if the board enables other code paths than
      the XIAO: no findings in Imp Lab code.
- [ ] The size of the security log (`CONFIG_IMPLAB_SECLOG_ENTRIES`) fits the settings partition: an entry takes
      about 100 B, and the log should take at most about half of the partition (16 entries on native_sim, with 16 KB).

#### 4. Tools for a vendor other than Espressif

The scripts and tasks assume Espressif boards. For a board from another vendor they need to be extended:

- [ ] [`scripts/select-board.sh`](../scripts/select-board.sh) looks for `usb-Espressif_*` ports; add the port name
      pattern of the new board in `/dev/serial/by-id/`.
- [ ] [`scripts/test-on-board.sh`](../scripts/test-on-board.sh): the hardware map has `runner: esp32`; set the board's
      runner (e.g. `nrfutil`, `jlink`, `openocd`) and check whether the start-up delay is needed
      (`CONFIG_IMPLAB_BOOT_DELAY_MS`: needed with a built-in USB port that reconnects after flashing).
- [ ] The **Build**, **Flash**, **Monitor**, **Flash + Monitor** tasks in [`.vscode/tasks.json`](../.vscode/tasks.json)
      have the XIAO board, `--esp-device` and `west espressif monitor` in them; add tasks for the new board
      (flashing: its runner's options; monitor: e.g. the *Serial Monitor* extension).

#### 5. Verification and documentation

- [ ] The application flashed and checked on the board (logs, LED, parts from the overlay).
- [ ] **Test on board** passes.
- [ ] Thread stacks measured on the board (`stacks.conf`) in all modes (Wi-Fi client, the own network with several
  devices and the page) and set in `boards/<board>.conf`.
- [ ] The kernel heap measured in **both** Wi-Fi modes (client, and the own network with several devices), and the
  Wi-Fi driver has an upper bound of buffers that fits in the heap together with Bluetooth (`kheap_peak`, the
  *measurement* build).
- [ ] The board described in [getting-started.en.md](getting-started.en.md) and the
      [Polish version](getting-started.md) (compiler, vendor binary blobs, flashing, port).
- [ ] The board added to the targets table in [firmware.en.md](firmware.en.md#tests-and-analysis) and
      [firmware.md](firmware.md#testy-i-analiza).

## Good practices in the project

**A problem on the board: the cause first, then the decision.** Rules from the board test of 2026-12-02 (the own
network and the page: a full `net_mgmt` stack, a kernel heap without a bound for Wi-Fi, and at the end a phone
sending the traffic over mobile data):

1. **Diagnosis step by step from observations.** The log, the probe (the *measurement* build), one change at a time.
   Seemingly unrelated things are checked too (here: the phone's mobile data). The cause is looked for, not only a
   workaround.
2. **A bug is a bug until a test shows otherwise.** A behaviour may be taken as a property or a new usage scenario
   only when that scenario was tested and described (here: Imp Nexus's closed network as a good practice for a
   fully offline Imp Nexus, [security](security.en.md#good-practices)).
3. **When it cannot be fixed on a given board,** the option is turned off on it: an add-on (`.conf`) or
   `boards/<board>.conf` ([add-ons](#firmware-add-ons)).
4. **The same feature on a stronger board.** If there are similar problems there too, rebuilding that feature is
   considered. A rebuild is never the first step.

**Lessons from this test that apply to the whole project:**
- **Measurement in every mode of work.** Stacks and heaps measured in one mode (Wi-Fi client) say nothing about
  another (the own network with several devices).
- **A cross-cutting change means measuring everything again.** The security log changed the cost of an ordinary
  event in every module (a flash write), also in the Wi-Fi callback. After a change to the events, the logs or
  storage, the stacks are measured again everywhere, not only in the changed module.
- **Every large user of shared memory has an upper bound or its own pool:** the Wi-Fi driver (buffers), TLS (the
  libc heap for mbedTLS only), LVGL (its own pool). Exceptions only deliberate and depending on the board.
