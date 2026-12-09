# Imp Lab — devices

*[Wersja polska](devices.md)*

> Part of the [architecture](architecture.en.md).

## Imp Nexus

Imp Nexus is a device with an SD card, mains powered, with a screen or without one ([variants](#variants)). It
collects data from the [nodes](#nodes) and from its own `sys` sensor (the state of the chip), stores it and shows it.

### Variants

The functions depend on the variant, not on the board. Which variants can be built on which board is in the table
of [boards](hardware.en.md#boards); building: [firmware](firmware.en.md#firmware-add-ons).

| Function | With a screen | Without a screen |
|---|---|---|
| Touch screen | ✓ | — |
| Local page and own Wi-Fi network | add-on `web.conf`; the page turned on on the screen ([local page](#local-page)) | ✓, the page always on |
| Settings on the page: Wi-Fi, PIN, date, time, time zone, name | with `web.conf` | ✓ |
| *Info* and *Logs* on the page ([logs](#logs)) | with `web.conf` | ✓ |
| The nodes on the page: the tiles of *Home* and each node's screen and *Node info*, read only ([local page](#local-page)) | with `web.conf` | ✓ |
| Adding a node on the page (*Add node*, [joining a node](#joining-a-node)) | with `web.conf` (and on the screen) | ✓ |
| Renaming and forgetting a node on the page (*Rename*, *Forget* in the node's view) | with `web.conf` (and on the screen) | ✓ |
| The report interval and ping of a node on the page (*Node settings* in the node's view) | with `web.conf` (and on the screen) | ✓ |
| A node's warnings on the page (*Warnings* in the node's view) | with `web.conf` (and on the screen) | ✓ |
| The order of the nodes on the page (*◀ Earlier*, *Later ▶* in the node's view) | with `web.conf` (and on the screen) | ✓ |
| The *Warnings* list on the page (*⚠ n* in the header) and *⚠ Set time* | with `web.conf` (and on the screen) | ✓ |
| A node's history on the page (*History* in the node's view, [node history](#node-history)) | with `web.conf` (and on the screen) | ✓ |
| A node's charts on the page (*Chart* in the node's view, [charts](#charts)) | with `web.conf` (and on the screen) | ✓ |
| Only on the screen so far: a network chosen from a scan, *New certificate* | on the screen | not yet: only on the screen, which is not there |
| First setup | on the screen | the setup mode: BOOT 5 s ([first setup](#first-setup)) |
| Forgotten PIN | only `west flash --erase` (removes all settings) | the setup mode |
| The page's certificate fingerprint | on the screen and in the log | in the log |
| SD card (required) | the reader on the display module | a separate reader module on SPI |
| Status LED | blinks at work | blinks at work; on while BOOT is pressed; the setup mode's pattern |
| RTC | an optional module, not checked on hardware yet ([RTC](hardware.en.md#rtc)) | the same |

What can be set on the screen is to be on the page too, with the same functions and the same events. The table says
what of it is there already.

### Hardware

The first board (XIAO ESP32-C6) has no screen or SD card of its own; they are connected externally.

#### Required and optional parts

| Part | Status | Notes |
|---|---|---|
| Power | **mains** | |
| Screen | **required** | main user interface ([interface](#user-interface)) |
| Screen control | **required**: touch (a rotary encoder with a button through LVGL focus groups, not checked on hardware) | |
| SD card | **required** | raw data is always stored on the card ([storage](#data-storage-on-the-sd-card)) |
| BLE | **required** | the link to the nodes ([ImpTalk](imptalk.en.md)) |
| RTC | optional | without an RTC the time comes from SNTP or is set by hand; readings before the time is set are marked "time uncertain" |

The display module, its wiring and the pin assignment: [hardware, Imp Nexus](hardware.en.md#imp-nexus).

#### Verification on hardware

Measurements and tests on several XIAO ESP32-C6 boards:
- Wi-Fi and BLE working at the same time (one radio): ✓ (BLE Imp Nexus–node below),
- LVGL + TLS + BLE in 512 KB RAM without PSRAM: with the display only (stage 1), static RAM about 25% (124 KB), LVGL
  memory max about 10 KB of 16 KB, CPU about 5% busy at rest. **Full Imp Nexus dry run (stage 2, build only: display,
  SD card, Wi-Fi, TLS, BLE, mDNS): static RAM 410 KB of 497 KB (82.5%)** after tuning the pools (LVGL 16 KB, render
  buffer 5% of the screen, Wi-Fi library code in flash, fewer network buffers). Driver reserves: BLE 50 KB,
  Wi-Fi 51 KB (since the node stage a measured 80 KB kernel heap instead, below). TLS measured at run time (stage 7, `https://impcauldron.com/` behind Cloudflare, TLS 1.3, ECDSA
  P-256/P-384 chain): handshake 2.6 s, mbedTLS heap peak 35.7 KB, 31.1 KB while the connection is open; the server
  sends 16 KB records and does not support smaller ones. Full Imp Nexus budget after tuning (TLS heap 44 KB, incoming
  buffer 16 KB): **static RAM 85.0%, image 84% of the slot**,
- image size against two update slots in 4 MB flash: **full Imp Nexus dry run 1427 KB with a 1792 KB slot (79%)**,
- screen and SD card on a shared SPI bus: ✓ works. Drawing is paused only while the card is started; reads and
  writes run alongside the screen (0–57 ms),
- pin assignment (above): ✓,
- BLE Imp Nexus–node (node stage, two XIAO ESP32-C6 side by side, extended advertising 1M): ✓ RSSI −62…−70 dBm,
  0 lost messages over more than 10 min, with Wi-Fi on and off, two nodes at once. The XIAO antenna switch has to be
  set by the firmware itself ([lessons](firmware.en.md#lessons-from-hardware-tests)). A 15 h run (Imp Nexus, two nodes, Wi-Fi, SNTP,
  commands to the nodes): no breaks in the link and no lost values; the general heap stayed the same (no leak); the
  kernel heap (Wi-Fi and BLE drivers) used at most 61–66 KB, also while joining a node and reconnecting Wi-Fi.
  Kernel heap set to 80 KB instead of the sum of the driver reserves, 105.7 KB. Full Imp Nexus budget with BLE:
  **static RAM 83.6%, image 86% of the slot**. After the stage 8 features (charts, history, node order) and the
  optimisation (stacks from measurement, shared buffers, less LVGL): **static RAM 84.0%, image 82% of the slot**
  (firmware 1373 KB). After step W3 (own network, the page as an add-on): **without the page static RAM 72.8%; with
  the page and the own network 87.6%, image 82% of the slot**.

### User interface

#### Access channels

| Channel | Role | Specification |
|---|---|---|
| Imp Nexus **screen** | main interface: all information, settings and operations, including sensitive ones | — |
| **Local web page** (Wi-Fi) | an add-on: the list of the card's files and their download after logging in with the PIN ([local page](#local-page)) | [endpoints](communication.en.md#endpoints), public |

#### Touch and encoder

- The type of control comes from devicetree, not from code:
  - touch: a `zephyr,lvgl-pointer-input` node pointing to the touch controller,
  - encoder: a `zephyr,lvgl-encoder-input` node pointing to the encoder (e.g. `gpio-qdec`) and the button.
- The elements of the screens are in the default LVGL focus group, so the interface also works with an encoder; the
  encoder is not checked on hardware.
- Text input with touch: an own on-screen keyboard with the pages `abc` / `ABC` / `1#`. Every key types one
  character, also when held. The keys are about 48 px high: a full alphabet at 56 px does not fit on a 320 px screen.
  - Names: only the characters allowed in a name (letters, digits, space, `_ - .`).
  - Passwords: every printable ASCII character on two pages of symbols (`1#`, `#+=`). The text is hidden; the eye key
    shows it.

  Digits (date and time, PIN) are typed on a number keypad.

#### Home screen

- The home screen is a **dashboard of tiles**, 3 × 2 (149 × 120 px): Imp Nexus's tile, tiles of all nodes
  (nodes set offline by the user without a tile), and with more nodes
  an **All nodes** tile. The *All nodes* screen shows every node, 5 per page, and the sixth tile turns the pages. The
  screen memory does not grow with the number of nodes.
- A node tile: the name, the age of the data and the node's report interval (`7/10 s`); the first quantity in a large font, the second smaller; below
  them **LMT** (*last message time*), the time of the last message (`LMT 16:05:12`, on another day
  `LMT 11-22 16:05`), and while the node is not silent, how long the contact with Imp Nexus lasts without a break,
  counted every second (`up 3d 04:12:09`). It starts again after a silence of the node, a restart of the node or of
  Imp Nexus, so breaks in the link are easy to see. On the node's screen the same value is *Connected for*, and the
  *Uptime* row is the node's time since its start, marked **ALM** (*at last message*: the value from the last
  message, not counted on by Imp Nexus; a drop means the node restarted). A node is **late** (silent) after N missed messages (2 by default),
  that is after N × its interval + 1 s (while Imp Nexus does not know the interval: `CONFIG_IMPLAB_NODES_ACTIVE_S`, 60 s
  by default): its tile is then grey with a warning and how long it is quiet (`⚠ 25 s`), and the events `node_silent`
  and `node_back` are recorded. A node with a sensor error is **red** and shows the code and its text (`E1201`,
  `read error`); a node with a warning ([warnings](#warnings)) is **orange** with a short text (`⚠ Temp >`). Order of
  importance: error, warning, silent, OK. In the status bar, the `⚠ n` icon with the number of warnings, errors and
  nodes without data opens the *Warnings* screen with all active warnings of all nodes (7 per page).
- Touching a tile opens the **node details**: the name in the top bar; the readings in a table with readable
  names and units; the current error in red and the current warnings in orange, in full
  (`Temperature > max 25.0 °C, now 25.31 °C, since 12:30:01`); the last warning and the last error that ended since
  Imp Nexus started (*Last warning*, *Last error*; only the last ones in RAM, the whole history on the card); the
  time of the last data and the RSSI; icons **i** (*Node info*), chart (*Chart*, [charts](#charts)), list
  (*History*, [node history](#node-history)), ⚙ (*Node settings*: report interval, ping, warnings), ✎ (rename) and 🗑
  (forget, two taps). Viewing needs no PIN, changes do. *Node info*: name, **the type code with its description**
  and **the firmware (with its build when the node sends it, e.g. `0.0.1 (0123456789ab-dirty)`), board, link and
  power** (from the node information; "not known yet" until the node's first start after this change), `node_id`, the
  whole `node_uuid`, sensors with their type (e.g. `AHT10 (i2c0-38)`) and quantities with their decimals, RSSI and the
  number of messages since Imp Nexus started, the status from the node's last answer (firmware version, uptime,
  interval, power), the interval and every warning set, with its values.
- **The tile order is fixed and set by the user**, not driven by how fresh the readings are, so every piece of
  information is always in the same place. The order is set in *Settings → Nodes* ([settings](#settings-and-pin)) and
  is used on Home, in *All nodes*, in *Warnings* and in *Settings → Nodes*. A new node comes last. The order is kept in
  flash (`implab/nodes/order`). A tile with a warning stands out with an icon, text and colour.
- **Offline** nodes have no tile; the "All nodes" list shows every node with its last reading and its time.
- A status bar at the top of every screen: time with seconds and the date (`HH:MM:SS  YYYY-MM-DD`), SD card
  (only the icon while the card works; from 80% of the data limit a percentage is added in orange, from 90% in red;
  text when there is a problem: *No SD*, *Reinsert SD*, *SD error*), left of it Wi-Fi (no icon while Wi-Fi is off; grey
  while Imp Nexus connects; normal when connected; crossed out in red when there is a problem);
  the Bluetooth icon with the number of active nodes (hidden without nodes; "active/all" in orange when some are
  silent; red when none sends or one has an error); the settings button always in the same place. On screens whose
  *Back* does not lead to the home screen, a ⌂ button is next to *Back*. **General warnings** (e.g. *Set time* while the time is not set) are in the status bar, not above
  the tiles, so the tile grid never moves.
- Readability rules: reading values on the tiles 36 px (larger in the details), buttons at least about 56 px high, 24-hour time, ISO date,
  the unit always next to the value, warnings as icon + text + colour.
- The screen layout is separate from the logic: the data (node state, warnings, readings) comes from modules
  in `lib/`, and `ui/` only shows it. Another screen (e.g. an 8" e-ink) gets its own layout without changing the logic.

#### Charts

- The chart icon on the node screen opens the chart of **one quantity at a time**: `[Temp | Hum | MCU]  [1 h |
  24 h | 7 d]`. With more than 3 quantities the buttons take two rows. The quantity and the range chosen are kept
  while the same node is shown. The uptime has no chart: it is a counter, not a measurement.
- On the chart:
  - the average line in the colour of the kind of reading;
  - lighter lines for the minimum and the maximum;
  - orange lines for the warning thresholds, when they are set;
  - the scale in the corners;
  - below the chart the time span and the minimum, average and maximum of the whole span.

  The colours are set in Kconfig as `0xRRGGBB` (`CONFIG_IMPLAB_UI_CHART_COLOR_TEMPERATURE`, `_HUMIDITY`, `_MCU`,
  `_PRESSURE`, `_OTHER`, `_THRESHOLD`).
- The points of the chart:
  - **1 h**: 60 points of 1 min, from the data file (every value); read again every minute;
  - **24 h**: 96 points of 15 min, from the [summaries](#files-on-the-card) `.SUM`;
  - **7 d**: 168 points of 1 h, from the `.SUM` summaries.

  For 24 h and 7 d the 15 minutes going on now come from the data file, and a day without a `.SUM` file (e.g. deleted) from its
  data file, which takes longer.
- **Gaps in the data are visible**: a point without values breaks the line, nothing is joined across a gap. A
  gap shorter than one point does not break the line (the point then has fewer values). A point without neighbours is
  shown as a dot.
- It is an **overview**. Exact charts and charts of several quantities at once are made from the data files on
  a computer.
- The card is read in the card thread while the screen keeps running (*Reading the card...*). Without a card
  the screen shows *No card*, without the time set *Set the time first*.
- On the local page *Chart* in the node's view shows the same chart: the same quantities, ranges, points, min, avg
  and max (`GET /local/v1/node/chart`). Imp Nexus reads the card as for the screen and sends the points; the browser
  draws them (the screen's default colours), so Imp Nexus needs no image buffer. 1 h is read again every minute,
  24 h and 7 d when asked.

#### Node history

- The list icon on the node screen opens its history from the card (`EVENTS.CSV`), newest first: sensor
  errors, warnings, no data and offline as periods with their begin, end and duration.

  ```text
  [<] [ All | Warnings | Errors ] [>]
  Temperature > max, value 25.31
    11-25 10:05:00 - 10:12:30 (7 min 30 s)
  ```

- Filter *All* (default), *Warnings* (warnings and no data), *Errors* (sensor errors). 4 periods per page; `<`
  shows older ones, `>` goes back to the newest.
- Notes next to a period:
  - *still on*: the period goes on;
  - *Imp Nexus restarted*: a restart of Imp Nexus cut the period;
  - *another error*: another error replaced this one.
- Without a card the screen says that the history is on the card. RAM keeps only the last warning and the last
  error of the node.
- On the local page *History* in the node's view shows the same: the same filters, texts and 4 periods per page,
  *◀ Older* and *Newest ▶* (`GET /local/v1/node/history`). It is read when asked, not every 2 s: the card is slow.

#### Date and time

- The clock counts **UTC**. The screen and the files on the card show **local time with its offset from UTC**
  (ISO 8601), e.g. `2026-11-23T16:00:00+01:00`. So the file shows the time of the screen, and the offset makes every
  time unambiguous, also in the hour that repeats when daylight saving time ends: `2026-10-25T02:30:00+02:00`, and an
  hour later `2026-10-25T02:30:00+01:00`.
- Time zone: *Settings → Time zone*.
  - The offset from UTC changes with the − / + buttons by one hour, plus the minutes :00 / :30 / :45 (e.g. India
    +05:30, Nepal +05:45, Newfoundland −03:30). Range −12:00 to +14:00.
  - Daylight saving time rule:
    - *None*,
    - *EU*: +1 h from 01:00 UTC on the last Sunday of March to the last Sunday of October,
    - *US*: +1 h from 02:00 local time on the second Sunday of March to the first Sunday of November.

    The clock changes automatically.
  - The default comes from Kconfig (`CONFIG_IMPLAB_CLOCK_UTC_OFFSET`, `CONFIG_IMPLAB_CLOCK_DST`), by default UTC+0,
    *None*.
- By hand: *Settings → Date & time* or *Set time* in the status bar. The local time is typed **to the minute**
  on a number keypad, like on a printer: the digits fill `YYYY-MM-DD HH:MM` in order and the separators are added
  automatically. `⌫` deletes the last digit, `C` clears everything. *Save* is enabled only for a complete, valid date;
  an invalid one (e.g. 2025-02-29) shows *Invalid date*. The screen shows the time zone, e.g. *Local time, UTC+01:00 EU*.
- After *Save* the seconds start at 00. Pressing *Save* at the full minute of a reference clock (e.g. a phone)
  gives about 1 s accuracy. Of the two possible moments in the hour that repeats, the first one (daylight saving time)
  is taken.
- On the local page: *Settings → Edit → Time* ([local page](#local-page)):
  - *Use this device's time* takes the time of the phone or PC to the second, at *Save*;
  - *Type the time* is Imp Nexus's local time to the minute (the seconds from 00), in the time zone saved with it;
  - the time zone (UTC−12:00 to UTC+14:00, minutes :00, :30, :45) and the daylight saving rule, as on the screen;
  - event `time_set by=web ip=… uptime=N`.
- Automatically (SNTP): when connected to Wi-Fi Imp Nexus sets the clock from `pool.ntp.org`
  (`CONFIG_IMPLAB_WIFI_SNTP_SERVER`), after connecting and then every 6 h. After a failure the next attempt follows
  after 30 s, then less often, at most every 5 min. Events:
  - `time_set by=sntp uptime=N` when the clock was not set; the time since start lets readings with flag `U` be placed
    later,
  - `time_set by=sntp diff_s=N` when the clock moved by 2 s or more.
- Without an RTC and without Wi-Fi the time is lost on power loss. The status bar then shows *Set time*, and
  readings have flag `U` and a time from `2000-01-01` without an offset. With an RTC module the time is restored at
  start.

#### Logs

- *Settings → Device → Logs*: `[<] [Events | Log | Security] [>]`.
  - With a card every page of *Events* and *Log* is read from the card ([files](#files-on-the-card)): *Events* 10
    events per page with the date, *Log* 6 lines per page (`LOG0.LOG`, then the older `LOG1.LOG`…).
  - `<` shows older entries, `>` goes back to the newest.
  - The newest page is read again every 5 s.
  - Without a card *Events* and *Log* show the latest entries from RAM.
  - *Security*: the security log from Imp Nexus's flash ([security](security.en.md#mechanisms-on-the-device)), that
    is the audit events and security codes that are in *Events* too but stay when someone takes the card:
    `Kept #116-#243 (128 newest)`, and below it 10 entries per page, newest first, with the number, date, event name
    and details, e.g. `#243  12-01 14:05:12  pin_wrong E6901 attempt=1 by=web ip=192.168.0.23`. A missing
    number means an entry that was never made or was removed (e.g. after erasing the flash).
  - *Logs* is read only and needs no PIN.
- *Settings → Info* shows the card state: capacity, free space, data against the limit, the next `seq`, and the
  values waiting in the queue and lost.
- On the local page (*Settings*, under the summary; with a PIN after the login, not in the setup mode):
  - *Info* as on the screen: the name, the firmware, the uptime, the card (capacity, free space, data against the
    limit, the next `seq`), the queue and the lost values; **without `hw_id`**: it is the board's id from its MAC
    address, and a page without a PIN shows everything to anyone in the network;
  - *Logs*: *Events* and *Log* are the latest entries in RAM, newest first, with a link to the whole file on the card
    (`EVENTS.CSV`, `LOG/LOG0.LOG`); *Security* is the security log from the flash, 5 entries at a time, *Older* and
    *Newest* as `<` and `>` on the screen;
  - read again every 2 s, only while the browser shows the page (in a hidden tab nothing is asked, so the session
    of a page in the background ends by itself), and with the button *Refresh*.

#### Settings and PIN

- *Settings*: the groups as tiles, 3 in a row (6 fit without scrolling): *Time*, *Nodes*, *Network*,
  *Device* and *Security*. Every tile has a short summary, e.g. `3, 2 active` or `PIN set`, and is **orange** when
  something needs attention: the time not set, a node warning or error, a Wi-Fi problem, no PIN. The groups have
  the same tiles, each with its current value:
  - *Time*: *Date & time*, *Time zone*;
  - *Network*: *Wi-Fi*, *Web page* (orange when the page is on without a PIN);
  - *Device*: *Name* (Imp Nexus's name, written into the `node_name` column), *Logs*, *Info*;
  - *Security*: *PIN*. The security history is in *Logs → Security*.

  A new group or item is one more tile. Settings are stored in flash (the `settings` subsystem, ZMS in the `storage`
  partition) only when they change. Every change gives the event `setting_changed setting=…` with the name of the
  setting only, never its value. When saving to the flash fails, the screen shows at the bottom
  `⚠ E4201 nexus could not save, try again`.
- The settings have a format number (`implab/format`), written at the first start, with the same rule for
  changing the number as the card. Back on an older firmware, when a newer one wrote the settings, Imp Nexus keeps
  working: it knows and uses most settings and skips the unknown ones. The *Warnings* list then shows *Settings from
  a newer firmware* (a tap opens *Info* with the firmware version), and the event `settings_newer format=N` appears
  at start.
- The PIN is optional and not set by default; the *Security* tile on *Settings* is then orange with *⚠ PIN not set*. It has 4–8 digits.
  - It protects changes: date and time, time zone, Wi-Fi, name, nodes (adding, name, warnings, order, forgetting) and
    the PIN itself. *Logs* and *Info* work without it.
  - After the PIN the settings stay unlocked until the Home screen is shown or for 2 min without a touch.
  - After every 3 wrong PINs the next attempt waits 30 s, then twice as long, up to 1 h. A reset does not clear it.
  - Every wrong PIN is the event `pin_wrong E6901 attempt=N`, and the lockout `pin_locked E6902 wait=S`
    (S in seconds); through the local page with `by=web ip=…`. Both have security codes and also go to the
    security log in flash ([security](security.en.md#mechanisms-on-the-device)).

    | Code | Severity | Text | When |
    |---|---|---|---|
    | E6901 | warning | wrong PIN | a wrong PIN on the screen or on the local page |
    | E6902 | error | PIN locked after wrong attempts, wait | after 3 wrong ones the next attempts wait (30 s, then twice as long, up to 1 h) |
  - Forgotten PIN: with a screen only erasing the flash over USB (`west flash --erase`), which removes all
    settings; without a screen the setup mode ([first setup](#first-setup)).
- *Settings → Nodes*: the nodes as tiles in the same places as in *All nodes*, 5 per page.
  - The top row `[<] Page 1/2 [+] [>]`: pages, and `+` adds a node.
  - A **tap** on a tile opens the node's screen.
  - **Holding** a tile (about 0.4 s) starts moving it: the tile gets a blue background, and the tile after the last
    node of the page shows *Move <name>* and `◀ ▶ ✓`.
    - `◀ ▶` move the node one place; when it moves to another page, the screen follows it.
    - A tap on another tile moves that tile instead.
    - `✓` or leaving the screen ends moving.
  - Changing the order needs the PIN when one is set.

#### Wi-Fi

- *Settings → Network → Wi-Fi* (protected by the PIN): the mode *Off | Client | Own network* (*Own network*
  only in firmware with the add-on `web.conf`, without it *Off | Client*; [local page](#local-page)), and under it
  what belongs to it. States: *Connecting…*, *Connected, 192.168.x.x*, *Own network, 192.168.4.1, 1 joined*,
  *⚠ Wrong password*, *⚠ Network not found*, *⚠ No IP address*, *⚠ Connection lost*. In the own network mode the
  status bar shows the Wi-Fi icon with *AP*.
- *Off*: no connection, no attempts and no scans, so nothing is sent over Wi-Fi. BLE keeps working. The ESP32
  driver still starts Wi-Fi when the board starts (needed for Wi-Fi/BLE coexistence) and cannot stop it. Firmware
  entirely without Wi-Fi is a build with `CONFIG_WIFI=n`. Wi-Fi is off by default.
- The network is chosen from a list after a scan, which works only while Wi-Fi is on.
  - List: up to 8 networks, strongest first, each name once.
  - Supported: open networks, WPA2-Personal and the mixed WPA2/WPA3 mode (Imp Nexus then joins with WPA2), 2.4 GHz
    only, one stored network.
  - Networks with **WPA3 only** are listed greyed out with *WPA3 only: not supported* and cannot be chosen: the ESP32
    driver joins them only with `CONFIG_ESP32_WIFI_ENABLE_WPA3_SAE`, and that option is off
    (`CONFIG_IMPLAB_WIFI_WPA3_ONLY`). Such a network stored by another firmware gives the problem *Wi-Fi failed*
    (`E6104`) without a connection attempt.
  - Password: 8–63 characters.
  - The IP address comes from DHCP.
- After a failure or a lost connection the next attempt follows after 15 s, then twice as long each time, at
  most every 5 min. Events: `wifi_connected ip=…`, `wifi_lost`,
  `wifi_failed` with the code `E6101`–`E6104` (the reason). They never contain the password or the network name.
- *Forget network* (two taps) removes the remembered network and its password and disconnects; event
  `setting_changed setting=wifi_network`, without the network name.
- *Own network*, Imp Nexus's own network for use without a router (an add-on, see [local page](#local-page)):
  - switching to it needs a second tap, because Imp Nexus leaves the network it is joined to;
  - the network is named like Imp Nexus (`implab-xxxx`), WPA2-Personal, channel 6 (`CONFIG_IMPLAB_WIFI_AP_CHANNEL`),
    2.4 GHz only;
  - password: 12 random characters without those easy to confuse (`0 O o 1 l I`), made the first time it is switched
    on and kept in flash. The Wi-Fi screen shows it, as it is behind the PIN. It never goes to the logs or events;
  - *New password* (two taps): a new password, and the devices joined have to join again;
  - Imp Nexus's address is `192.168.4.1`, the devices get addresses from `192.168.4.10` (DHCP), at most 5 at a time
    (a driver limit);
  - the local page at `https://192.168.4.1/`; a phone may say "no internet", then choose "stay connected";
  - the network is **closed**: Imp Nexus has no internet in it, forwards nothing and gives no gateway (DHCP without
    the router option). A computer with internet from a cable keeps using it, and only the traffic to `192.168.4.x`
    goes to Imp Nexus. Exceptions: a cable network in the same subnet `192.168.4.x`, and a VPN that sends all traffic
    through its tunnel (it blocks the local network);
  - if the page keeps loading and the phone has mobile data on, **turn it off** while using the page. Imp Nexus's
    network has no internet, so the phone sends the traffic over the mobile network, where the address `192.168.4.1`
    does not exist. The connection then never reaches Imp Nexus, although the phone is in its network (board test
    2026-12-02, Android). For a fully offline Imp Nexus it is also a good practice
    ([security](security.en.md#good-practices));
  - checked (2026-12-02): Android with mobile data (it has to be turned off), a computer with internet from a cable
    (works as it is, the internet stays). Other phone systems (other Android versions, iOS) not checked yet;
  - meanwhile Imp Nexus is not a client of another network and does not scan: the radio has one interface,
    switched between the modes;
  - events: `wifi_ap_started`, `wifi_ap_joined devices=N`, `wifi_ap_left devices=N`, always only the number of devices,
    never their MAC address;
  - `wifi_ap_joined` (an audit event) at most once an hour per device, as `node_refused` per node. A device back
    within the hour is counted, but its joining and leaving are not written. The next entry after the hour has
    `repeats=K`, the number of joins skipped, e.g. `wifi_ap_joined devices=2 repeats=74`. Without it a device joining
    again and again (board test 2026-12-02: every 48 s, without an address) would push other entries out of the
    security log. `devices=N` always gives the current number of devices ([event details](architecture.en.md#event-details)). The MAC addresses are used for this in RAM
    only and are gone when the network is off.
- Firmware without the own network has only *Off | Client*. The *Own network* mode kept by another firmware
  means *Off* (in the log `own network not in this firmware`).

#### Local page

- The page and the own network are a **firmware add-on** (`app/nexus/web.conf`), not in the default build
  on the XIAO ESP32-C6. They cost about 30 KB of static RAM and 210 KB of flash (TLS, the HTTPS server, the DHCP server,
  mDNS, network buffers), mbedTLS takes up to about 36 KB of the libc heap at work, and the card's files are quicker to copy with a card reader. Without the add-on there is
  no *Web page* tile and no *Own network* mode. Building: in VS Code the **Build** task, the entry *Imp Nexus + web page
  and own network (web.conf)*; the command: [firmware: add-ons](firmware.en.md#firmware-add-ons).
- *Settings → Network → Web page* (protected by the PIN):
  - the switch;
  - the page's addresses: `https://192.168.x.x/` and `https://implab-xxxx.local/`, in the own network
    `https://192.168.4.1/`, or the state *Off*, *On, waiting for Wi-Fi*, *⚠ Not started*;
  - who uses the page: *In use from 192.168.x.x for 3 min* or *Not in use*;
  - the SHA-256 fingerprint of the certificate in 2 lines;
  - the buttons *End session* (logs out the device that uses the page) and *New certificate* (two taps).
- The page is off by default; in Imp Nexus without a screen always on
  ([firmware](firmware.en.md#firmware-add-ons)). With Wi-Fi off it cannot be reached.
- The page has the views of the screen; a button in the header (*Settings* / *Home*) switches between *Home* and
  *Settings*. After the login (or without a PIN) *Home* opens, in the setup mode there is *Settings* only. *Home*, a
  node, *Add node* and what *Settings* shows are read again every 2 s, only while the browser shows the page (the
  connection stays open between the requests, so the TLS handshake is not repeated). Imp Nexus serves one connection
  at a time (`CONFIG_HTTP_SERVER_MAX_CLIENTS=1`). After the page is reloaded in the browser (F5) the old connection
  may hold it until Imp Nexus closes it (after 10 s without requests), so the nodes' tiles and the list of files may
  be empty for a few seconds and come back by themselves. So it is on the XIAO ESP32-C6 (2026-12-08); on another board
  it may differ or not happen at all:
  - **Home**: the nodes' tiles as on the screen ([Home screen](#home-screen)), in the screen order, every node (an
    offline one in grey with *offline*): the name and how long ago its data came, the first two quantities, *LMT*, and
    *up* or the short warning; red with an error, orange with a threshold warning, grey when silent. A tile opens its
    node: what the node's screen shows (the readings with names and units, the error, the active warnings, the last
    warning and error that ended, the last data with RSSI, the contact without a break) and its *Node info* (type,
    firmware, `node_id`, `node_uuid`, sensors, warnings set, link, status, interval). The title gives the node's place in the order (*Cellar (2 of 3)*). At the top right of the node's view
    the buttons *◀ Earlier* and *Later ▶* (one place in the order of *Home* and of *Settings → Nodes*), *Rename* (the
    name with the rules of the screen) and *Forget* ([joining a node](#joining-a-node)), as ✎ and 🗑 on the screen. At the top right of the section the button *Add node* ([joining a node](#joining-a-node)). Under the tiles the
    list of the card's files with their sizes (`EVENTS.CSV`, `NODES.CSV`, `FORMAT.TXT`, `LOG/`, and in
    `DATA/<year>/` the `.CSV` and `.SUM` files) and a download of each file; today's file ends at the last complete
    line as it was when the download began;
  - **Settings**: first only what is set (*Wi-Fi*: the mode and the network, *PIN*: *Set*, or *None* with a warning,
    *Time*: Imp Nexus's clock with its time zone, or *⚠ Not set*, *Name*) and the button *Edit*; under it *Info* and
    *Logs*, read only ([logs](#logs)). *Edit* opens one form with the sections *Wi-Fi*, *PIN*, *Device* (the name) and
    *Time* and the buttons *Save* and *Cancel* at the bottom; *Save* saves everything at once, one field not valid and nothing is saved (the message
    tells which). After *Save* or *Cancel* the page goes back to what is set. In the setup mode the form is there at
    once, with *Finish* instead of *Cancel*;
    - what is saved already the page shows as a state with buttons, and the fields to type in only after *Change …*;
      *Cancel* goes back to what is saved and clears the fields typed in. With nothing saved the fields are shown at
      once (without *Cancel*);
    - *Wi-Fi*: the mode (*Off*, *Joins a network*, *Own network*), and under it the part of the mode chosen, shown as
      soon as it is chosen:
      - *Joins a network*: *Network: …* with the buttons *Change network* (the network's name and password typed by
        hand) and *Forget the network* (the network goes at the save);
      - *Own network*: the own network's name and *Password is set.* with the button *Change password* (the password
        typed by the user, 8–63 characters). *Own network* needs its password set;
    - *PIN*: *PIN is set.* with the buttons *Change PIN* (the new PIN twice) and *Remove PIN* (the box *Remove the PIN*
      next to what it means, which has to be ticked). Without a PIN the section warns and shows *No PIN.* with the
      button *Set PIN*; in the setup mode instead the fields of a new PIN at once and the box *I keep Imp Nexus without
      a PIN on purpose* (it saves nothing, it is the decision needed before *Finish*). After a PIN change, log in with
      the new PIN;
    - before the save one question with every effect: the page may lose its connection (a change of the Wi-Fi mode or
      of the network), without Wi-Fi the page cannot be opened (without a screen: only the setup mode opens it,
      [first setup](#first-setup)), after a PIN change a login is needed;
    - next to every password and PIN field a *Show* button shows what was typed (*Hide* hides it). Imp Nexus never
      sends passwords back: write the own network's password down;
  - the firmware version under the title, shown only after the login.
- The login is Imp Nexus's PIN, with the same lock after wrong attempts as on the screen.
- One session at a time:
  - another device gets *The page is in use by another device*;
  - a device with the same IP address (e.g. after closing the browser) may log in again and takes the session over;
  - the session ends with *Log out*, with *End session* on Imp Nexus, after 10 min without requests
    (`CONFIG_IMPLAB_WEB_SESSION_IDLE_S`) or when the PIN changes.
- Without a PIN the page is open to everyone in this network:
  - switching it on needs a second tap after a warning;
  - the Warnings list then shows *Web page without PIN* (a tap opens the *Web page* screen);
  - the page shows a warning banner.
- HTTPS only, on port 443 (`CONFIG_IMPLAB_WEB_PORT`), with HTTP/1.1, one connection at a time. The name
  `implab-xxxx.local` works through mDNS. Browsers on Android often do not resolve it; the IP address works there.
- The certificate:
  - Imp Nexus makes an ECDSA P-256 key and a self-signed certificate the first time the page is switched on; on
    the XIAO ESP32-C6 this takes about 0.4 s, and the screen shows *Making the certificate…* meanwhile;
  - `CN=implab-xxxx` (the same name as in the network), valid from 2026 to 2099.
- On the first visit the browser warns about the certificate. Compare the fingerprint in the certificate
  details with the one on Imp Nexus's screen, and only then add the exception. *New certificate* gives a new
  fingerprint, and the browser warns again (event `web_certificate`).
- The fingerprint is also in the log at every start of the page (it is not a secret: the browser shows it to
  anyone), right after `local page on, port 443`: `certificate SHA-256 AB:CD:… (compare it with the one the browser
  shows)`. Without a screen this is the only place to see it: the board over USB and `familiar board monitor`.
  Without a computer with a cable, the browser's warning and the user's decision remain.

#### First setup

On the screen: time zone and time (or Wi-Fi with SNTP), PIN, Imp Nexus's name. The local page (an add-on) is
logged into with Imp Nexus's PIN.

Without a screen ([the version without a screen](firmware.en.md#firmware-add-ons)) the **setup mode** does it:

- Hold BOOT for 5 s at any time after the start. Not during a reset: then the ESP32 goes into the firmware
  download mode. While BOOT is pressed the LED is on; in the log `BOOT pressed: hold it 5 s for the setup mode`,
  and when released too early `BOOT released, nothing changed`.
- Imp Nexus starts the open network `implab-xxxx-setup` (no password) and the page `https://192.168.4.1/` for 10
  minutes (`CONFIG_IMPLAB_SETUP_MINUTES`). The saved Wi-Fi settings stay until you save something. The name differs
  from the own network's (`implab-xxxx`, with its password), so PCs and phones remember them apart and do not mix the
  open network up with the one with a password.
- The page needs no login and shows only the settings: the Wi-Fi mode, the network to join, the own network's
  password, the PIN (set or remove), and the time and the time zone (without the internet the board has no other
  source of time). This is also how to get back into Imp Nexus after a forgotten PIN. The
  card's files are not there in this mode.
- Saving does not interrupt the open network, so the page keeps its connection. After *Save* the page reminds of
  *Finish* (under *Save*). *Finish* ends the mode: the open
  network goes, Wi-Fi starts as saved (the page says where to find it now), and the own network has to be joined
  anew, with its password; it needs a decision about the PIN: a PIN set, or *I keep Imp Nexus without a PIN on purpose*
  ticked. After 10 minutes the mode ends by itself; a restart ends it too (the mode is not kept).
- The LED: in the setup mode two short flashes and a pause every second; at normal work 1 s on, 1 s off.
- When Wi-Fi is off at the start, the log hints `Wi-Fi off: hold BOOT 5 s for the setup mode`.
- Events `setup_started by=boot` and `setup_ended reason=saved` or `reason=timeout`, also in the security log
  ([security](security.en.md)).

### Data storage on the SD card

#### Writing

- Raw data is **always** stored on the SD card.
- One CSV line is one value. All values of one measurement share the same `seq`. A file holds readings from
  many sensors and nodes, and each sensor may have a different number of values:

  ```text
  seq,time,flags,node,node_name,sensor,quantity,value,crc
  1042,2026-11-23T16:00:00+01:00,,0,Imp Nexus,sys,mcu_temperature,41.3,8f18e623
  1042,2026-11-23T16:00:00+01:00,,0,Imp Nexus,sys,uptime,3600,0592d641
  1043,2000-01-01T00:00:10,U,0,Imp Nexus,sys,uptime,10,876edd0c
  ```

  - `time`: local time of the measurement to the second, with its offset from UTC ([date and time](#date-and-time)).
    No offset for an uncertain time (`U`). Daily files are named after the local date.
  - `flags`: `U` means uncertain time (the clock is not set yet, counted from 2000-01-01).
  - `node`: the `node_id`, 0 is Imp Nexus.
  - `node_name`: the node name at the time of writing. Names have up to 20 characters: ASCII letters and digits,
    space, `_ - .`. A name may not start with `= + - @`, so a spreadsheet does not treat it as a formula.
  - `quantity`: the name of the quantity.
  - `value`: a number in metric/SI units ([card format](card.en.md)).
  - `crc`: CRC-32 of the line up to the comma before it, zlib-compatible, so it can be checked in any language.
- The CSV files follow the CSV standard (RFC 4180), so they open the same way on Windows, Linux and macOS:
  - a comma as the separator and a header line;
  - ASCII characters only, no quotes, as names and event details cannot contain commas;
  - a decimal point and ISO 8601 times;
  - lines end with CRLF (`\r\n`). Lines with LF only (a file changed in an editor) are read the same way.

  Excel with regional settings that use a semicolon (e.g. Polish) opens a CSV file on a double click with a
  semicolon as the separator, so everything lands in one column. The file then has to be imported with *Data →
  From Text/CSV*, with a comma as the separator. LibreOffice asks for the separator when opening.
- Readings with uncertain time go into the file of their date, i.e. into the `2000` folder. Every start (event
  `boot` with the reset cause) and every time setting (`time_set` with the time since start) is recorded, so such data
  can later be assigned to the right date by hand.
- Writing and syncing with the card happen every 5 s (`CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S`). Measurements
  wait in a RAM queue of 64 values (`CONFIG_IMPLAB_STORAGE_QUEUE_VALUES`). Without a card the queue fills up and then
  the oldest whole measurements are dropped: the lost values counter grows and the event `values_lost` appears.
- Every reading stored on the card has a **measurement time with 1 s resolution** (`ts`); some
  nodes may send data every few seconds for a while. Readings within the same second are told apart by `seq`. The
  record format allows adding milliseconds later.
- Resilience to power loss (the FAT file system does not provide it):
  - when a file is opened, everything after the last complete line is cut off (a cut line or zeros),
  - the next `seq` is derived from the last valid line,
  - `CURRENT.TXT` (with its own CRC) points to the current file and is written before the first line of a new file.
    Without a valid pointer all files are scanned.

  The same `seq` never goes to two measurements.
- Every 10 min (`CONFIG_IMPLAB_SYSMON_INTERVAL_S`) Imp Nexus stores its own state as readings of the sensor
  `sys`:
  - `mcu_temperature`: chip temperature,
  - `uptime`,
  - `heap_free`: free heap; a fall over days means a leak,
  - `heap_peak`: the most of the heap used since start,
  - `kheap_free`, `kheap_peak`: the same for the kernel heap (the Wi-Fi and Bluetooth drivers),
  - `lvgl_peak`: the most of the screen's memory (the LVGL pool) used since start,
  - `sd_free_mb`.
- The file format on the card is documented, so the data can be read on a computer after removing the card.
- Data (reading history, logs) is on the card from the start and read **in chunks, only when needed**;
  the full history is never in RAM. What is needed to operate (basic screens, fonts) and the local web page files stay
  in flash: the card can be removed, and anyone with physical access can replace its contents.
- The card is **never formatted automatically.** By default Zephyr formats the card when mounting fails
  (`CONFIG_FS_FATFS_MOUNT_MKFS`); this option is always disabled.
- Supported card: **FAT32 with an MBR partition table** or FAT32 without a partition table. GPT and exFAT are not
  supported (−19 when mounting).
- Removing and inserting the card during operation is detected. The module has no card-detect pin, so presence
  is checked every 5 s: a sector read while the card is mounted, and a short probe without a card (CMD0 + CMD8,
  about 20 ms). The card is started only after two successful probes in a row, so not while it is being pushed in. If
  the card has no FAT or reports a wrong capacity, the screen shows *Reinsert SD*. The card is not formatted.
- A card that is in the slot but cannot be written (e.g. a worn-out card that became read-only): the status bar
  shows *⚠ SD error* in red, the *Warnings* list `E4101 card cannot be written`, and *Info* the card's state. The
  event `card_failed E4101` comes once; Imp Nexus leaves this card alone until it is taken out, and the readings
  wait in the RAM queue as without a card.

Estimate: a line takes about 80 bytes. 10 values every minute is 14,400 lines and about 1.2 MB per day, so a 1 GB card
holds more than 2 years of data. A daily file has as many lines as values came in that day:

| Example | Lines per day |
|---|---|
| 1 IL-TH1 node, 4 values every 10 s (default) | 34,560 |
| 8 IL-TH1 nodes, 4 values every 10 s | 276,480 |
| 8 nodes, 5 values every 10 s | 345,600 |
| 8 nodes, 5 values every 2 s (the shortest interval) | 1,728,000 |

An Excel sheet holds at most 1,048,576 rows. Larger files open in LibreOffice Calc (16 million rows since version 7.4)
or through Power Query in Excel. For a spreadsheet the `.SUM` summaries are usually enough: at most 96 lines per
quantity per day.

#### Files on the card

The full description of the files, fields and compatibility rules: [SD card format](card.en.md).

```text
IMPLAB/
├── FORMAT.TXT               format of the files on the card: implab card format 1
├── DATA/CURRENT.TXT         current data file
├── EVENTS.CSV               events: time,flags,event,code,detail,crc
├── NODES.CSV                node history: time,flags,event,node,node_uuid,node_type,node_name,quantities,crc
├── DATA/2026/20261123.CSV   data: a file per day, a folder per year
├── DATA/2026/20261123.SUM   15 min summaries for the charts
├── DATA/2000/20000101.CSV   data with uncertain time (flag U)
└── LOG/LOG0.LOG … LOG3.LOG  text log, LOG0 is the newest
```

- `FORMAT.TXT` tells the format of the files on the card. The number grows only when an older firmware would
  read the files wrong; adding something an older firmware skips does not change it.
  - Format 1 is the layout of the 0.1.0 release. A new card gets `FORMAT.TXT` with format 1.
  - A card without `FORMAT.TXT` but with `EVENTS.CSV` (written by something else, e.g. a firmware before the release)
    has an unknown layout and is treated as a card of a newer format: nothing on it is written or changed.
  - A card of a newer format, or with an unreadable `FORMAT.TXT`, **is not written**: its data stays untouched, as an
    older firmware does not know its layout. The status bar shows *⚠ SD format*, the *Warnings* list shows *SD card
    from a newer firmware: not written*, and *Info* the card's state. Readings wait in the RAM queue as without a
    card. The event `card_newer` goes to the next card Imp Nexus may write.
  - With the right file put back and the card inserted again, writing comes back.
  - `check-card.py` shows the card's format (no `FORMAT.TXT` is a problem) and checks `EVENTS.CSV`.
- Events (`EVENTS.CSV`) are short notes for the user, each with its code in a column of its own: `S0000`
  without an error, an `E` code for an error or a warning, kind 9 for security. The list of all events with their
  codes and `detail` fields: [card format, events](card.en.md#7-events). Every event also goes into the log, so it
  shows what happened before and after it. The screens and the log show the code right after the event's name,
  e.g. `pin_wrong E6901 attempt=1 by=web ip=…`.
- The log has level INF and a 2 KB RAM buffer. The files rotate: 4 × 1 MB by default
  (`CONFIG_IMPLAB_STORAGE_LOG_FILES`, `CONFIG_IMPLAB_STORAGE_LOG_FILE_KB`), outside the data limit. Text that did not fit
  into the buffer without a card is marked in the file with `[N B of log lost]`. A line starts with the time since
  start `[hh:mm:ss.mmm]`, and once the clock is set with the date and offset `[2026-11-23T16:00:07.123+01:00]`.
- `NODES.CSV` links the `node_id` of the data to the node: one line per join (`joined`, with the list of
  quantities), rename (`renamed`) and forget (`forgotten`). If some lines were lost (long without a card) or the file
  is new, `known` lines with the state of every node follow. The file is only appended to; the last line of a node
  is valid.
  - Every line has **the node type code** (`node_type`, e.g. `IL-TH1`, [node types](#node-types-and-their-names)).
    The `joined` line has the code of the join request (not signed); when the node's signed information names
    another one, a `known` line with that code follows, so the last line of a node always has the valid code. An
    empty field: Imp Nexus knows no code.
- `YYYYMMDD.SUM` next to the day's file: for every quantity of every node (and of Imp Nexus) the number of
  values, the minimum, maximum and average of every 15 minutes, for the [charts](#charts) of 24 h and 7 d:

  ```text
  time,node,sensor,quantity,count,min,max,avg,crc
  2026-11-25T10:00:00+01:00,1,i2c0-38,temperature,90,24.81,25.31,25.02,<crc>
  ```

  - Values with uncertain time are left out.
  - The 15 minutes going on are written in parts every 5 min (`CONFIG_IMPLAB_STORAGE_SUMMARY_WRITE_S`) and when the
    card is removed, so a window may have several lines; reading adds them up. After a power loss at most 5 min of
    summaries are missing, and the data file has every value anyway.
  - `.SUM` files count towards the data limit and are deleted together with their day.
  - `check-card.py` checks their CRCs.
- A card or its copy is checked on a computer with [`scripts/check-card.py`](../scripts/check-card.py): CRCs, `seq`
  continuity, the number of `U` readings and the node type codes in `NODES.CSV`. The script changes nothing on the card. The history of the nodes is shown by
  `scripts/check-card.py <card> --node-history`: for every node, in time order, the sensor errors, warnings, periods
  without data and offline, with begin, end and duration (what was going on when Imp Nexus restarted ends with
  "Imp Nexus restarted").

#### Limit and running out of space

- Data is kept only up to a set size. The default limit is the whole card minus a 64 MB reserve
  (`CONFIG_IMPLAB_STORAGE_LIMIT_MB=0`, `CONFIG_IMPLAB_STORAGE_RESERVE_MB`).
- When space is running out, the status bar shows the usage in colour. Thresholds: from 80% of the limit a warning
  (orange, event `data_warning`), from 90% critical (red, `data_critical`).
- When the limit is reached, **the oldest data is overwritten** and current measurements continue. The oldest
  daily files are deleted (event `data_deleted`). The `2000` folder is deleted last, the current file never. Once the
  limit is reached the critical state lasts all the time.
- Files are also deleted while the card has less free space than the reserve (e.g. taken by other files).

#### Copying the data

- The files are copied from the card on a computer or downloaded from the [local page](#local-page); Imp Nexus
  deletes nothing for it.
- Safe card removal: readings are buffered in memory until a card is inserted; the screen warns about the
  missing card.

## Nodes

A node is a device with sensors only (no screen) that reports to the [Imp Nexus](#imp-nexus) over BLE. It does not need
an IP network.

### Node types and their names

Every node type has a **type code**: a short, fixed name like a device model, e.g. `IL-TH1`. The same
spelling is in the code, the documentation, the log, Imp Nexus's screen and the files on the card. The
code shows at once whether Imp Lab or someone else made the node.

**Rules for every node type** (also a user's own nodes):

1. **Format:** `AUTHOR-FUNCTIONnumber[_Vn]`, e.g. `IL-TH1`, `IL-TH1_V2`, `JKOWAL-WS1`.
   - Characters: **capital letters `A–Z`**, digits `0–9`, `-` and `_`; at most **16 characters**.
   - Capital letters only: one type has one spelling.
   - The code is checked by the node's build (a wrong code does not compile) and by Imp Nexus (a code outside the
     format is refused, as Imp Nexus shows it on the screen and stores it in files).
2. **Author:** 2–6 capital letters. **`IL` is reserved for the original Imp Lab types**: a node of another author
   cannot pass itself off as an Imp Lab node. A user's own node gets its own prefix, e.g. initials; two users with
   the same code do not matter, as each has an installation of their own.
3. **What a code never contains:** the kind of link (BLE, LoRa), the power supply, the place of installation, the
   owner, a serial number or anything else about one particular installation. The code is visible in logs, events
   and files on the card. The link and the power are separate fields of the node information
   ([ImpTalk in Imp Lab](#imptalk-in-imp-lab)), and installation data is not sent at all.
4. **Stability:** a released code never changes its meaning; the code of a retired type is not used again (like
   `node_id`).

**Rules for Imp Lab types (`IL-…`), recommended for others:**

5. **Function:** 2–3 letters of the node's main function, from the table of abbreviations below. A new abbreviation
   goes into the table before the first node with it is made, so one abbreviation never gets two meanings.
6. **Design number:** another design is a new number (`TH1` → `TH2`). A new number is needed when the node **works
   differently**: other sensors, another list of quantities, other events or messages. Imp Nexus treats it as
   another type.
7. **Hardware version `_Vn`:** the same design that **works the same** (the same quantities and messages) but has
   **a build of its own**: another board, other pins, another radio module, another circuit board. Example: `IL-TH1_V2`
   is the same sensor on another board.
   - The **family** is everything before `_`: `IL-TH1` and `IL-TH1_V2` are one family.
   - A change the firmware cannot see (e.g. only the enclosure) gets no new code: it is described in the table of
     types.
8. **Description:** every code has a description for people (what it is, its sensors, what it does). The **table
   of types** below is the source of truth; the node may also send a short description (up to 64 characters) in its
   node information, e.g. for types Imp Nexus does not know from the documentation.

**Where the code is used** (always spelled the same): the node's build configuration
(`CONFIG_IMPLAB_NODE_TYPE` in `prj.conf`, checked by the build), the join request and the *Add node* list on
Imp Nexus, the description `CONFIG_IMPLAB_NODE_DESCRIPTION` (up to 64 characters, checked by the build), the node
information, *Node info*, `NODES.CSV` (and `check-card.py`), this documentation and **the code folders**. The code
folders: one
folder per family, named by its code, e.g. `app/nodes/IL-TH1/`. The `_Vn` versions are build variants in that
folder (e.g. `v2.conf` sets `IL-TH1_V2`), each with an entry in the **Build** list, a Twister scenario and a
description in the documentation. The current node's code is in `app/nodes/IL-TH1/`.

**Function abbreviations:**

| Abbreviation | Function |
|---|---|
| `TH` | temperature and humidity |
| `WS` | weather station |
| `PC` | pulse counter or circuit closure counter |
| `DC` | open/close contact (door, window) |
| `SM` | soil moisture |
| `AQ` | air quality |
| `WL` | water leak detection |
| `RL` | relay (control) |
| `EM` | energy meter |

**Imp Lab node types:**

| Code | Description | Sensors | Board | Versions |
|---|---|---|---|---|
| `IL-TH1` | temperature and humidity node, powered over USB, a reading every 10 s ([first node](#first-node)) | AHT10 (I2C), chip temperature | XIAO ESP32-C6 | BLE |

### How a node works

- A node has only sensors, no screen and no SD card.
- `IL-TH1` is USB powered and does not sleep: it works all the time and sends every reading right after measuring,
  every `CONFIG_IMPLAB_NODE_SEND_S`.
- The node gives its sensors and quantities in the list of quantities when joining ([joining](#joining-a-node)).
- A node has an LED and the BOOT button ([joining](#joining-a-node)): a node without a key asks to join by
  itself (the LED blinks), and holding BOOT for 5 s forgets Imp Nexus and starts joining again (the LED is on while
  BOOT is held).
- The same [portability rules](firmware.en.md#portability-across-boards) as for Imp Nexus.

### Node state

| State | When | Home screen |
|---|---|---|
| **current** | the last reading arrived in the expected time (the node may sleep between readings) | tile with values |
| **late** | no messages for N × its interval + 1 s (*No data after*, 2 by default; [warnings](#warnings)) | grey tile with a warning |
| **offline** | set by the user (*Warnings* → *Offline*): the node is switched off on purpose, also for a long time | no tile; grey with `offline` in *All nodes* |

- An offline node **stays paired** (node registry, key, `node_id`): after switching it on it does not need
  pairing again. Offline only turns off the warnings and the tile.
- When an offline node starts sending, it **returns to the current state automatically**, and the user gets a
  one-time notice ("Cellar is back online"). An offline node has no warnings and no `node_silent`; events
  `node_offline`, `node_online by=user` (set by hand) and `node_online by=messages` (it started sending).

### Node UUID

- Every node has its own UUID (`node_uuid`), used in communication with Imp Nexus.
- A node generates its UUID (version 4, random) at first start. It survives flashing new firmware; a new one
  is made only after a full flash erase.
- When a node joins an Imp Nexus ([joining a node](#joining-a-node)):
  - the node gives its `node_uuid`, and both sides agree on a key for signing the node's messages,
  - Imp Nexus assigns the node a short `node_id` (2 bytes).
- In normal communication a node uses the short `node_id` instead of the 16-byte UUID: with links that have
  small frames (e.g. BLE advertising: 31 bytes) and battery power, every byte means longer radio time.

### Node settings

- The node keeps in flash (the `settings` subsystem, keys `implab/node/...`): `format` (the layout version
  of the settings, 1 today), `uuid`, `join` (`node_id`, the key and the CRC-32 of the list of quantities),
  `counter` (the message counter, written ahead every 32), `cmd` (the counter of the last command taken) and
  `interval` (the interval set by Imp Nexus). The key never goes into the logs.
- Settings of a newer format (e.g. after going back to older firmware) are noted in the log, and the known
  settings are still used.
- Firmware with another list of quantities: the node forgets Imp Nexus by itself and asks to join again,
  instead of sending values Imp Nexus would name wrongly (in the log `the list of quantities changed since
  joining`). Forgetting the nexus (BOOT held for 5 s or the command `forget`) removes `join` and `cmd`, never
  `uuid`.

### Link to Imp Nexus (`ImpTalk`)

- No ESP-NOW or other protocols available from only one vendor.
- ImpTalk has one link: **BLE**. Readings go over extended advertising (a Service Data entry with the ImpTalk UUID
  and the message), joining over a short GATT connection ([BLE in brief](#ble-in-brief)).
- Node message format independent of the transport, every message **at most 51 B** (a LoRa SF12 frame),
  signed with HMAC-SHA256 cut to 8 B. The layout of every message byte by byte, the cryptography, joining and the
  test vectors: **[the ImpTalk specification](imptalk.en.md)**. Here is how Imp Lab uses it
  ([commands to a node](#commands-to-a-node), [ImpTalk in Imp Lab](#imptalk-in-imp-lab)).
- Every signed message has a **pair tag** (2 B) just before its signature: the start of an HMAC of the key
  agreed when joining, so every node–Imp Nexus pair has its own. The tag is public and **no protection** (the
  signature protects), it only tells whose a message is. Imp Nexus quietly passes over messages with another tag
  (e.g. nodes of a second Imp Nexus in range with the same `node_id`) and reports only suspicious messages with its
  own tag. The node likewise passes over commands of another Imp Nexus. Messages of another version, an unknown type or a wrong
  length are passed over quietly (whose they are is not known yet), and of a known type with wrong fields (e.g. older
  or newer firmware on the node) with one log line per node since the start ([ImpTalk](imptalk.en.md#7-behaviour-of-the-sides)).
- Node messages are signed with the key agreed when joining, independently of the link's own security.
  Without this, any device in range could inject readings.
- Imp Nexus accepts a message only with a valid signature and a counter higher than the last one (no replay
  of recorded messages). The node writes the counter ahead every 32 messages, so it never repeats a number after a
  restart.
- Messages refused by Imp Nexus:

  | Code | Severity | Text | When | What to do |
  |---|---|---|---|---|
  | E3901 | warning | bad signature from a node | a message with our tag and a wrong signature: changed, damaged or forged | once is usually interference; repeated: someone in range pretends to be a node, check the surroundings |
  | E3902 | warning | replayed message from a node | a correctly signed message older than the last one taken: recorded and played again | someone in range plays recorded messages again; the data is not taken |

  The event `node_refused E3901 node=3` (also in the security log) comes at most once an hour per node and
  code; the next one has `repeats=K`, the refusals not written since the last one (e.g. `repeats=56`), so a strange transmitter cannot fill the card or the log. The same
  message repeated by the node (BLE repeats it until the next) is normal and not reported.

#### BLE in brief

An introduction for those who have not worked with BLE before: what goes on in the air between a node and
Imp Nexus.

**Two ways to talk.** A BLE device (Bluetooth Low Energy, a 2.4 GHz radio that draws little current) can:

- **advertise**: send short packets of data to everyone in range, without a connection and without knowing who
  listens. Other devices **scan**, that is listen to those packets. All ImpTalk messages travel this way: a node
  sends its message, repeating it until Imp Nexus acknowledges it, and Imp Nexus sends its answers
  (acknowledgements and commands) for many nodes at once. BLE 5 has **extended advertising**: larger packets than
  the 31 B of older BLE, so an ImpTalk message fits in one.
- **connect**: two devices talk only to each other; one is the central side (*central*, here Imp Nexus), the other
  the peripheral (*peripheral*, the node). A connection is used only for joining, for a few seconds.

**An advertising packet** is a list of entries (*AD structures*): each has a length, a type and data. There are many
types, e.g. the device name or *Manufacturer Data* (data of a maker, with a company number given by the Bluetooth
SIG). ImpTalk uses **Service Data**: the entry starts with the UUID of a service (see below), and that service
decides the rest of the data. The ImpTalk entry:

```text
ImpTalk UUID (16 B) | length (1 B) | message | length (1 B) | message ...
```

A node always sends one message. Imp Nexus sends answers for several nodes in one entry; each node takes only the
message with its `node_id`. Imp Nexus's whole entry has at most 227 B of data, so the packet fits the 229 B a node
takes in by default (`CONFIG_BT_EXT_SCAN_BUF_SIZE`): that is 8 commands or 10 acknowledgements at once; an answer
that does not fit waits, and the node repeats its message.

**GATT** is the way to talk once connected: the peripheral has **services**, and in them **characteristics**,
single values to read or write. While joining, the node has the ImpTalk service with two characteristics: Imp Nexus
reads `JOIN_INFO` (the join information) and writes `JOIN_SET` (Imp Nexus's public key and the `node_id`), then
disconnects.

**A UUID** is a 128-bit identifier. In BLE every service and characteristic has its UUID, and devices recognise
each other by it, not by a name: both sides know it in advance from the specification.

- **Short UUIDs (16 bits)**, e.g. `0x180F` (battery), are given by the Bluetooth SIG in a register for its members.
- **Own services** get **a full 128-bit UUID drawn at random once** (a version 4 UUID, e.g. `uuidgen -r`), with no
  register: the number of possible values (2¹²²) is so large that no one else draws the same by chance. The value
  drawn is written into the code and the specification for good and **does not change with a build** or later; a
  change would be a change of the protocol (a new ImpTalk version).
- The characteristics of one service have the same UUID with another second group (as many services do, e.g. Nordic
  UART), so it shows they belong to it.
- The UUID is not secret and protects nothing: it only says "this is ImpTalk". The message signature protects.

| | UUID |
|---|---|
| ImpTalk service (also in the Service Data of every message) | `9d2c641c-0000-447b-a1c1-5e9bc690641c` |
| `JOIN_INFO` (read) | `9d2c641c-0001-447b-a1c1-5e9bc690641c` |
| `JOIN_SET` (write) | `9d2c641c-0002-447b-a1c1-5e9bc690641c` |

On the air the bytes of a UUID go in reverse order (*little endian*): `1c 64 90 c6 9b 5e c1 a1 7b 44 00 00 1c 64 2c 9d`.

**What everyone in range sees.** Advertising is open: any phone can receive it. That is why every ImpTalk message is
**signed** with the key of the node–Imp Nexus pair, and Imp Nexus takes only messages with a correct signature and a
new counter. Readings are not encrypted (they can be seen, but not forged or replayed). To see what a node and
Imp Nexus send, a BLE scanner app on a phone (e.g. nRF Connect) is enough: ImpTalk messages show as Service Data with
the ImpTalk service UUID.

#### ImpTalk in Imp Lab

Imp Lab implements ImpTalk version 1 ([specification](imptalk.en.md)); below is how Imp Lab works with it.

1. **Version and capabilities agreed when joining.**
   - The node introduces itself to Imp Nexus and gives in its join data the ImpTalk version and the **list of
     message types it can send** (e.g. 1 readings, 5 events, own types).
   - Imp Nexus keeps this in the node's register and accepts **only the declared types** from it; another type is
     passed over with one log line per node (`message type … it did not name when joining`).
   - The layout of the join information: [specification, joining](imptalk.en.md#5-joining); coded in `lib/imptalk`.
   - The texts of the node type's own codes (`E28xx`, `S08xx`, `E2950`–`E2999`) are not sent: they are in the node
     type's table ([codes](codes.en.md#8-own-codes-and-extensions)).
2. **Acknowledgement (type 6, Imp Nexus → node, 19 B)** after every readings message, events message and part of
   the node information, in the node's receive window.
   - It holds the counter of the message acknowledged, **the node's RSSI as Imp Nexus heard it** (1 B), the pair tag
     and the MAC.
   - It is **signed** like a command: otherwise someone in range could stop the retries with a fake acknowledgement.
   - It has no counter of its own: it fits only the node's current message, whose counter never comes again, so a
     recorded acknowledgement fits no later message, and the node writes nothing to flash.
   - A command sent in that window also means the last message was received; Imp Nexus then sends only the command.
   - Imp Nexus's answers (acknowledgements and commands) for several nodes go in **one** BLE advertisement, in one
     ImpTalk entry, a message per node ([BLE in brief](#ble-in-brief)); each node takes its own.
3. **Retries in the node.**
   - The node **stops sending** the message once it is acknowledged; without an acknowledgement it keeps sending it
     until the next one (BLE).
   - Without an answer the node listens again: at most **3 receive windows** with a random pause of 0.5–2 s.
     Imp Nexus answers again a repeat it hears once its answer is off the air: at most **3 times** per message
     (`IMPLAB_NODES_ACKS_MAX`), storing nothing twice. With no answer after 3 windows the node logs one warning (`no
     answer of Imp Nexus`) and one line when Imp Nexus answers again.
   - Events wait in the node's queue until they are acknowledged (point 4).
4. **Events message (type 5, node → Imp Nexus).** Events wait in the node's queue and go before the next
   readings, a critical one at once; every message is acknowledged.
   - Up to **4 entries** (code, **flags**, argument) with the message's **priority**, **at most 50 B**; layout:
     [specification, events](imptalk.en.md#65-events-type-5).
   - The **code** is an ordinary result code ([codes](architecture.en.md#error-and-command-codes)), also a node
     type's own code; the **argument** means what the code says (e.g. a reason, `repeats`, a temperature).
   - **A state with a beginning and an end** (e.g. too hot) is two entries with the same code; the end has the flag
     "the state has ended", as on Imp Nexus `node_error` and `node_error_cleared`.
   - Imp Nexus stores every entry as the event `node_event` (the end of a state: `node_event_cleared`) with the
     code in the `code` column and readable fields for the codes it knows, e.g.
     `node_event E2501 node=3 reason=watchdog`; a code Imp Nexus does not know (e.g. a node type's own code) has
     `arg=N`. So new node events need no change in Imp Nexus. An entry from a moment ago also has `age_s=N`.
   - **The golden rule:** every event with a code of kind 9 (`node_event E2950 …` from a node, but also any other
     event of Imp Nexus) goes to the security log, whatever the table of audit events says.
   - **Rule:** an event of a node type is an **own code** in type 5, not a new message type.
   - The node keeps the events in a queue (RAM, 8 places, `lib/node_events`) until they are acknowledged: the highest
     priority first, at most 4 entries of one priority in a message, the oldest first. With a full queue the oldest
     event of the lowest priority makes room, if it is not above the new one; critical ones are never pushed out.
     The queue is sent before every readings (after the node information) until it is empty or a message gets no
     answer; a critical event from the node type's application (`implab_node_event()`) goes at once.
5. **Node information (type 7, node → Imp Nexus).** After pairing, once both sides share a key, the node sends
   details about itself as an ordinary **signed and acknowledged** message: right after joining and **at every
   start**, so Imp Nexus knows the current firmware version also after the node was updated. The join information
   stays small (version, types, key, `node_uuid`, list of quantities), and the details are signed, which the join
   information is not.
   - Key–value fields, so new ones come without changing the layout: firmware version (4 B), the **node type code**
     ([node types](#node-types-and-their-names)), board, link, power (its kind and the battery voltage at start),
     **the readings interval**, an optional description (up to 64 characters), an optional build (the git identifier, up
     to 40 characters).
   - Everything about the node is in one place, so Imp Nexus no longer has to ask `ping` for the interval after
     joining. `ping` stays for the current state (e.g. the battery voltage now, the RSSI, the current error).
   - In parts of at most 31 B of data (every message at most 51 B, also over BLE, so the layout is the same for every
     link): all fields make one string, which the node cuts into parts with the part number and their count (at
     most 6), and Imp Nexus puts together in order. Every part is acknowledged; without an acknowledgement the whole
     is sent again before the next readings. A part out of order is refused, and Imp Nexus waits for part 0. The
     node `IL-TH1` sends 3 parts (about 80 B).
   - Texts: letters, digits, space and `_ . - / + ( ) %` (no comma or quote, as they go into CSV files); the type code
     by the [rules](#node-types-and-their-names). Imp Nexus refuses information that breaks these rules.
   - Imp Nexus keeps them in the node's register (flash, `implab/nodes/<id>i`), shows them in *Node info* and takes
     the readings interval from them. Another firmware version than before gives the audit event
     `node_firmware node=17 from=0.0.1 to=0.0.2`. A type code other than in the join request (not signed) or other
     than before is logged by Imp Nexus as a warning; the code from the information (signed) counts.
6. **Priorities.** Three levels: **normal** (readings, the link report), **high** (events, by default) and
   **critical**. The node sends from its queue in the order critical → high → normal.
7. **Link quality both ways.**
   - The node sends a **link report** (`S0301`, normal priority): Imp Nexus's RSSI at the node, the node's
     RSSI at Imp Nexus (from the acknowledgements), the messages sent and without an answer since the report before
     (the argument: 4 bytes in this order, counts at most 255). Imp Nexus stores
     `node_event S0301 node=3 up=-63 down=-60 sent=240 unacked=2` (`up`: the node's RSSI at Imp Nexus, `down`:
     Imp Nexus's RSSI at the node) and shows the last report in *Node info*.
   - The first report after Imp Nexus's first answer, then every `CONFIG_IMPLAB_NODE_LINK_REPORT_S`
     (3600 s by default) and at once when Imp Nexus's RSSI moves by more than 10 dB.
   - A report also goes after **240 messages** since the last one, so the counts are true: `sent` and
     `unacked` are one byte each (at most 255), and one round of sending before the readings adds at most 15
     messages (6 parts of the information, 8 events messages, the readings). With readings every 10 s a report goes
     about every 40 min instead of every hour. Only messages that wait for an answer are counted (readings, events,
     parts of the information; not the status). The RSSI are the values of the last answer, not averages. Several
     critical events between readings can in a rare case go above 255; the count is then cut to 255.
   - The node's measurement build
     `app/nodes/IL-TH1/link.conf` (in the **Build** list: *node IL-TH1, measurement: link every minute*, the Twister
     scenario `implab.node.IL-TH1.link`) sends it every 60 s, to check the link at a place.
8. **Node events** (sent by `lib/node`; `S02xx` and `S03xx`: the first digit of the kind is the area, as for
   errors):

   | Code | Severity | Text | When | Argument (field in Imp Nexus's event) |
   |---|---|---|---|---|
   | S0201 | info | node started | an ordinary start (power, button, software), at every start | the reason (`reason=power_on`, `reset_pin`, `software`, `unknown`, `other`) |
   | E2501 | error | node restart by the watchdog | the node's firmware hung | the reason (`reason=watchdog`) |
   | E2502 | error | node restart after a fault | a fault in the node's firmware | the reason (`reason=fault`) |
   | E2503 | warning | node restart on low voltage | the node's supply is too weak | the reason (`reason=brownout`) |
   | E2504 | warning | node too hot | the node's chip above `CONFIG_IMPLAB_NODE_TEMP_MAX_C` (75 °C by default, per board); the end 5 °C lower | the temperature in tenths of a degree (`temp=76.2`) |
   | E2202 | warning | node memory low | free RAM (the libc heap and the kernel heap together) below 3/4 of what it was after the first contact with Imp Nexus (a leak?); the end above 7/8; checked every minute | free bytes (`free=…`) |
   | E3103 | warning | node readings not acknowledged | 3 messages in a row without Imp Nexus's answer; the event waits in the queue and arrives once the link works again; at most once an hour | cases skipped (`repeats=K`) |
   | S0301 | info | node link report | the link report (point 7) | 4 bytes (`up`, `down`, `sent`, `unacked`) |

   Kind **25 (hardware and system)** in the node's area matches Imp Nexus's kind 45: restarts of Imp Nexus and of
   the nodes end the same way. The shared `lib/reset` reads the reason for both. On the ESP32 a start after flashing
   or from the monitor (a reset over USB) gives `unknown`, as `hwinfo` has no cause for it.

9. **Own message types of a node type (128–254) are reserved** for data in a format of one node type only (e.g. a
   GPS track, a series of measurements).
10. **Version and compatibility:** [specification, version and compatibility](imptalk.en.md#10-version-and-compatibility).

### Joining a node

- A node without a key sends a join request with its `node_uuid` and its **type code** (e.g. `IL-TH1`; the
  LED blinks). The user opens *Settings → Nodes → Add node* on Imp Nexus, or *Add node* in the nodes' section on *Home* of
  the local page (the same window and the same functions; on the page with the login, not in the setup mode), a 2 min
  window, and picks the node from the list: each entry has the type code in a large font, under it the `node_uuid` (as in the node's log at its start)
  and the signal strength. The type code in the request is not signed (there is no key yet), so it is only a label;
  the `node_uuid` shows which node it is. A request without a valid type code (other firmware on the node) is not
  listed. Imp Nexus connects to it briefly over BLE (GATT): it reads the join information (version, message types,
  the node's public key, `node_uuid` and list of quantities), and writes its own public key and the `node_id`. Both sides work out the same key (X25519 + HKDF-SHA256); the private keys are not
  kept.
- The list of quantities, e.g. `i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0`
  (sensor/quantity/decimals), gives the meaning of the numbers in the messages. At the first quantity of a sensor the
  node gives its type (`:AHT10`). The type comes from the node's configuration, because most sensors (e.g. the AHT10)
  cannot tell it themselves. Imp Nexus shows it in *Node info* and in the warnings and writes it to `NODES.CSV`; the
  data files keep only `i2c0-38`. The node keeps its CRC-32. When new
  firmware has another list, the node **asks to join again by itself** instead of sending values Imp Nexus would
  label with wrong names.
- Joining again with the same `node_uuid` keeps the `node_id` and the name. A forgotten node gets a new
  `node_id` when it joins again (numbers are never used again, so the data on the card stays unambiguous). A node can
  be forgotten in two ways:
  - **on Imp Nexus** (node screen, 🗑, two taps, PIN; or *Forget* in the node's view on the local page, with a question
    instead of the second tap and the login instead of the PIN): a node that sends gets the command `forget`, forgets
    Imp Nexus by itself and asks to join again; Imp Nexus removes it when it confirms. A node that is silent or does not
    answer after 10 tries is forgotten only on Imp Nexus (then BOOT still has to be held on the node; on the page:
    *Forget only on Imp Nexus*),
  - **on the node**: holding BOOT for 5 s (at any time while it runs, not during a reset: that starts the ESP32
    download mode), also without Imp Nexus, e.g. before moving the node to another Imp Nexus.

  The node's LED blinks while it waits to join, is on while BOOT is held, and is off when the node is joined.
- Imp Nexus takes `CONFIG_IMPLAB_NODES_MAX` nodes (8 by default). The registry is in flash; RAM holds only
  the latest data and the error state of each node.

### Join errors

When joining fails, *Add node* (on the screen and on the page) shows a code and a short text, e.g.
`⚠ E3201 node firmware not supported, update the node`, and Imp Nexus's log the same with the system error
code, e.g. `joining failed: E3201 node firmware not supported, update the node (-2)`. The node's data (keys,
`node_uuid`) never goes into this message.

| Code | Severity | Text | Cause | What to do |
|---|---|---|---|---|
| E3101 | error | node not reached, move it closer and try again | Imp Nexus did not connect to the node, or the connection was lost meanwhile (range, interference, the node switched off or restarting at that moment) | move the node closer to Imp Nexus, check its power and try again while the window is open; if it repeats close by, restart the node |
| E3201 | error | node firmware not supported, update the node | connected, but the node has no ImpTalk service of this version: firmware older than Imp Nexus's, or another device with the same kind of advertising | flash the node with firmware from the same Imp Lab version as Imp Nexus |
| E3202 | error | node sent invalid join data, update the node | the node sent invalid join data: incomplete, with another `node_uuid` than in its request, or a wrong list of quantities | flash current firmware; for an own node, check its list of quantities (format above) |
| E3203 | error | node did not take the nexus answer, try again | the node did not take Imp Nexus's answer (key and `node_id`) | try again; Imp Nexus may already have added the node: if it is in the list without readings, forget it and join again |
| E4000 | error | nexus error, try again | an Imp Nexus error while making the keys | try again; if it repeats, restart Imp Nexus |
| E4201 | error | nexus could not save, try again | Imp Nexus did not save the node to flash | try again; if it repeats, save Imp Nexus's log and report the problem |
| E4401 | error | no room for more nodes, forget one first | Imp Nexus already has `CONFIG_IMPLAB_NODES_MAX` nodes (8 by default) | forget an unused node (node screen, 🗑) or build Imp Nexus with a higher limit |

- After a failed join the node keeps asking to join, so tapping it in the list again is enough.

### Node errors

| Code | Severity | Text | When |
|---|---|---|---|
| E1101 | error | no sensor | the sensor did not start when the node started; lasts until the node restarts |
| E1201 | error | read error | the sensor stopped answering or sent damaged data; ends by itself |
| E1202 | error | out of range | a value outside what the sensor measures (AHT10: −40…85 °C, 0…100 %RH) |
| E2101 | warning | battery low | battery nodes (IL-TH1 is mains powered and does not send it); the values are still valid |

- An error is one more entry in the normal readings message, repeated in every message while it lasts. It is
  signed with the readings; no entry means no error ([error codes](architecture.en.md#error-and-command-codes)).
- Imp Nexus records the events `node_error E1201 node=1 sensor=i2c0-38` and `node_error_cleared E1201 node=1`
  only on a change. RAM holds the current error and the last one that ended (the whole history on the card).

### Commands to a node

- After each message the node listens for a moment (its *receive window*, `CONFIG_IMPLAB_NODE_RX_WINDOW_MS`,
  1 s by default). If Imp Nexus has a command for it, it sends it meanwhile in its own extended advertising
  (`CONFIG_IMPLAB_NODES_BLE_COMMAND_MS`, the same time). A command therefore arrives within one report interval at
  most; until then the screen shows "waiting for the next contact".
- Commands: `ping` (answered with a status), `set_interval` (2–3600 s, the node keeps it in flash), `forget`.
  The node answers every command at once with a *status* message: the result (a code: `S0000` or an error), firmware version, uptime, interval,
  power, battery voltage, Imp Nexus's RSSI, the current error.
- A command is signed with the node's key and carries Imp Nexus's counter kept in flash. The node takes it
  only with a higher counter; the same command again (a lost answer) is answered without doing it twice. Imp Nexus
  keeps one waiting command per node and repeats it at the node's next messages, at most 10 times.
- **Every command leaves a trace:** the event `node_cmd` when it is sent and always one event
  `node_cmd_result` with the result code, also on success ([codes](architecture.en.md#error-and-command-codes)).
  The code comes first in the event. *Node settings* and *Node info* show how the last command ended, e.g.
  `✓ set_interval done` or `⚠ set_interval E3402 invalid value for the node`; the node's and Imp Nexus's log have
  the same code.

  | Code | Severity | Event | Cause | What to do |
  |---|---|---|---|---|
  | S0000 | info | `node_cmd_result S0000 node=1 cmd=set_interval arg=60` | the node did the command (kept the interval in flash) | nothing |
  | E3101 | error | `E3101 ...` | the node did not answer after 10 tries (range, switched off, battery empty) | check the node and the range, send the command again |
  | E3401 | error | `E3401 ...` | the node does not know the command (older firmware) | flash the node with firmware of the same version as Imp Nexus |
  | E3402 | error | `E3402 ...` | the node did not take the value (e.g. an interval outside 2–3600 s) | send a valid value |
  | E3403 | warning | `E3403 ...` | a newer command was sent before the node answered and took its place | nothing; the newer command counts |
  | E2201 | error | `E2201 ...` | the node did not save the setting to flash | try again; if it repeats, save the node's log and report the problem |

  Events carry only the command's number argument; future commands with sensitive values never record them.
- Imp Nexus learns the node's interval from its answer; if it does not know it, it sends a ping once after
  start by itself. Screens: *Node info* (information only, the answer to the last command), *Node settings*: the tiles
  *Report interval* (the interval on the number keypad with the PIN), *Ping* and *Warnings* (the number of thresholds;
  orange when the node is offline), and below them the result of the last command. On the local page the node's view
  has the section *Node settings*: the saved *Report interval*, *Ping*, and *Edit*, which shows the field (2–3600 s,
  *Set*, *Cancel*); under them the command waiting or how the last one ended. Under it the section *Warnings*
  ([warnings](#warnings)), the same way: what is saved, and *Edit* for the fields.
- Message format: a command is 23 B, a status 40 B ([ImpTalk](#link-to-imp-nexus-imptalk)); both fit a LoRa frame.

### First node

- XIAO ESP32-C6 with an **AHT10** sensor on I2C (address 0x38, [wiring](hardware.en.md#node-il-th1)) and Zephyr's `aosong,dht20`
  driver (the AHT10 sends no CRC). Readings every `CONFIG_IMPLAB_NODE_SEND_S` (10 s by default): temperature,
  relative humidity, chip temperature and uptime.
- Another sensor is a change in devicetree (alias `implab-node-sensor`) and in the table of sensors in
  [`app/nodes/IL-TH1/src/main.c`](../app/nodes/IL-TH1/src/main.c) ([a new node type](firmware.en.md#a-new-node-type)).
- The node's log at start and at work:

  ```text
  <inf> implab_node: Imp Lab node 0.0.1 (build 0123456789ab-dirty)
  <inf> implab_node: node_uuid 41e0e09e-1c2d-4e5f-8a9b-0c1d2e3f4a5b
  <inf> implab_node: quantities: i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0
  <inf> implab_node: started: power_on (S0201)
  <inf> implab_node: node 3 (IL-TH1), listening 1000 ms after each message
  <inf> implab_sensors: sensor i2c0-38 (AHT10): temperature 21.37, relative_humidity 48.2
  <inf> implab_node: message 5281 sent (45 B); RSSI at the nexus -60, of the nexus here -63
  <inf> implab_node: command set_interval 30 from the nexus, RSSI -58: S0000 done
  ```

  A sensor's state is in the log at the first reading and at every change (working ↔ error, e.g.
  `sensor i2c0-38 (AHT10): error E1201`), not at every measurement.

## Warnings

- The user sets warnings **separately for each node**: node screen → ⚙ *Node settings* → *Warnings*, or the section
  *Warnings* in the node's view on the local page. The page first shows what is saved (*No data after*, *Offline*,
  each quantity's range or *off*); *Edit* shows the fields: *No data after*, *Offline* and a row per quantity with
  *min*, *max*, *+/-* and *delay s* (the same rules and checks; saved at once with *Save warnings*, a value not valid
  saves nothing and the message names it; *Cancel* leaves what is saved). The list
  comes from the node's sensors and quantities, so every node gets the warnings of what it measures. The settings are
  in Imp Nexus's flash.
- Kinds:
  - **no data**: after N missed messages (*No data after*, 1–10, 2 by default), that is after N × the interval + 1 s,
  - **range of a quantity** (*min* and *max*): only min, when the value falls below it; only max, when it goes above;
    both, when it leaves the range; none, no warning,
  - **hysteresis** (*+/-*): a warning "above 25.0" ends only below 24.5 (hysteresis 0.5), so a value moving around the
    threshold does not switch it on and off,
  - **delay** (*delay*, 0–3600 s): the condition must last that long, so a short spike does not alarm.
- The warning screen of a sensor first only shows the settings (no PIN). Touching a quantity opens editing of
  its four fields with the number keypad at the side (with the PIN); ✓ keeps the selected field. An empty min or max
  switches that threshold off; min must be below max.
- Warnings are checked **locally on Imp Nexus** at each reading of the node. They are shown by:
  - **the tile**: orange with a short text (`⚠ Temp >`, `⚠ Temp >, Hum <`),
  - **the status bar**: the `⚠ n` icon with the number of warnings, errors and nodes without data (orange, red with a
    sensor error); touching it opens the *Warnings* screen with all active warnings of all nodes, 7 per page,
  - **the local page's header**: the same `⚠ n` (orange, red with an error) opens the *Warnings* list, the same
    entries in the same order; a node's row opens the node, Imp Nexus's own *Settings*. Next to it *⚠ Set time* while
    the clock is not set, as on the screen's bar: it opens the settings' form. Both are read again every 2 s,
  - **the node screen**: the current warnings in full (`Temperature > max 25.0 °C, now 25.31 °C, since 12:30:01`) and
    the last one that ended (*Last warning*),
  - **Node info**: every warning set, with its values.
- The begin and end of a warning go to `EVENTS.CSV` (`warning E1401 node=1 q=temperature limit=max value=25.31`,
  `warning_cleared …`). In RAM Imp Nexus keeps only the last warning and the last error that ended for each node; the
  whole history is shown by `scripts/check-card.py <card> --node-history`.
- The history of a node's warnings and errors is shown by the [node history](#node-history) on the screen and on the local page, and on
  a computer by `scripts/check-card.py <card> --node-history`.
- Warnings **only inform**: they start nothing and end by themselves when the condition is gone (no
  acknowledging).

