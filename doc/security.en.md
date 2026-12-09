# Imp Lab — security

*[Wersja polska](security.md)*

> Part of the [architecture](architecture.en.md).

## Assumptions

- **Security is the exception to the KISS principle**: it is not simplified at the cost of protection, but not
  overcomplicated either: proven standards (TLS, HMAC, X25519), implementations from Zephyr (mbedTLS / PSA Crypto),
  **no home-made cryptography**, every mechanism answers a concrete threat.
- **The code is public, so the firmware contains no shared secrets.** The device's secrets are created on it
  (keys, UUID).
- **The data on the device belongs to the user**: Imp Nexus does not delete it by itself and has no remote
  delete operation.
- **Logs and events never contain sensitive data**: no PIN, password, API key or any secret. Only the fact that
  something happened is recorded, e.g. "wrong PIN", "wrong password", without the value entered. Logs and events are on
  the card, which anyone can remove, and the *Logs* screen shows them.
- **Physical access to the device:** the flash is not encrypted. Someone with access to the board can read:
  - the Wi-Fi password, stored as it is because it is needed to connect,
  - the own network's password (an add-on), also stored as it is,
  - the private key of the local page's certificate (an add-on),
  - the ImpTalk keys of the nodes (on Imp Nexus and on the node); with them a node's readings or Imp Nexus's
    commands can be forged,
  - the salted hash of the PIN; a short PIN can be found from it by trying all combinations.

  On the device itself, the lock after wrong attempts protects against guessing.

## Mechanisms on the device

