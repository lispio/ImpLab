# Result codes v1 — specification

> The result, error and event codes of Imp Lab: one code for one result on Imp Nexus's screen, in the log, in the
> events on the card, in ImpTalk messages and on the server. The specification should be enough for another
> implementation (a node, a server, a tool for the card) to understand and show the codes the same way. The list of
> codes in the firmware: [`include/implab/errors.h`](../include/implab/errors.h); the tables below are checked
> against it by [`scripts/check-codes.py`](../scripts/check-codes.py). Polski: [codes.md](codes.md).

## Contents

1. [The layout of a code](#1-the-layout-of-a-code)
2. [Areas and kinds](#2-areas-and-kinds)
3. [Security: kind 9](#3-security-kind-9)
4. [Weight](#4-weight)
5. [The text of a code](#5-the-text-of-a-code)
6. [An unknown code](#6-an-unknown-code)
7. [List of codes](#7-list-of-codes)
8. [Own codes and extensions](#8-own-codes-and-extensions)
9. [Version and compatibility](#9-version-and-compatibility)

## 1. The layout of a code

- A code is **a number 0–9999**. In text (screen, log, files on the card) it is written as **a letter and 4
  digits**: `S` for a success (a number below 1000), `E` for an error (1000 and up). The letter follows from the
  number, so messages (ImpTalk, ImpSync) carry only the number (`u16`): `0` is `S0000`, `3402` is `E3402`.

  ```text
  E 1 2 01                                    S 0 0 00
    │ │ └── the case (01)                       │ │ └── the case (00 = general)
    │ └──── the kind in the area (2 = reading)  │ └──── the kind (0 = done)
    └────── the area (1 = sensor)               └────── area 0 = success
  ```

- The digits from the left: the **area** (what it is about), the **kind** (the cause, or the kind of
  success) and two digits of the **case**. Case `00` is the general code of its kind (`E1200` "some sensor reading
  error").
- `S0000` (0) means "done" and also "no error": the result of a command that worked, an event without an
  error, no current sensor error.
- In a database: `code = 0` done, `code < 1000` success, `code >= 1000` error; the area `code / 1000`, the
  kind `(code / 100) % 10`.
- A code carries no data. The details (node number, value, number of attempts) are next to the code, e.g. in
  the `detail` column of an event ([card format](card.en.md)) or in the argument of an ImpTalk message
  ([ImpTalk](imptalk.en.md#65-events-type-5)). Sensitive data (PIN, password, key) is nowhere: the code says
  "wrong PIN", never which.

## 2. Areas and kinds

| Area | What it is about | Kinds |
|---|---|---|
| S0xxx | success | the kind is the area the success is about, as for errors: 0 done, 2 node, 3 link node ↔ Imp Nexus, 8 own results of a node type, 9 security; the rest reserved |
| E1xxx | sensor | 1 not available, 2 reading, 3 calibration and settings, 4 thresholds of the user |
| E2xxx | the node itself | 1 power, 2 memory and settings, 3 firmware, 4 configuration, 5 hardware and system, 8 own codes of a node type, 9 security |
| E3xxx | link node ↔ Imp Nexus (ImpTalk) | 1 radio and range, 2 joining, 4 commands, 9 security |
| E4xxx | Imp Nexus itself | 1 SD card, 2 memory and settings, 3 time, 4 limits, 5 hardware and system |
| E5xxx | link Imp Nexus ↔ server (ImpSync) | 1 network, 2 TLS and certificate, 3 pairing, 4 protocol, 5 server commands, 9 security |
| E6xxx | Imp Nexus ↔ local network and user | 1 Wi-Fi, 2 Imp Nexus's own network, 3 local page, 9 security (PIN) |
| E7xxx, E8xxx | reserved for future areas | — |
| E9xxx | extensions from outside the project ([8](#8-own-codes-and-extensions)) | any, but 9 always security |

- Kind 5 of the node (hardware and system) matches kind 5 of Imp Nexus: restarts have the same end of the
  code (`E2501` node, `E4501` Imp Nexus: watchdog).
- The kinds of success `S0001`–`S0999` are also for the steps of longer operations: e.g. for an update one
  code for the transfer and one for the installation, and an error code only at the step that failed.
- Codes get numbers when they are needed. A kind without codes in the [list](#7-list-of-codes) is reserved
  for its purpose.

## 3. Security: kind 9

- **The golden rule:** kind 9 always and only means **security**, in every area, on Imp Nexus and on the
  nodes, in `E` codes (errors and suspicious behaviour: a wrong PIN, a lockout, a bad signature, a replayed message)
  and `S` codes (successful actions about security: a PIN set, a login, a new node key), also in the own codes of
  node types and in extensions. Kinds 1–8 never mean security.

  ```text
  E 3 9 01
    │ │ └── the case
    │ └──── kind 9 = security (the same in every area)
    └────── area 3 = link node ↔ Imp Nexus
  ```

- A security code is recognised from the number alone, also an unknown one: `code > 0` and
  `(code / 100) % 10 = 9`. The area tells where it happened.
- Imp Nexus writes every event with a code of kind 9 also to the **security log** in flash
  ([security](security.en.md)), so removing the card does not remove it.

## 4. Weight

- Every code has a **weight** in the [list](#7-list-of-codes): **info**, **warning** or **error**. `S` codes
  always have the weight info, `E` codes warning or error:
  - **warning**: something is not as usual, but the data is valid or the state goes away by itself (a weak signal,
    data cut at the limit, a single wrong PIN);
  - **error**: data is lost, or nothing gets better without the user (no sensor, a card not readable, a failed
    joining).
- The weight does not change the code and is not sent: the receiver takes it from this list. **An unknown
  code has the weight error**, so a new problem is not missed.
- The weights are set **only in this specification**: the firmware does not know or use them, and
  `check-codes.py` only checks that they fit the letter and are the same in both languages. They are for the server
  and other implementations.
- Security codes (`Ex9xx`) have at least the weight **warning**; dangerous ones (a lockout) **error**.

## 5. The text of a code

- What matters most is the **code**: always shown in full and **first**, e.g. `⚠ E3402 invalid value for the
  node`. The text is a short hint in English: at most **48 characters**, ASCII, no data of a device. Where room is
  short the text may be cut, the code never.
- The texts in the [list](#7-list-of-codes) are exactly the ones of the firmware. Another implementation may
  show its own texts (e.g. in another language), but the code must be the same.

## 6. An unknown code

- A code an implementation does not know (e.g. from a newer firmware) is shown with the text of its kind,
  and when the kind has no text, of its area. An unknown code is stored as it is, without interpreting it. The
  texts are tried in order:
  1. kind 9 (security): `security done` for `S09xx`, `security alert` for `Ex9xx`;
  2. the text of the kind from the table below;
  3. the text of the area from the table below;
  4. `error`.

| Kind | Text |
|---|---|
| S02xx | `node result` |
| S03xx | `link result` |
| S08xx | `node-specific result` |
| E11xx | `sensor not available` |
| E12xx | `sensor reading error` |
| E13xx | `sensor settings error` |
| E14xx | `user threshold` |
| E21xx | `node power error` |
| E22xx | `node memory error` |
| E23xx | `node firmware error` |
| E24xx | `node configuration error` |
| E25xx | `node system error` |
| E28xx | `node-specific error` |
| E31xx | `node not reached` |
| E32xx | `joining error` |
| E34xx | `node command error` |
| E41xx | `SD card error` |
| E42xx | `nexus memory error` |
| E43xx | `nexus time error` |
| E44xx | `nexus limit reached` |
| E45xx | `nexus system error` |
| E61xx | `Wi-Fi error` |

| Area | Text |
|---|---|
| S0xxx | `done` |
| E1xxx | `sensor error` |
| E2xxx | `node error` |
| E3xxx | `node link error` |
| E4xxx | `nexus error` |
| E5xxx | `server link error` |
| E6xxx | `local network error` |
| E9xxx | `extension error` |

Example: `E1250` (unknown) is `E1250 sensor reading error`, `E2950` is `E2950 security alert`, `E7001` is
`E7001 error`.

## 7. List of codes

The column *Where* tells who reports the code: Imp Nexus or a node (then the code comes in an ImpTalk message).
Events on the card with these codes: [card format](card.en.md#7-events).

### 7.1 Success (S)

| Code | Weight | Text | Where | Meaning |
|---|---|---|---|---|
| S0000 | info | `done` | M, N | done; no error |
| S0201 | info | `node started` | N | an ordinary start of a node (power, button, software); argument: the reason of the start |
| S0301 | info | `node link report` | N | the node's report of its link: RSSI both ways, messages sent and without an answer |
| S0901 | info | `PIN set` | M | a PIN set or changed (never the digits) |
| S0902 | info | `PIN removed` | M | the PIN removed |
| S0903 | info | `logged in` | M | a login to the local page |
| S0904 | info | `new certificate` | M | a new key and certificate of the local page (a new fingerprint) |
| S0905 | info | `node joined` | M | a node joined: a new key of the pair |
| S0906 | info | `node removed` | M | a node forgotten: its key removed |

### 7.2 Sensor (E1)

| Code | Weight | Text | Where | Meaning | What to do |
|---|---|---|---|---|---|
| E1101 | error | `no sensor` | node | the sensor did not start at start-up; lasts until a restart | check the sensor's wiring and restart the device |
| E1201 | error | `read error` | node | the sensor stopped answering or sent damaged data; goes away by itself | when it lasts, check the sensor's wires and supply |
| E1202 | error | `out of range` | node | a value outside the sensor's range | check the sensor's working conditions; when impossible, replace the sensor |
| E1401 | warning | `above the maximum set` | Imp Nexus | a reading above the maximum the user set | as the threshold is meant for |
| E1402 | warning | `below the minimum set` | Imp Nexus | a reading below the minimum the user set | as the threshold is meant for |

### 7.3 Node (E2)

| Code | Weight | Text | Where | Meaning | What to do |
|---|---|---|---|---|---|
| E2101 | warning | `battery low` | node | the node's battery is low (IL-TH1 runs on mains and does not send it); the values are still valid | replace or charge the battery |
| E2201 | error | `node could not save the setting` | node | the node did not save a setting to its flash | try again; when it repeats, save the node's log and report the problem |
| E2202 | warning | `node memory low` | node | the node's free RAM well below its usual (a leak?); beginning and end | save the node's log and report the problem; restarting the node helps for now |
| E2501 | error | `node restart by the watchdog` | node | the node restarted by its watchdog: the firmware hung | save the node's log and report the problem |
| E2502 | error | `node restart after a fault` | node | the node restarted after a fault of its firmware | save the node's log and report the problem |
| E2503 | warning | `node restart on low voltage` | node | the node restarted on too low supply voltage | check the power supply, the cable or the battery |
| E2504 | warning | `node too hot` | node | the node's chip above its safe temperature; beginning and end; argument: the temperature | move the node to a cooler place |

### 7.4 Link node ↔ Imp Nexus (E3)

| Code | Weight | Text | Where | Meaning | What to do |
|---|---|---|---|---|---|
| E3101 | error | `node not reached, move it closer and try again` | Imp Nexus | no connection to the node, or it was lost (joining, a command without an answer after 10 attempts) | move the node closer, check its power, try again |
| E3102 | error | `node silent` | Imp Nexus | no messages from the node for longer than its silent time: no data comes | check the node's power and range |
| E3103 | warning | `node readings not acknowledged` | node | 3 messages of the node in a row without an answer of Imp Nexus; the code waits in the node's queue and arrives when the link works again, at most once an hour | check the range and interference; when it repeats, report the problem |
| E3201 | error | `node firmware not supported, update the node` | Imp Nexus | the node has no ImpTalk service of this version | flash a firmware compatible with Imp Nexus to the node |
| E3202 | error | `node sent invalid join data, update the node` | Imp Nexus | join data not complete, with another `node_uuid` than in the request, or with a wrong list of quantities | flash the current firmware; for an own node check its list of quantities |
| E3203 | error | `node did not take the nexus answer, try again` | Imp Nexus | the node did not take Imp Nexus's answer (the key and `node_id`) | try again; if the node is on the list without readings, forget it and join it again |
| E3401 | error | `command not supported by the node` | node | the node does not know the command (an older firmware) | flash a firmware compatible with Imp Nexus to the node |
| E3402 | error | `invalid value for the node` | node | the node did not take the value of the command (e.g. an interval out of range) | send a valid value |
| E3403 | warning | `replaced by a newer command` | Imp Nexus | a newer command took its place before the node answered | nothing; the newer command counts |
| E3901 | warning | `bad signature from a node` | Imp Nexus | a message with the pair's tag and a wrong signature: changed, damaged or forged | once is usually interference; repeated: someone in range pretends to be the node |
| E3902 | warning | `replayed message from a node` | Imp Nexus | a properly signed message older than the last one taken: recorded and played again | someone in range plays recorded messages; check the surroundings |

### 7.5 Imp Nexus (E4)

| Code | Weight | Text | Where | Meaning | What to do |
|---|---|---|---|---|---|
| E4000 | error | `nexus error, try again` | Imp Nexus | an Imp Nexus error without its own code (e.g. making keys) | try again; when it repeats, restart Imp Nexus |
| E4101 | error | `card cannot be written` | Imp Nexus | the card is in the slot but cannot be written (e.g. a worn-out card that became read-only); Imp Nexus leaves it alone until it is taken out, the readings wait in RAM | take the card out and insert it again; when it repeats, copy the data in a computer and replace the card |
| E4102 | error | `card not readable` | Imp Nexus | a card without a FAT32 file system (e.g. exFAT, GPT), or it did not start properly | insert the card again; check it in a computer (FAT32), do not format a card with data |
| E4103 | error | `card of a newer format, not written` | Imp Nexus | a card of a newer or unknown format ([card format](card.en.md#3-formattxt-and-the-format-number)); nothing is written | insert another card or flash a newer firmware; the data on the card stays untouched |
| E4104 | warning | `data at 80 % of the limit` | Imp Nexus | the data takes 80% of the limit | export the data or get a bigger card ready |
| E4105 | error | `data at 90 % of the limit` | Imp Nexus | the data takes 90% of the limit; soon the oldest will be deleted | export the data |
| E4106 | warning | `oldest data deleted at the limit` | Imp Nexus | at the limit, or without the free reserve, the oldest file of a day was deleted (`.CSV` or `.SUM`) | export the data if it should stay |
| E4107 | error | `values lost without a card` | Imp Nexus | the RAM queue was full without a card: the oldest measurements are lost | insert a card |
| E4201 | error | `nexus could not save, try again` | Imp Nexus | Imp Nexus did not save a setting or a node to its flash (the screen shows the code at the bottom) | try again; when it repeats, save Imp Nexus's log and report the problem |
| E4202 | warning | `settings of a newer firmware` | Imp Nexus | the settings were saved by a newer firmware (an older one is on Imp Nexus); Imp Nexus keeps working | flash a newer firmware or check the settings |
| E4401 | error | `no room for more nodes, forget one first` | Imp Nexus | Imp Nexus has the most nodes already | forget a node not in use |
| E4501 | error | `restart by the watchdog` | Imp Nexus | Imp Nexus restarted by its watchdog: the firmware hung | save Imp Nexus's log and report the problem |
| E4502 | error | `restart after a fault` | Imp Nexus | Imp Nexus restarted after a fault of its firmware | save Imp Nexus's log and report the problem |
| E4503 | warning | `restart on low voltage` | Imp Nexus | Imp Nexus restarted on too low supply voltage | check the power supply and the cable |

### 7.6 Local network and user (E6)

| Code | Weight | Text | Where | Meaning | What to do |
|---|---|---|---|---|---|
| E6101 | error | `wrong Wi-Fi password` | Imp Nexus | the Wi-Fi network refused the password | enter the password again |
| E6102 | error | `Wi-Fi network not found` | Imp Nexus | the Wi-Fi network is not in range | check the network name and the distance to the router |
| E6103 | error | `no IP address` | Imp Nexus | connected, but no IP address came (DHCP) | check the router (DHCP, device limit) |
| E6104 | error | `Wi-Fi connection failed` | Imp Nexus | the connection failed for another reason | try again; save Imp Nexus's log when it repeats |
| E6105 | warning | `Wi-Fi connection lost` | Imp Nexus | the Wi-Fi connection was lost; Imp Nexus connects again | when it repeats, check the range |
| E6901 | warning | `wrong PIN` | Imp Nexus | a wrong PIN on the screen or on the local page (never the digits) | once is a mistake; repeated: someone tries to guess the PIN |
| E6902 | error | `PIN locked after wrong attempts, wait` | Imp Nexus | after several wrong PINs the next attempts wait | wait; when it was not you, check who has access to Imp Nexus |
| E6903 | warning | `another device refused, page in use` | Imp Nexus | the local page is in use, another device was refused | log out on the first device; when it was not you, check the network |
| E6904 | warning | `local page open without a PIN` | Imp Nexus | the local page switched on without a PIN: open to the whole network | set a PIN |

## 8. Own codes and extensions

- **Own codes of a node type:** `S0801`–`S0899` (results), `E2801`–`E2899` (errors) and `E2950`–`E2999`
  (security). They mean something only for their node type ([type code](imptalk.en.md#5-joining)); the same number
  in another type may mean something else. The common security codes of a node are `E2901`–`E2949`.
- **The texts of own codes are outside the node**, like the texts of the project's codes: the author of a
  node type publishes the table of its codes (code, weight, text, meaning, what to do, laid out as the
  [list](#7-list-of-codes)) in the docs of the type. The node sends only the number. The code is what matters, and a
  text in the table is easy to correct without changing the firmware or the protocol.
- Imp Nexus shows an own code with the text of its kind (`node-specific result`, `node-specific error`,
  `security alert`) and stores it as it is. A server or a tool may take the text from the node type's table (the
  type is in `NODES.CSV`, [card format](card.en.md)).
- **Extensions from outside the project** (own nodes and servers that do not want to wait for a number in
  the project) use the area `E9xxx`. Kind 9 (`E99xx`) means security there too. Imp Lab does not give `E9xxx` codes.
- A code needed in the Imp Lab project gets a number in its area and kind, an entry in
  [`errors.h`](../include/implab/errors.h) and a row in this list (in both languages) in the same commit.

## 9. Version and compatibility

- Codes have no version number of their own: this list belongs to ImpTalk v1 and card format 1.
- **A code once given never changes its meaning** and is never used again for something else, also after it
  is withdrawn. Its text and weight may be corrected if the meaning stays.
- A new code is a compatible extension (a **minor** version,
  [version rules](architecture.en.md#firmware-and-protocol-versions-releases)): an older implementation shows it with
  the text of its kind or area ([6](#6-an-unknown-code)) and the weight error.
- A receiver does not refuse a message or a line with a code it does not know.
