# ImpTalk v1 — specification

> The protocol between Imp Lab nodes and Imp Nexus. The specification is meant to be enough to write a node or an
> Imp Nexus from scratch, without reading the code. How Imp Lab uses it (screens, events, card) is in
> [devices](devices.en.md#link-to-imp-nexus-imptalk), an introduction to BLE in [BLE in brief](devices.en.md#ble-in-brief).
> Polski: [imptalk.md](imptalk.md).

## Contents

1. [Introduction](#1-introduction)
2. [General rules](#2-general-rules)
3. [Message types](#3-message-types)
4. [Cryptography](#4-cryptography)
5. [Joining](#5-joining)
6. [Messages](#6-messages)
7. [Behaviour of the sides](#7-behaviour-of-the-sides)
8. [Links](#8-links)
9. [Reserved parts](#9-reserved-parts)
10. [Version and compatibility](#10-version-and-compatibility)
11. [Test vectors](#11-test-vectors)

## 1. Introduction

- **Imp Nexus** in this specification is a role: the side that accepts nodes, receives their messages and answers
  them. In Imp Lab this is the Imp Nexus device ([devices](devices.en.md#imp-nexus)).
- ImpTalk carries a node's readings, events and information to Imp Nexus, and Imp Nexus's
  acknowledgements and commands to the node. Imp Nexus runs on mains and listens all the time; a node may run on a
  battery, so it starts every exchange: it sends a message, then listens a moment for the answer.
- The message format does not depend on the link ([links](#8-links)). Every message fits **51 B**, a LoRa
  frame at SF12/125 kHz, so the same format also suits a link with a small frame.
- Every message after joining is **signed** with the key of the node–Imp Nexus pair. Messages are **not
  encrypted**: anyone in range can read them, but not forge or replay them.
- This specification describes **ImpTalk version 1**. The default times and limits given with the behaviour of the
  sides are settings of the Imp Lab firmware; another implementation may use others if it keeps the rules described.

## 2. General rules

- Multi-byte numbers are **little endian** (least significant byte first). `u8`, `u16`, `u32` unsigned,
  `i8`, `i32` signed (two's complement).
- The first two bytes of every message: the **version** (`u8`, 1) and the **type** (`u8`). The receiver
  checks both first; a message of another version or an unknown type is passed over.
- Texts are ASCII, with no terminator; the length comes from a length field or from the end of the data. Each
  field gives the characters allowed.
- All fields have a fixed length, except the lists described as such. A message whose length differs from
  what its fields give is refused.

## 3. Message types

| Type | Name | Direction | Signed | Acknowledged | Length |
|---|---|---|---|---|---|
| 1 | readings | node → Imp Nexus | yes | yes | 21–51 B |
| 2 | join request | node → Imp Nexus | no (no key yet) | no | 20–35 B |
| 3 | command | Imp Nexus → node | yes | answered with a status | 23 B |
| 4 | status | node → Imp Nexus | yes | no | 40 B |
| 5 | events | node → Imp Nexus | yes | yes | 29–50 B |
| 6 | acknowledgement | Imp Nexus → node | yes | — | 19 B |
| 7 | node information (a part) | node → Imp Nexus | yes | yes, every part | 21–51 B |
| 8–127 | reserved for future common types | | | | |
| 128–254 | reserved for own message types of node types ([9](#9-reserved-parts)) | | | | |
| 0, 255 | not used | | | | |

The join information (`JOIN_INFO`) and Imp Nexus's answer (`JOIN_SET`) are not messages on the air: they go over
the GATT connection while joining ([5](#5-joining)).

## 4. Cryptography

- **The key of the pair (32 B).** While joining each side makes a new **X25519** key pair (RFC 7748) and sends
  the other side its public key (32 B). Both work out:

  ```text
  secret = X25519(own private key, the other side's public key)             32 B
  key    = HKDF-SHA256(salt = node_uuid (16 B),
                       IKM  = secret,
                       info = "implab imptalk v1" | nexus public key | node public key,
                       L    = 32)
  ```

  HKDF by RFC 5869. `info` is 17 bytes of ASCII text, then Imp Nexus's 32-byte key and the node's 32-byte key,
  always in this order on both sides. The private keys are not kept after joining.
- **The tag of the pair (2 B)** = the first 2 bytes of `HMAC-SHA256(key, "implab imptalk tag")` (18 ASCII
  bytes). It is public and fixed for the pair; it only says **whose** a message is (e.g. a node of another Imp Nexus in
  range with the same `node_id`). **It is no protection.**
- **The signature (8 B)** = the first 8 bytes of `HMAC-SHA256(key, all bytes of the message before the
  signature)`, the tag included. So a signed message ends like this:

  ```text
  ... content | tag (2) | signature (8)
  ```

- **Checking** on the receiving side, in this order:
  1. length, version and type;
  2. `node_id` (before checking the signature, to find the key);
  3. the tag: another pair's = not a message for us, passed over quietly;
  4. the signature, compared in constant time: wrong with our tag = the message was changed, damaged or forged (
     Imp Nexus reports `E3901`);
  5. the counter ([7](#7-behaviour-of-the-sides)): not above the last one taken = a replay (Imp Nexus reports
     `E3902`).
- The type is signed with the rest, so a message cannot be passed off as one of another type.

## 5. Joining

Joining needs a short connection, so the link describes it; in ImpTalk 1: BLE (GATT). The order:

1. **A node without a key** sends a **join request** (type 2) in advertising it can be connected through.
2. **Imp Nexus**, in its join window (in Imp Lab: *Add node*, 2 min), shows the requests: the node type code and
   the `node_uuid`. The type code in the request is not signed, so it is only a label; the `node_uuid` shows which
   node it is. A request without a valid type code is passed over.
3. Once the user chooses, Imp Nexus **connects** to the node and, in the ImpTalk service:
   - **reads `JOIN_INFO`**: the join information (below); it may be longer than one read, then Imp Nexus reads it
     in parts (a read with an offset, *long read*);
   - **writes `JOIN_SET`**: its public key (32 B) and the `node_id` it gives (`u16`), 34 B in all;
   - **disconnects**.
4. Both sides work out the key of the pair ([4](#4-cryptography)). The node keeps the `node_id` and the key, stops
   sending the request and sends **the node information** (type 7), then the usual messages.

**The join information (`JOIN_INFO`):**

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | number of types | `u8` | 1–8 |
| 2 | types | `u8` × number | the message types the node **may send**, e.g. 1, 4, 5, 7 |
| 2+n | node public key | 32 B | X25519 |
| 34+n | `node_uuid` | 16 B | the node's fixed identifier |
| 50+n | list of quantities | text, 1–160 B | to the end of the data (below) |

- Afterwards Imp Nexus takes from the node **only the types named**; others are passed over.
- **`node_uuid`**: a random version 4 UUID, made at the node's first start and kept when new firmware is written
  (a new one only after the memory is fully erased). Joining again with the same `node_uuid` keeps the node's
  `node_id` at Imp Nexus. A forgotten node gets a new `node_id` when it joins; numbers are never used again.
- **The node type code**: `AUTHOR-REST`, the author being 2–6 capital letters (`A`–`Z`), the rest capital
  letters, digits, `-` and `_`; at most 16 characters in all, e.g. `IL-TH1`. The author `IL` is reserved for Imp Lab
  ([node types](devices.en.md#node-types-and-their-names)).
- **The list of quantities** gives the meaning of the numbers in readings:

  ```text
  entry[;entry]...      entry = sensor[:type]/quantity/decimals
  i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0
  ```

  - `sensor` and `quantity`: 1–23 characters `a`–`z`, `0`–`9`, `_`, `-`, `.`; the sensor's `type` (optional, at its
    first entry): 1–15 characters `A`–`Z`, `a`–`z`, `0`–`9`, `-`, `_`; `decimals`: one digit 0–6 (places after the
    decimal point). At most 5 entries; no `;` at the end.
  - **The sensor number** in readings = the place of the sensor name among the distinct names in the order of the
    list (0, 1, …); **the quantity number** = the place of the entry among that sensor's entries. In the example:
    `i2c0-38` is sensor 0 (temperature 0, humidity 1), `sys` is sensor 1 (chip temperature 0, uptime 1).
  - Sensor names: `i2c<bus>-<hex address>`, `1w-<number>`, `gpio-<port>`, `adc-<channel>`, `sys` for diagnostics
    ([architecture](architecture.en.md#data-model)). Quantities of the catalog:

    | Quantity | Unit |
    |---|---|
    | `temperature` | °C |
    | `relative_humidity` | %RH |
    | `mcu_temperature` | °C (the node's chip) |
    | `uptime` | s (time since the node started) |

    Quantities outside the catalog have the `x_` prefix.
  - A node whose new firmware has another list must join again.

## 6. Messages

Each table gives the bytes from the start of the message. All signed messages end with the tag (2 B) and the
signature (8 B), as in [4](#4-cryptography).

### 6.1 Readings (type 1)

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | type | `u8` | 1 |
| 2 | `node_id` | `u16` | |
| 4 | counter | `u32` | the node's counter ([7](#7-behaviour-of-the-sides)) |
| 8 | `age_s` | `u16` | seconds from the measurement to sending (the node has no clock; Imp Nexus works out the time of the measurement) |
| 10 | number of values | `u8` | 0–5 |
| 11 | values | 6 B × number | sensor (`u8`), quantity (`u8`), value (`i32`) |
| 11+6n | tag, signature | 2 B + 8 B | |

- **A value** is a scaled integer: the real one = value / 10^decimals (from the list of quantities). E.g. 2137 with
  `temperature/2` is 21.37 °C.
- **A sensor error** is an entry with quantity **255** and the error code as the value (`1101` no sensor, `1201`
  read error, `1202` out of range; [codes](architecture.en.md#error-and-command-codes)), in every message while the
  error lasts. No such entry = no error.

### 6.2 Join request (type 2)

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | type | `u8` | 2 |
| 2 | `node_uuid` | 16 B | |
| 18 | code length | `u8` | 1–16 |
| 19 | node type code | text | e.g. `IL-TH1` ([5](#5-joining)) |

No tag and no signature (there is no key yet).

### 6.3 Command (type 3)

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | type | `u8` | 3 |
| 2 | `node_id` | `u16` | |
| 4 | Imp Nexus's counter | `u32` | Imp Nexus's own counter for this node |
| 8 | command | `u8` | below |
| 9 | argument | `i32` | |
| 13 | tag, signature | 2 B + 8 B | **23 B** in all |

| Code | Command | Argument | The node |
|---|---|---|---|
| 1 | `ping` | 0 | answers with a status |
| 2 | `set_interval` | seconds between readings, 2–3600 | keeps the interval and answers with a status |
| 3 | `forget` | 0 | answers with a status, clears the key and `node_id`, asks to join again |

- The node takes a command only with a counter **above** the last one it took (it keeps the counter in
  flash). The same command again (the answer was lost) gets the same answer **without doing it again**. A lower
  counter = a replay, passed over.
- A command heard in the receive window also acknowledges the node's last message.
- An unknown command: a status with the result `3401`; a wrong value: `3402`; a flash write error: `2201`.

### 6.4 Status (type 4)

The node's answer to every command, sent right after it, in the receive window; the readings go on at their interval.

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | type | `u8` | 4 |
| 2 | `node_id` | `u16` | |
| 4 | counter | `u32` | the node's counter, as in readings |
| 8 | command counter | `u32` | the command this answers |
| 12 | result | `u16` | 0 = done (`S0000`), else an error code |
| 14 | firmware | 4 × `u8` | major, minor, patch, tweak |
| 18 | uptime | `u32` | seconds since the node started |
| 22 | interval | `u16` | seconds between readings |
| 24 | power | `u8` | 0 mains, 1 battery |
| 25 | battery voltage | `u16` | mV, 0 = no measurement |
| 27 | RSSI of the command | `i8` | dBm, as the node heard it |
| 28 | current error | `u16` | sensor error code, 0 = none |
| 30 | tag, signature | 2 B + 8 B | **40 B** in all |

A status is not acknowledged: Imp Nexus may answer it with the next command.

### 6.5 Events (type 5)

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | type | `u8` | 5 |
| 2 | `node_id` | `u16` | |
| 4 | counter | `u32` | the node's counter |
| 8 | `age_s` | `u16` | seconds since the oldest entry |
| 10 | priority | `u8` | 0 normal, 1 high, 2 critical |
| 11 | number of entries | `u8` | 1–4 |
| 12 | entries | 7 B × number | code (`u16`), flags (`u8`), argument (`i32`) |
| 12+7n | tag, signature | 2 B + 8 B | at most **50 B** |

- **The code** is an ordinary result code as a number: `S0201` = 201, `E2504` = 2504 (`S` codes are below 1000).
  It may be a node type's own code ([9](#9-reserved-parts)). All entries of a message have its priority.
- **Flags:** bit 0 = **the state has ended** (the end of a state with a beginning and an end, e.g. too hot: the same
  code a second time, with the flag). Bits 1–7 are reserved: the sender writes 0, the receiver ignores them.
- **The argument** depends on the code. The codes of an Imp Lab node:

  | Code | Meaning | Argument |
  |---|---|---|
  | `S0201` | the node started | the reason of the start (below) |
  | `E2501` | restart by the watchdog | the reason of the start |
  | `E2502` | restart after a fault | the reason of the start |
  | `E2503` | restart on low voltage | the reason of the start |
  | `E2504` | too hot (beginning and end) | the chip temperature in tenths of a °C |
  | `E2202` | memory low (beginning and end) | free bytes |
  | `E3103` | messages not acknowledged | cases passed over since the previous one |
  | `S0301` | link report | bytes from the least significant: Imp Nexus's RSSI at the node (`i8`), the node's RSSI at Imp Nexus (`i8`), sent (`u8`), without an answer (`u8`) since the previous report; the node sends a report before the counts go above 255 (Imp Lab: after 240 messages) |

  The reason of the start: 0 unknown, 1 power on, 2 reset button, 3 software, 4 watchdog, 5 fault, 6 low voltage,
  7 other. Meaning and thresholds: [node events](devices.en.md#imptalk-in-imp-lab). Imp Nexus writes a code it
  does not know with the bare number (`arg=N`), so new codes need no change of Imp Nexus.

### 6.6 Acknowledgement (type 6)

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | type | `u8` | 6 |
| 2 | `node_id` | `u16` | |
| 4 | counter of the message acknowledged | `u32` | |
| 8 | RSSI | `i8` | dBm, as Imp Nexus heard that message |
| 9 | tag, signature | 2 B + 8 B | **19 B** in all |

It has no counter of its own: it fits only the node's current message, whose counter never comes again, so a
recorded acknowledgement fits no later one. The node takes only an acknowledgement with the counter of its last
message.

### 6.7 Node information (type 7)

The node sends it after joining and at every start, before the readings. All fields make one **list of fields**,
which the node cuts into **parts** of at most 31 B; each part is a message of its own with its own counter.

| Byte | Field | Type | Description |
|---|---|---|---|
| 0 | version | `u8` | 1 |
| 1 | type | `u8` | 7 |
| 2 | `node_id` | `u16` | |
| 4 | counter | `u32` | the node's counter |
| 8 | part number | `u8` | from 0 |
| 9 | number of parts | `u8` | 1–6 |
| 10 | data | 1–31 B | the next piece of the list of fields |
| 10+n | tag, signature | 2 B + 8 B | at most **51 B** |

- Imp Nexus joins the parts in order. A part out of order is refused and Imp Nexus waits for part 0. Every part is
  acknowledged; without an acknowledgement the node sends the whole again before its next readings.
- **The list of fields**: one after another `key (u8) | length (u8) | value`. **The receiver skips unknown keys**,
  so fields can be added without another layout. A field of a wrong length or cut short makes the whole list
  invalid.

  | Key | Field | Value | Required |
  |---|---|---|---|
  | 1 | firmware | 4 B: major, minor, patch, tweak | yes |
  | 2 | node type code | text, rules of [5](#5-joining) | **yes** |
  | 3 | board | text, up to 24 characters, e.g. `xiao_esp32c6` | yes |
  | 4 | link | text, up to 8 characters, e.g. `BLE` | yes |
  | 5 | power | 3 B: kind (`u8`, 0 mains, 1 battery), battery voltage at start (`u16`, mV, 0 = none) | yes |
  | 6 | readings interval | `u16`, seconds | yes |
  | 7 | description | text, up to 64 characters | no |
  | 8 | build | text, up to 40 characters, e.g. the git identifier `0123456789ab-dirty` | no |

  Texts: letters, digits, space and `_ . - / + ( ) %` (no comma or quote, as they go into CSV files).
  The sender sends every required field. The receiver refuses the list only without the type code (key 2); the
  other fields missing are 0 or an empty text.
- The type code of the information (signed) is the one that counts when it differs from the code of the join
  request (not signed).
- The texts of a node type's own codes are not sent: they are in the node type's table
  ([codes](codes.en.md#8-own-codes-and-extensions)).

## 7. Behaviour of the sides

- **The node's counter** (`u32`) grows by 1 with every message of the node (types 1, 4, 5, 7) and **never
  repeats**, also across restarts and power loss: the node writes it ahead to flash (Imp Lab: every 32) and after a
  start goes on after the value written. Numbers skipped are allowed.
- **Imp Nexus** takes a node's message only with a counter **above** the last one taken from that node (one
  counter for all types).
- **After joining** (a new key) both counters start again: the node's first message has the counter **1** (
  Imp Nexus takes a counter 0 for a repeat), Imp Nexus's first command **1** too, and the node forgets the counter of
  the last command of the previous pair.
- **Accepted risk (Imp Lab):** Imp Nexus writes the last counter taken from a node to flash every 32 messages, so
  as not to wear the flash, so after a restart of Imp Nexus at most 32 of the node's messages recorded before can
  be taken again. That needs recording the messages and a restart of Imp Nexus.
- **The receive window.** After every message that waits for an answer (readings, events, a part of the
  information) the node listens for Imp Nexus's answer: an acknowledgement or a command. Imp Lab: a window of 1 s,
  and Imp Nexus sends its answer for as long.
  - Without an answer the node listens again: at most **3 windows** with a random pause of 0.5–2 s.
  - After the acknowledgement the node **stops sending** the message; without it, it keeps sending it until the
    next one.
  - Imp Nexus answers again a repeat it hears once its previous answer is off the air: at most **3 times** per
    message, writing nothing a second time.
- **Commands.** Imp Nexus keeps one waiting command per node and sends it in the receive window after a message
  of the node, again with the following messages and their repeats (Imp Lab: at most 10 sends, then `E3101`).
- **The node's sending order** before its readings: the node information (when due), the link report and other
  events of the queue (the highest priority first), then the readings. A critical event goes at once.
- **What a receiver refuses and what it does:**

  | Message | Imp Nexus | Node |
  |---|---|---|
  | another version, an unknown type or a wrong length | passed over quietly (whose it is is not known yet) | passed over |
  | a known type and length, wrong fields | passed over (one log entry per node) | passed over |
  | a type not named when joining | passed over (one log entry per node) | — |
  | another pair's tag | passed over quietly | passed over quietly |
  | a wrong signature | `E3901` (once an hour per node, then `repeats`) | passed over |
  | a counter not above the last one | `E3902` (as above); the node repeating the same message is not reported | a command: the same answer or passed over |

## 8. Links

ImpTalk 1 has one link: BLE.

### 8.1 BLE

- **The ImpTalk service** and its characteristics have fixed UUIDs, drawn at random once (version 4 UUIDs):

  | | UUID |
  |---|---|
  | ImpTalk service (also in the Service Data of every message) | `9d2c641c-0000-447b-a1c1-5e9bc690641c` |
  | `JOIN_INFO` (read) | `9d2c641c-0001-447b-a1c1-5e9bc690641c` |
  | `JOIN_SET` (write) | `9d2c641c-0002-447b-a1c1-5e9bc690641c` |

- **Messages** go in **extended advertising** (BLE 5) as one **Service Data – 128-bit UUID** entry (AD type `0x21`):

  ```text
  AD length (1) | 0x21 | service UUID (16, little endian) | length (1) | message | length (1) | message ...
  ```

  - On the air the bytes of the UUID go from the end: `1c 64 90 c6 9b 5e c1 a1 7b 44 00 00 1c 64 2c 9d`.
  - A message length of 0 or one past the end of the entry = the rest of the entry is damaged (the messages before
    it are valid, each is signed).
- **A node** sends **one** message per entry. It sends the join request in connectable advertising, the other
  messages in non-connectable advertising (Imp Lab: an interval of 100–150 ms), repeating the current message until
  it is acknowledged or the next one comes.
- **Imp Nexus** sends its answers (acknowledgements, commands) for many nodes in **one** entry; a node takes the
  message with its `node_id`. Imp Nexus's entry has at most **227 B** of data, so the whole advertisement fits the
  229 B an Imp Lab node takes in by default: 8 commands or 10 acknowledgements at once. An answer that does not fit
  waits.
- **The receive window** of a node is a passive scan.
- **Joining:** a GATT connection as in [5](#5-joining); Imp Nexus is the central, the node the peripheral.

## 9. Reserved parts

| What | Used | Reserved |
|---|---|---|
| message type | 1–7 | 8–127 future common types; 128–254 own types of node types; 0 and 255 not used |
| command code | 1–3 | 4–255 |
| key of a node information field | 1–8 | 9–255 (unknown ones are skipped) |
| flags of an event entry | bit 0 | bits 1–7 (the sender 0, the receiver ignores them) |
| event priority | 0–2 | 3–255 (the message is refused) |
| reason of a start | 0–7 | 8–255 (Imp Nexus shows it as unknown) |
| own codes of a node type | `E28xx`, `S08xx`, `E2950`–`E2999` | ([codes](codes.en.md#8-own-codes-and-extensions)) |

## 10. Version and compatibility

- The number in the first byte of every message and in the join information is the ImpTalk version. It
  grows **only with an incompatible change** the old side would not understand. Compatible extensions leave it as it
  is: a new field of the node information, a new event or command code, a new type from a reserved range, a new
  link.
- Imp Nexus serves every node that speaks a version it supports, whatever the node's firmware number
  ([version rules](architecture.en.md#firmware-and-protocol-versions-releases)).
- ImpTalk 1 is the version released with Imp Lab 0.1.0. Every incompatible change raises the version and
  has its compatibility rules described.

## 11. Test vectors

The vectors were worked out by an independent implementation in plain Python, written from the description of the
format ([`scripts/imptalk-vectors.py`](../scripts/imptalk-vectors.py)); the Imp Lab code must make exactly the same
bytes (the test `test_vectors` in `tests/lib/imptalk`). An own implementation agrees when it makes them too. Bytes in
hex, in the order they are sent.

**Inputs.** The private keys of RFC 7748, section 6.1 (Alice is Imp Nexus, Bob the node); a real join uses new keys
every time.

```text
nexus private key   77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a
nexus public key    8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a
node private key     5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb
node public key      de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f
node_uuid            315caf816c1e4a2b9d3f0123456789ab   (315caf81-6c1e-4a2b-9d3f-0123456789ab)
```

**The key and tag of the pair:**

```text
key of the pair  1f67de6a5bfebf4bf2c7f69069dda6e2929d4eedc0d41772aebc02783aaefceb
tag of the pair  3722
```

**Messages** (node 3):

| Message | Data | Bytes |
|---|---|---|
| 1 readings (33 B) | counter 70000, `age_s` 5, sensor 0: quantity 0 = 2137, quantity 1 = −482 | `010103007011010005000200005908000000011efeffff37229e270399b304e4ea` |
| 1 readings with an error (27 B) | counter 70001, sensor 1: quantity 255 = 1201 (`E1201`) | `010103007111010000000101ffb104000037228fed835d6629f4fc` |
| 2 join request (25 B) | `node_uuid` as above, `IL-TH1` | `0102315caf816c1e4a2b9d3f0123456789ab06494c2d544831` |
| 3 command (23 B) | Imp Nexus's counter 7, `set_interval` 60 | `0103030007000000023c0000003722ee064abe534ffe4e` |
| 4 status (40 B) | counter 70002, command 7 done, firmware 0.1.0.0, uptime 3600 s, interval 60 s, mains, RSSI −60, no error | `010403007211010007000000000000010000100e00003c00000000c4000037226ceeea430d2913a9` |
| 5 events (36 B) | counter 70003, `age_s` 12, priority high: `S0201` argument 1; `E2504` ended, argument 701 | `01050300731101000c000102c9000001000000c80901bd0200003722d6f012671c16a8d1` |
| 6 acknowledgement (19 B) | message 70000, RSSI −63 | `0106030070110100c137221623c16f83c3b5aa` |

**Node information:** firmware 0.1.0.0, `IL-TH1`, `xiao_esp32c6`, `BLE`, mains, interval 10 s, description
`temperature and humidity (AHT10)`.

```text
list of fields (76 B)
  0104000100000206494c2d544831030c7869616f5f657370333263360403424c45050300000006020a0007207465
  6d706572617475726520616e642068756d69646974792028414854313029
part 0 (51 B), counter 70004
  010703007411010000030104000100000206494c2d544831030c7869616f5f6573703332633604034237220497b5f9ef76d1a9
part 1 (51 B), counter 70005
  010703007511010001034c45050300000006020a00072074656d706572617475726520616e6420687537221063ea6b768d535a
part 2 (34 B), counter 70006
  010703007611010002036d6964697479202841485431302937229e2745e0a90971f9
```

**Joining:** `JOIN_INFO` (types 1, 4, 5, 7, the node key, `node_uuid`, the IL-TH1 list of quantities) and `JOIN_SET`
(Imp Nexus key, `node_id` 3).

```text
JOIN_INFO (144 B)
  010401040507de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f315caf816c1e4a2b9d
  3f0123456789ab693263302d33383a41485431302f74656d70657261747572652f323b693263302d33382f72656c
  61746976655f68756d69646974792f313b7379732f6d63755f74656d70657261747572652f313b7379732f757074
  696d652f30
JOIN_SET (34 B)
  8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a0300
```

**BLE.** The node's entry with the readings above; Imp Nexus's entry with the acknowledgement and the command above
(two messages to show the layout: to one node Imp Nexus sends only the command, as it acknowledges too).

```text
node entry (50 B)
  1c6490c69b5ec1a17b4400001c642c9d21010103007011010005000200005908000000011efeffff37229e270399b3
  04e4ea
nexus entry (60 B)
  1c6490c69b5ec1a17b4400001c642c9d130106030070110100c137221623c16f83c3b5aa170103030007000000023c
  0000003722ee064abe534ffe4e
whole AD structure of the nexus (62 B)
  3d211c6490c69b5ec1a17b4400001c642c9d130106030070110100c137221623c16f83c3b5aa1701030300070000
  00023c0000003722ee064abe534ffe4e
```

Long strings are split into lines only to be easier to read.