| Area | Mechanism |
|---|---|
| Secrets | stored in the `settings` subsystem; writes resilient to power loss; never logged or displayed |
| Settings | protected by a PIN (the same PIN logs into the local page): 4–8 digits, optional (no default). Only a salt (16 B) and a PBKDF2-HMAC-SHA256 hash (4000 iterations) in flash, compared in constant time. After every 3 wrong PINs a wait from 30 s, twice as long with every further series, up to 1 h. The count of wrong PINs is in flash ([settings and PIN](devices.en.md#settings-and-pin)) |
| Wi-Fi | password in flash as it is, never shown after saving and never logged; the network name (SSID) is not in logs or events either (it reveals where the device is); *Off* = no connection, no attempts, no scans. Own network (an add-on): WPA2-Personal, as WPA3 in the ESP32 driver needs its mbedTLS crypto and more RAM; a password of 12 characters drawn on Imp Nexus (PSA generator, rejection sampling, 56 characters, about 70 bits), in flash as it is like the Wi-Fi password, shown only on the Wi-Fi screen behind the PIN, never in logs or events; *New password* cuts off the devices joined; a closed network: Imp Nexus forwards no traffic and gives no gateway, so neither it nor the devices through it reach the internet; the events hold only the number of devices, no MAC addresses (the addresses of the joined devices are in RAM only, to count them right, and are gone when the network is off) ([Wi-Fi](devices.en.md#wi-fi)) |
| Local page | a firmware add-on (`web.conf`), not in the default build; HTTPS only (TLS 1.2 and 1.3, ECDHE-ECDSA with AES-128-GCM); a self-signed certificate made on Imp Nexus, the ECDSA P-256 key in flash as it is (like the Wi-Fi password), never in logs, events or on the card; the SHA-256 fingerprint on the screen and in the log at the page's start (without a screen only there) to compare with the browser; a new certificate only on request, with the PIN (event `web_certificate`). Login with Imp Nexus's PIN, with the same lock as on the screen; a wrong PIN is the event `pin_wrong E6901 attempt=N by=web ip=…`. Session: a random 32-byte token in a `Secure; HttpOnly; SameSite=Strict` cookie, compared in constant time, never logged. One session at a time: another device is refused (`web_busy E6903 ip=…`, at most once a minute per address) and its PIN is not even tried; a PIN change ends the session. Only the files of the list can be downloaded (strict paths, others give 404); the firmware version only after the login. Settings on the page: every change must carry the header `X-Implab: 1`, which a page of another site cannot add (CORS), so it cannot change the settings through a browser in Imp Nexus's network, also without a PIN; passwords are only written, never sent back; removing the PIN needs `pin_remove=yes` ([communication](communication.en.md#endpoints)). Without a PIN the page is open: a confirmation when switching on, a lasting warning in the Warnings list and a banner on the page (`web_enabled E6904 auth=none`). One connection at a time; off by default, always on without a screen (`CONFIG_IMPLAB_WEB_ALWAYS_ON`), unreachable with Wi-Fi *Off*. A client that stops reading (a browser in the background, a phone gone) does not block the page for others: a connection without any send progress for `CONFIG_IMPLAB_WEB_SEND_TIMEOUT_S` (15 s) is closed; a slow client that still reads stays (test `test_stalled_client` in [`tests/lib/web`](../tests/lib/web/)). **Accepted risk:** the TLS handshake of a new connection holds the server for up to 10 s (`NET_SOCKETS_TLS_CONNECT_TIMEOUT`), so someone in Imp Nexus's network opening connections and sending nothing can slow the page down; it needs access to that network (in the own network its password). **Limitation:** Imp Nexus does not check certificate dates (`CONFIG_MBEDTLS_HAVE_TIME_DATE` off): no matter for the page ([local page](devices.en.md#local-page)) |
| Setup mode | only Imp Nexus without a screen (`CONFIG_IMPLAB_SETUP`); BOOT held for 5 s at work: the open network `implab-xxxx-setup` (another name than the own network with its password) and the page's settings (Wi-Fi, PIN) without a login for 10 minutes, without the card's files; the saved Wi-Fi stays until the user saves something; it ends with *Finish*, after its time or at a restart; events `setup_started by=boot` and `setup_ended reason=saved\|timeout` in the security log; the LED then shows the mode's pattern ([first setup](devices.en.md#first-setup)). Physical access to the button means the owner: this is also the way back after a forgotten PIN. **Accepted risk:** during these 10 minutes anyone in range can join the open network and change Wi-Fi or the PIN without a login (and listen to the network, but the page is HTTPS anyway); limited by the physical access, the visible LED and the end with *Finish* or after its time |
| Local clients | Imp Nexus's PIN on the local page (above) |
| Sensitive operations | from the screen ([settings and PIN](devices.en.md#settings-and-pin)); on the local page only the Wi-Fi settings and the PIN, with the same login (above) |
| Nodes | messages signed with the key agreed when joining (X25519 + HKDF-SHA256, HMAC-SHA256 cut to 8 B) and accepted only with a growing counter; Imp Nexus's commands to a node likewise (signed with the node's key, Imp Nexus's counter in flash), so a recorded command cannot be replayed; rejected signatures and replayed messages have the codes `E3901` and `E3902` (event `node_refused`), and the pair tag tells other Imp Nexus devices' nodes from suspicious messages; keys never in logs, events or files. **Accepted risk:** during the 2-minute join window another device in range can pretend to be a node; that needs an open window, the user picking it on the screen, and being close. **Accepted risk:** Imp Nexus writes the last counter taken from a node every 32 messages, so after its restart at most 32 recorded messages of the node can be taken again; that needs recording and a restart of Imp Nexus ([ImpTalk](imptalk.en.md#7-behaviour-of-the-sides)). Readings are not encrypted (temperature and humidity are not secret) ([ImpTalk](devices.en.md#link-to-imp-nexus-imptalk), [joining](devices.en.md#joining-a-node)) |
| Updates | in 0.1.0 the firmware is flashed only over USB (the **Flash** task), no remote update ([updates](firmware.en.md#firmware-updates)) |
| Firmware code | stack canaries (`CONFIG_STACK_CANARIES`) and hardware stack protection where the board has it (on the XIAO ESP32-C6: RISC-V PMP); static analysis of the code ([static analysis](firmware.en.md#static-analysis)); compiler warnings as errors |
| Data on the card | never formatted automatically (`CONFIG_FS_FATFS_MOUNT_MKFS=n`); Imp Nexus has no formatting operation, the card is formatted only on a computer |
| Logs and events | no sensitive data (above); in event details only letters, digits, space and `_ . = : / -` are kept, other characters become `_`, so an entry cannot break the CSV file (no commas, quotes or line ends); the test `implab.security.secrets` ([`tests/security`](../tests/security/)) goes through the PIN, the Wi-Fi and own network passwords, the network name, the page's session and the node keys at every **Test** task and looks for them in every log line, in the events, in `EVENTS.CSV`, in the log for the card and in the security log in flash |
| Security log | a ring of `CONFIG_IMPLAB_SECLOG_ENTRIES` entries (128 by default, 64 on the XIAO ESP32-C6: fewer keys in the settings, a quicker start) in `implab/seclog/…` ([`lib/seclog`](../lib/seclog/)); the entries have format 1 (with the event's code), and an entry of another length (an unknown layout) is not read; the audit events are `boot` (with the firmware version, so updates show too), `time_set`, `card_inserted`, `card_removed`, `setting_changed`, `pin_set`, `pin_removed`, `pin_wrong`, `pin_locked`, `node_joined`, `node_removed`, `web_certificate`, `web_enabled`, `web_disabled`, `web_login`, `web_logout`, `web_busy`, `web_download`, `wifi_ap_started`, `wifi_ap_joined`, `settings_newer`, `card_newer`, `node_refused`, `node_firmware` (a node's firmware changed), `setup_started`, `setup_ended` (the table in [`lib/events/events.c`](../lib/events/events.c)). The log also gets **every event with a code of kind 9**, whatever this table says (the golden rule), e.g. `node_event E2950` from a node. Each entry is written when it happens **both** to the events on the card (`EVENTS.CSV`, to read after taking the card out) and to a small log in the **Imp Nexus's flash** (a ring of the latest entries, with sequence numbers), so a trace stays also when someone takes the card. The log in flash survives flashing firmware and updates (a separate settings partition), has its own format number and newer firmware never deletes it. Ordinary work events (readings, threshold warnings, a silent node) are only on the card. The log is shown on the screen (*Logs → Security*) and on the local page (`GET /local/v1/seclog`, with a PIN after the login, not in the setup mode); *Info* on the page does not show `hw_id` (the board's id from its MAC). **Accepted risk:** someone with physical access and a computer can erase the whole flash or flash their own firmware, and the log with it |
| Security codes | events of security and suspicious behaviour have kind 9 in every area (`Ex9xx`), so they can be picked out by the number alone, e.g. for an alert or a report; the codes: `E6901` (wrong PIN), `E6902` (lockout), `E3901` (bad signature of a node message) and `E3902` (replayed message), these two at most once an hour per node and code, so a strange transmitter cannot flood the log; likewise `wifi_ap_joined` at most once an hour per device, with `repeats=K` joins skipped ([own network](devices.en.md#wi-fi)) ([codes](architecture.en.md#error-and-command-codes)) |

## Good practices

- **Set a PIN and do not leave Imp Nexus unsupervised** where strangers can reach it. Without a PIN anyone at
  the screen can change the settings, and the page is open to anyone in Imp Nexus's network. A person with physical access and a computer can erase the flash together
  with the security log ([security log](#mechanisms-on-the-device)).
- **A fully offline Imp Nexus** (own network, no server): connect to the page from a device that has no internet at
  that time. On a phone turn off mobile data, on a computer unplug the cable and other networks. Imp Nexus's network
  is closed (no gateway, no forwarding), so a device in it is then cut off from the internet like Imp Nexus. This is
  an **addition** to the protections, not another level of them: the network password, the PIN, TLS and the one
  session work the same when the device has internet ([own network](devices.en.md#wi-fi)).

## Security tests

**Automatically, at every Test task:** no secrets in the logs, events, the log for the card and the
security log in flash (`implab.security.secrets`), changed and replayed node messages and commands refused (`implab.lib.imptalk`,
`implab.lib.nodes`), the PIN and its lockout (`implab.lib.config`), the local page's session (`implab.lib.web`).

**By hand, before every release** (and after changes in that place). Result: every item met, and every
exception written down with a description.

1. **Logs without secrets, on the board.** With the monitor open: set, change and enter a wrong PIN; connect Wi-Fi;
   switch on the own network and connect a phone; log in to the page; join a node. Search the monitor's log,
   `EVENTS.CSV` and `LOG/*.LOG` from the card: no PIN digits, network name, passwords, the phone's MAC addresses
   or token.
2. **PIN lockout.** Three wrong PINs give a 30 s wait, the next three 60 s. Cut the power during the lockout: after
   the start the lockout goes on. The same through the local page (`pin_wrong E6901 ... by=web`).
3. **The local page from a computer** (the address from the Wi-Fi screen):
   - the certificate's fingerprint in the browser is the same as on Imp Nexus's screen (without a screen: as in the
     log, `certificate SHA-256 …`);
   - `curl -k https://<ip>/local/v1/files` without logging in is refused, without the file list or the firmware
     version;
   - after logging in, a file not on the list, e.g. `/local/v1/file?path=../FORMAT.TXT` or
     `?path=%2e%2e/FORMAT.TXT`, gives 404;
   - `openssl s_client -connect <ip>:443 -tls1_1` does not connect (only TLS 1.2 and 1.3);
   - a second device during a session is refused (`web_busy E6903`), changing the PIN on Imp Nexus ends the session.
4. **BLE from a phone** (e.g. nRF Connect):
   - the node's advertising has only the Service Data entry with the ImpTalk UUID, no device name; open by design
     are the type code and `node_uuid` in the join request and the reading values (signed, not encrypted), nothing more;
   - connected to a node outside joining: reading `JOIN_INFO` is not permitted, writing `JOIN_SET` is refused;
   - with the join window closed Imp Nexus shows no request.
5. **Power cut at a bad moment:** while changing the PIN, joining a node and writing to the card. After the start
   the settings are whole, and Imp Nexus takes the node's readings (the node's counter does not go back).
6. **SD card:** taken out while writing (Imp Nexus keeps working, `card_removed`); a card of a newer format
   (nothing written, `card_newer`); an `EVENTS.CSV` line changed by hand (wrong checksum) is refused when read.
7. **Older firmware on newer settings:** `settings_newer` in the events, Imp Nexus keeps working.

## Vulnerability reporting

Reports go through GitHub private vulnerability reporting, without public issues and without publishing
an e-mail address.

Imp Lab takes security seriously: devices built from this repository sit in people's homes and networks.

### How to report

**Please do not report security vulnerabilities in public issues.**

Report them privately through GitHub: on the repository page open **Security → Report a vulnerability**
(GitHub private vulnerability reporting). Please include:

- what is affected (firmware version or commit, board, component),
- how to reproduce the problem,
- what an attacker could achieve.

You will get an answer as soon as possible. Once a fix is ready, it is released and the vulnerability is
described in a security advisory, with credit to the reporter unless they prefer otherwise.

### Supported versions

Security fixes go to the latest release only.
