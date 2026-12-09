# SD card format 1 — specification

> The files Imp Nexus writes to the SD card. The specification should be enough to read the data of a card
> in a computer, or to write a tool that reads it, without reading the code. How it works (when Imp Nexus writes,
> screens, the limit) is in [devices](devices.en.md#data-storage-on-the-sd-card), the codes in [codes](codes.en.md).
> An example card with every file: [`doc/card-example/`](card-example/IMPLAB/). Polski: [card.md](card.md).

## Contents

1. [Introduction](#1-introduction)
2. [The card and the files](#2-the-card-and-the-files)
3. [FORMAT.TXT and the format number](#3-formattxt-and-the-format-number)
4. [Common rules of the CSV files](#4-common-rules-of-the-csv-files)
5. [Data files](#5-data-files)
6. [CURRENT.TXT](#6-currenttxt)
7. [Events](#7-events)
8. [Node history](#8-node-history)
9. [Summaries](#9-summaries)
10. [Log](#10-log)
11. [What Imp Nexus deletes](#11-what-imp-nexus-deletes)
12. [Version and compatibility](#12-version-and-compatibility)
13. [Test vectors](#13-test-vectors)

## 1. Introduction

- The card is **the record of all data** of Imp Nexus: every value of every measurement, events, the node
  history and the log. Imp Nexus always writes to the card, also without a server. The data can be read after the
  card is taken out, in any spreadsheet and any programming language, without Imp Lab tools.
- The data, summary, event, node history and log files are **only appended to**: Imp Nexus corrects or
  reorders no line in them. The exceptions: an end cut by power loss ([4](#4-common-rules-of-the-csv-files)),
  `CURRENT.TXT`, which Imp Nexus overwrites ([6](#6-currenttxt)), and whole files from
  [11](#11-what-imp-nexus-deletes).
- Every data line has a **CRC**, so a damaged or cut line (power loss) is recognised.
- The card can be taken out at any moment and changed in a computer by anyone who has it. Imp Nexus treats
  its content as outside data: it checks every line it reads and keeps nothing on it that its work or security
  depends on (keys, PIN, passwords are only in flash).

## 2. The card and the files

- The card: **FAT32 with an MBR partition table**, or FAT32 without a partition table. GPT and exFAT are not
  supported.
- Imp Nexus **never formats the card** and deletes nothing but its own files of
  [11](#11-what-imp-nexus-deletes).
- Everything is in the folder `IMPLAB/` in the root of the card. Imp Nexus passes over other files and
  folders on the card.

```text
IMPLAB/
├── FORMAT.TXT               format of the files on the card (3)
├── EVENTS.CSV               events (7)
├── NODES.CSV                node history (8)
├── DATA/
│   ├── CURRENT.TXT          the current data file (6)
│   ├── 2026/
│   │   ├── 20261123.CSV     the data of one day (5)
│   │   └── 20261123.SUM     15 min summaries of that day (9)
│   └── 2000/
│       └── 20000101.CSV     data with uncertain time (5)
└── LOG/
    └── LOG0.LOG … LOG3.LOG  text log, LOG0 is the newest (10)
```

- Names of files and folders in upper case; they fit the 8.3 layout.

## 3. FORMAT.TXT and the format number

- `IMPLAB/FORMAT.TXT` has one line: `implab card format 1`, ended by CRLF. The number is the **format
  number** of the files on the card. This specification describes format **1**.
- An Imp Nexus of format *N* when a card is inserted:

  | On the card | What Imp Nexus does |
  |---|---|
  | no `IMPLAB/FORMAT.TXT` and no `IMPLAB/EVENTS.CSV` (a new card) | writes `FORMAT.TXT` with format *N* and starts writing |
  | format 1 to *N* | writes |
  | a format above *N* | **writes nothing**: event `card_newer` (`E4103`), the data stays untouched |
  | `FORMAT.TXT` not readable (another text, 0, empty) | as a format above |
  | no `FORMAT.TXT`, but an `EVENTS.CSV` (written by something else) | as a format above: the layout is unknown |

- An older firmware does not know the layout of a newer format, so it does not write to such a card, so as
  not to damage its data. The readings then wait in memory as without a card.

## 4. Common rules of the CSV files

They apply to the `.CSV` and `.SUM` files; `CURRENT.TXT` has its checksum the same way ([6](#6-currenttxt)).

- CSV (RFC 4180): a comma as the separator, the first line is the **header**, lines end with **CRLF**
  (`\r\n`). A reader also takes lines that end with LF only (a file changed in an editor).
- **ASCII** only, no quotes: no field holds a comma, a quote or a line end, so nothing is quoted. Numbers
  with a decimal **point**.
- **CRC:** the last field of a line is the CRC-32 (IEEE 802.3, as `zlib.crc32`) of all bytes of the line
  **before the comma** that precedes it, written as **8 lower-case hex digits**. The header has no CRC. A line with a
  wrong checksum or a wrong number of fields is damaged: a reader passes it over (and may report it), the rest of the
  file is valid.

  ```python
  head, _, crc = line.rpartition(",")
  ok = zlib.crc32(head.encode("ascii")) == int(crc, 16)
  ```

- **Time** in ISO 8601 to the second, local time with its offset from UTC: `2026-11-23T16:00:00+01:00`. The
  offset gives the moment without doubt, also in the hour that repeats when the clocks go back.
- **Flags** (`flags`): letters, an empty field = no flags. Today only `U`: **time uncertain**, the clock was
  not set and the time runs from `2000-01-01T00:00:00` at Imp Nexus's start. Such a time **has no offset**
  (`2000-01-01T00:00:05`). Other upper-case letters are flags of a newer firmware: a reader passes them over; a
  character other than an upper-case letter means a damaged line.
- **Names:**
  - sensor and quantity (`sensor`, `quantity`): `a-z 0-9 _ - .`, at most 23 characters (e.g. `i2c0-38`,
    `temperature`);
  - node name (`node_name`): ASCII letters and digits, space, `_ - .`, at most 20 characters, not starting with
    `= + - @` (a spreadsheet does not take it for a formula).
- **Values** in metric/SI units, written with the number of decimals given with the quantity (the list of
  quantities, [8](#8-node-history)): `12.57`, `81.4`, `600`, `-3.5`.
- A power loss or a card taken out while writing can leave a cut line or zeros at the end of a file. Before
  Imp Nexus appends to a file (data, `.SUM`, `EVENTS.CSV`, `NODES.CSV`), it cuts everything after the last line end
  (LF); a file without a full line is emptied and gets a new header. A reader passes such an end over as a
  damaged line.

## 5. Data files

- `IMPLAB/DATA/yyyy/yyyymmdd.CSV`: one file per day (local date), a folder per year. Readings with uncertain
  time (`U`) go to the file of their date, that is to the folder `2000`.
- **One line is one value.** All values of one measurement have the same `seq`.

  ```text
  seq,time,flags,node,node_name,sensor,quantity,value,crc
  2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,temperature,12.57,1bba2313
  2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,relative_humidity,81.4,8fdd9cf9
  ```

  | Field | Description |
  |---|---|
  | `seq` | number of the measurement, from 1, grows by 1 and **never repeats** on the card (also when the clock was set back) |
  | `time` | time of the measurement ([4](#4-common-rules-of-the-csv-files)) |
  | `flags` | `U` or empty |
  | `node` | `node_id`: 0 is Imp Nexus, nodes from 1; a number never goes to another node, also after it is forgotten |
  | `node_name` | the node's name when the line was written (by default `node-N`, Imp Nexus: `Imp Nexus`); a rename does not change `node` |
  | `sensor` | id of the sensor in the device, e.g. `i2c0-38` (bus and address), `sys` (the chip itself) |
  | `quantity` | name of the quantity, e.g. `temperature`, `relative_humidity`, `uptime` |
  | `value` | the value ([4](#4-common-rules-of-the-csv-files)) |
  | `crc` | CRC of the line |

- Imp Nexus's sensor `sys` every 10 min: `mcu_temperature` (°C), `uptime` (s), `heap_free`, `heap_peak`,
  `kheap_free`, `kheap_peak`, `lvgl_peak` (B), `sd_free_mb` (MB); each quantity only when the build has its feature
  (e.g. `lvgl_peak` with a display). Nodes send their own `sys` (e.g. `mcu_temperature`, `uptime`).
- What a pair `node` + `sensor` + `quantity` means (sensor type, number of decimals) is told by the node
  history ([8](#8-node-history)).

## 6. CURRENT.TXT

- `IMPLAB/DATA/CURRENT.TXT` names the file Imp Nexus writes to now: one line of the path relative to
  `DATA/`, the `seq` at the moment the file was chosen and a CRC as in CSV (no header):

  ```text
  2026/20261123.CSV,2,8c1b90f9
  ```

- Imp Nexus writes it every time it opens a data file for writing (start, card inserted, new day),
  **before** the first new line; its `seq` is the number the next measurement gets. At start the next `seq` is
  the larger of: the `seq` of `CURRENT.TXT` and the last valid `seq` of the file named plus 1. Without a valid
  `CURRENT.TXT` Imp Nexus looks at the ends of all data files.
- A reader of the data does not need this file: it helps Imp Nexus at start.

## 7. Events

- `IMPLAB/EVENTS.CSV`: short notes of what happened, one file per card.

  ```text
  time,flags,event,code,detail,crc
  2026-11-23T16:05:12+01:00,,pin_wrong,E6901,attempt=1 by=web ip=192.168.0.23,8ad31308
  ```

  | Field | Description |
  |---|---|
  | `time`, `flags` | as in the data ([4](#4-common-rules-of-the-csv-files)) |
  | `event` | the name of the event (table below): `a-z _` |
  | `code` | the result code, a letter and 4 digits ([codes](codes.en.md)); `S0000` when the event is not an error |
  | `detail` | fields `name=value` separated by a space, at most 63 characters; may be empty; never the code |
  | `crc` | CRC of the line |

- `detail` has only the characters `a-z A-Z 0-9`, space and `_ . = : / -`. A field name means the same
  everywhere (`node` is the `node_id`, `count` how many items, `devices` how many now, `repeats` how many times the
  same thing was not written since the previous line, at most once an hour). A reader passes over fields it does not
  know.
- Events hold **no sensitive data**: no PIN, passwords, keys, Wi-Fi network name or MAC addresses. The fact is
  written ("wrong PIN"), never the data.
- The column *Log* marks events written also to the **security log** in flash ([security](security.en.md));
  every event with a code of kind 9 belongs to them too.

| Event | Code | `detail` | Log |
|---|---|---|---|
| `boot` | `S0000`; a restart by the watchdog `E4501`, after a fault `E4502`, on low voltage `E4503` | `reset=` reason (`power_on`, `reset_pin`, `software`, `watchdog`, `fault`, `brownout`, `unknown`, `other`), `fw=` version, `build=` output of `git describe --always --dirty --abbrev=12` (e.g. `0123456789ab`, `0.1.0`, `0.1.0-3-g0123456789ab-dirty`) | ✓ |
| `time_set` | `S0000` | `by=user uptime=` s since start (the screen); `by=web ip=… uptime=` s (the local page); `by=sntp uptime=` s (the clock was not set) or `by=sntp diff_s=` correction in s | ✓ |
| `card_inserted` | `S0000` | `size_mb=` | ✓ |
| `card_removed` | `S0000` | — | ✓ |
| `card_unreadable` | `E4102` | `size_mb=` | |
| `card_newer` | `E4103` | `size_mb=` (written to the next card Imp Nexus can write to) | ✓ |
| `card_failed` | `E4101` | `size_mb=` (written to the next card Imp Nexus can write to) | |
| `data_warning`, `data_critical` | `E4104`, `E4105` | `used_pct=` | |
| `data_deleted` | `E4106` | `file=` path relative to `IMPLAB/`, e.g. `DATA/2025/20251123.CSV` | |
| `values_lost` | `E4107` | `count=` values lost | |
| `setting_changed` | `S0000` | `setting=` name of the setting, never its value; `node=` for a node's setting | ✓ |
| `settings_newer` | `E4202` | `format=` | ✓ |
| `pin_set`, `pin_removed` | `S0901`, `S0902` | — | ✓ |
| `pin_wrong` | `E6901` | `attempt=` attempt since the last right PIN; from the local page `by=web ip=` | ✓ |
| `pin_locked` | `E6902` | `wait=` s; from the local page `by=web ip=` | ✓ |
| `wifi_connected` | `S0000` | `ip=` Imp Nexus's address in the local network | |
| `wifi_lost` | `E6105` | — | |
| `wifi_failed` | `E6101`–`E6104` (the reason) | — | |
| `wifi_ap_started` | `S0000` | — | ✓ |
| `wifi_ap_joined` | `S0000` | `devices=`, `repeats=` | ✓ |
| `wifi_ap_left` | `S0000` | `devices=` | |
| `node_joined` | `S0905` | `node=`, `again=` 1 when the node was known | ✓ |
| `node_removed` | `S0906` | `node=` | ✓ |
| `node_error`, `node_error_cleared` | the sensor's error code, e.g. `E1201` (the same at the beginning and the end) | `node=`, at the beginning `sensor=` | |
| `node_cmd` | `S0000` | `node=`, `cmd=` (`ping`, `set_interval`, `forget`), `arg=` | |
| `node_cmd_result` | the result of the command ([codes](codes.en.md#74-link-node--imp-nexus-e3)) | `node=`, `cmd=`, `arg=` | |
| `node_refused` | `E3901`, `E3902` | `node=`, `repeats=` | ✓ |
| `node_silent` | `E3102` | `node=`, `quiet_s=` | |
| `node_back` | `S0000` | `node=` | |
| `node_firmware` | `S0000` | `node=`, `from=`, `to=` versions `a.b.c` | ✓ |
| `node_event`, `node_event_cleared` | the code the node sent (the same at the beginning and the end of a state) | `node=` and fields by the code (below); `age_s=` when the event was earlier than its receipt | |
| `warning`, `warning_cleared` | `E1401` above the maximum, `E1402` below the minimum | `node=`, `q=` quantity, `limit=max` or `limit=min`, at the beginning `value=` | |
| `node_offline` | `S0000` | `node=` | |
| `node_online` | `S0000` | `node=`, `by=user` or `by=messages` | |
| `web_certificate` | `S0904` | — | ✓ |
| `web_enabled` | `S0000`, without a PIN `E6904` | `auth=pin` or `auth=none` | ✓ |
| `web_disabled` | `S0000` | — | ✓ |
| `web_login` | `S0903` | `ip=` | ✓ |
| `web_logout` | `S0000` | `by=` (`user`, `screen`, `timeout`, `pin`, `replaced`) | ✓ |
| `web_busy` | `E6903` | `ip=` | ✓ |
| `web_download` | `S0000` | `file=` path relative to `IMPLAB/`, e.g. `EVENTS.CSV`, `DATA/2026/20261123.CSV` | ✓ |
| `setup_started` | `S0000` | `by=boot` (BOOT held for 5 s, Imp Nexus without a screen) | ✓ |
| `setup_ended` | `S0000` | `reason=saved` (*Finish* on the page) or `reason=timeout` | ✓ |

The fields of `node_event` by the code: `S0201`, `E2501`–`E2503` `reason=` (as `reset=` of `boot`); `S0301` `up=
down=` (RSSI in dBm) `sent= unacked=`; `E3103` `repeats=`; `E2504` `temp=` (°C); `E2202` `free=` (B); another code
`arg=` (the number of the message).

- New events and new fields may come without a change of the format ([12](#12-version-and-compatibility)); a
  reader passes over an event it does not know, but may show its code.

## 8. Node history

- `IMPLAB/NODES.CSV` joins the `node` of the data to its node: its `node_uuid`, type, names over time and list
  of quantities. The file is only appended to; **the last line of a node counts**.

  ```text
  time,flags,event,node,node_uuid,node_type,node_name,quantities,crc
  2026-11-23T16:00:04+01:00,,joined,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,node-1,i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0,9576edf8
  2026-11-23T16:01:30+01:00,,renamed,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,Cellar,,4241ec4b
  ```

  | Field | Description |
  |---|---|
  | `event` | `joined` a join, `renamed` a rename, `forgotten` forgotten, `known` the state of a node (below) |
  | `node` | `node_id` |
  | `node_uuid` | UUID of the node, 36 characters, lower case ([ImpTalk](imptalk.en.md#5-joining)) |
  | `node_type` | the node type code, e.g. `IL-TH1` ([ImpTalk](imptalk.en.md#5-joining)); empty when Imp Nexus does not know it |
  | `node_name` | the node's name ([4](#4-common-rules-of-the-csv-files)) |
  | `quantities` | the list of quantities in `joined` and `known`, empty in the others |

- **The list of quantities:** items separated by `;`, each `sensor/quantity/decimals`. At the first quantity
  of a sensor its type may follow a colon: `i2c0-38:AHT10/temperature/2`. The order is the numbers of the quantities
  in ImpTalk messages.
- `known`: lines with the state of all nodes when the file is new or some lines were lost (long without a
  card), and when the node's signed information names another type code than its join request (then the code of
  `known` counts).
- After `forgotten` the number `node` never goes to another node. The same node joined again before it is
  forgotten keeps its `node` (a `joined` line, event `node_joined again=1`).

## 9. Summaries

- `IMPLAB/DATA/yyyy/yyyymmdd.SUM` next to the file of the day: for each quantity of each node (and Imp Nexus)
  the number of values, minimum, maximum and average of every **15 min**, for the 24 h and 7 d charts. The data file
  always has every value; the summaries are an overview.

  ```text
  time,node,sensor,quantity,count,min,max,avg,crc
  2026-11-23T16:00:00+01:00,1,i2c0-38,temperature,2,12.57,12.61,12.59,df642a9d
  ```

  | Field | Description |
  |---|---|
  | `time` | the start of the 15 min (`:00`, `:15`, `:30`, `:45`) |
  | `node`, `sensor`, `quantity` | as in the data |
  | `count` | number of values, from 1 |
  | `min`, `max`, `avg` | with the same number of decimals as the values; `avg` rounded, a half away from zero |

- Values with uncertain time have no summaries (the folder `2000` has no `.SUM` files).
- A late value (a node's reading with its age) whose window is already written counts in the window being
  counted.
- Imp Nexus counts at most 40 quantities at the same time (firmware setting
  `CONFIG_IMPLAB_STORAGE_SUMMARY_CELLS`). The rest have no summaries in that window; the data file has them all.
- The window being counted is written in parts (every 5 min and when the card is closed), so **one window
  may have several lines**. A reader joins them: adds up `count`, takes the lowest `min` and the highest `max`, and
  works out `avg` as the average weighted by `count`.
- After a power loss or a card taken out, `.SUM` may lack up to 5 min of the last window; the data file has every
  value.

## 10. Log

- `IMPLAB/LOG/LOG0.LOG` … `LOG3.LOG`: Imp Nexus's text log for diagnosis, `LOG0` is the newest. Above 1 MB
  the files move up by one number and the oldest is deleted (the number and size of the files are firmware
  settings).
- A line starts with the time since start `[hh:mm:ss.mmm]`, and once the clock is set with the date
  `[2026-11-23T16:00:07.123+01:00]`. Text lost without a card is replaced by a line `[N B of log lost]`.
- The content of the log is text for people, **not a format**: it may change in every version. Tools read
  `EVENTS.CSV`, not the log. The log holds no sensitive data, as the events.

## 11. What Imp Nexus deletes

- **The data limit** (by default the whole card minus a 64 MB reserve, and on a card smaller than the reserve:
  half the card) counts only the files of `DATA/` (`.CSV` and `.SUM`); the log, `EVENTS.CSV` and `NODES.CSV` do
  not count.
- Above the limit, and also while the card has less free space than the reserve (e.g. taken by other files),
  Imp Nexus deletes **the oldest daily files** one at a time: first the `.CSV`, then the `.SUM` of that day, each with
  its own `data_deleted` event. The folder `2000` goes last, the files of the current day (`.CSV` and `.SUM`)
  never. An empty year folder goes with its last file.
- The log files at rotation ([10](#10-log)).
- Nothing else: `EVENTS.CSV`, `NODES.CSV`, `FORMAT.TXT` and the files outside `IMPLAB/` stay.

## 12. Version and compatibility

- The format number grows **only when an older firmware would read the card wrong**: another column, another
  meaning of a field, another name or layout of files. Compatible extensions do not change it: a new event, a new
  field in `detail`, a new flag, a new file or folder in `IMPLAB/`, a new code.
- A reader passes over what it does not know: events, `detail` fields, flags, files. It does not pass over a
  format number higher than it knows: then it should not assume the layout of this specification.
- Format 1 is the format released with Imp Lab 0.1.0.

## 13. Test vectors

- [`doc/card-example/IMPLAB/`](card-example/IMPLAB/) is an example card: a start without the time set,
  setting the time, joining the node IL-TH1, renaming it, readings, a wrong PIN, a command and a sensor error. The
  files have CRLF line ends and checksums worked out independently of the firmware (`zlib.crc32`).
  [`scripts/check-card.py`](../scripts/check-card.py) checks them:

  ```sh
  python3 scripts/check-card.py doc/card-example
  ```

- The firmware's tests write the same lines from fixed data and compare them byte for byte
  (`tests/lib/storage`, `tests/lib/events`, `tests/lib/nodes`, `test_card_vectors`), so the description, the example
  and the firmware agree.

`IMPLAB/FORMAT.TXT`

```text
implab card format 1
```

`IMPLAB/DATA/CURRENT.TXT`

```text
2026/20261123.CSV,2,8c1b90f9
```

`IMPLAB/DATA/2000/20000101.CSV`

```text
seq,time,flags,node,node_name,sensor,quantity,value,crc
1,2000-01-01T00:00:05,U,0,Imp Nexus,sys,mcu_temperature,38.9,ba6d09db
1,2000-01-01T00:00:05,U,0,Imp Nexus,sys,uptime,5,0ff0765c
```

`IMPLAB/DATA/2026/20261123.CSV`

```text
seq,time,flags,node,node_name,sensor,quantity,value,crc
2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,temperature,12.57,1bba2313
2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,relative_humidity,81.4,8fdd9cf9
3,2026-11-23T16:02:10+01:00,,1,Cellar,i2c0-38,temperature,12.61,c74f36be
3,2026-11-23T16:02:10+01:00,,1,Cellar,i2c0-38,relative_humidity,81.2,f0fd07ee
4,2026-11-23T16:10:00+01:00,,0,Imp Nexus,sys,mcu_temperature,41.3,0a3aca41
4,2026-11-23T16:10:00+01:00,,0,Imp Nexus,sys,uptime,600,c9731e6d
```

`IMPLAB/DATA/2026/20261123.SUM`

```text
time,node,sensor,quantity,count,min,max,avg,crc
2026-11-23T16:00:00+01:00,1,i2c0-38,temperature,2,12.57,12.61,12.59,df642a9d
2026-11-23T16:00:00+01:00,1,i2c0-38,relative_humidity,2,81.2,81.4,81.3,d4769a85
2026-11-23T16:00:00+01:00,0,sys,mcu_temperature,1,41.3,41.3,41.3,4099ee0e
2026-11-23T16:00:00+01:00,0,sys,uptime,1,600,600,600,8f0a0bd3
```

`IMPLAB/EVENTS.CSV`

```text
time,flags,event,code,detail,crc
2000-01-01T00:00:00,U,boot,S0000,reset=power_on fw=0.1.0 build=0123456789ab,6c8f7119
2000-01-01T00:00:02,U,card_inserted,S0000,size_mb=7580,aa75cfd3
2026-11-23T15:59:50+01:00,,time_set,S0000,by=user uptime=12,fd6e787a
2026-11-23T16:00:04+01:00,,node_joined,S0905,node=1 again=0,c526c8d7
2026-11-23T16:00:05+01:00,,node_event,S0201,node=1 reason=power_on,707c00ec
2026-11-23T16:05:12+01:00,,pin_wrong,E6901,attempt=1 by=web ip=192.168.0.23,8ad31308
2026-11-23T16:06:00+01:00,,node_cmd,S0000,node=1 cmd=set_interval arg=60,8e4e1a3f
2026-11-23T16:06:10+01:00,,node_cmd_result,S0000,node=1 cmd=set_interval arg=60,b9f43877
2026-11-23T16:07:20+01:00,,node_error,E1201,node=1 sensor=i2c0-38,953b8f7c
2026-11-23T16:08:20+01:00,,node_error_cleared,E1201,node=1,00fedff0
```

`IMPLAB/NODES.CSV`

```text
time,flags,event,node,node_uuid,node_type,node_name,quantities,crc
2026-11-23T16:00:04+01:00,,joined,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,node-1,i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0,9576edf8
2026-11-23T16:01:30+01:00,,renamed,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,Cellar,,4241ec4b
```
