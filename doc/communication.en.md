# Imp Lab — communication

*[Wersja polska](communication.md)*

> Part of the [architecture](architecture.en.md). Imp Nexus–node link is described by the [ImpTalk](imptalk.en.md)
> specification; this document describes Imp Nexus's local page.

## Local page

- The page is a firmware add-on (`web.conf`): logging in with the PIN, the Wi-Fi settings and the PIN, the list of
  the card's files and their download ([local page](devices.en.md#local-page)).
- The page is one HTML file with its CSS and JS inside, built into the firmware (`lib/web/page.html`). The firmware
  only serves the files and raw data.
- The network name `implab-xxxx.local` (mDNS).
- In Imp Nexus's own network the page is at the fixed address `https://192.168.4.1/`. The `.local` name may not
  work there on phones.
- The page **does not expose the device's secrets**.

### Login and HTTPS

- Login with Imp Nexus's PIN, a session in a cookie ([security](security.en.md#mechanisms-on-the-device)).
- HTTPS with a certificate made on Imp Nexus. A browser warns about the untrusted certificate, so its fingerprint
  is compared with the screen.

### Endpoints

The answers are in JSON.

| Endpoint | Description |
|---|---|
| `GET /` | local web page |
| `GET /local/v1/session` | `{"access":"open"\|"ok"\|"login"\|"busy"\|"setup"}`, the firmware version only after the login; in the setup mode also `setup_s`, the seconds left |
| `POST /local/v1/login` (`pin=…`) | 200 and the cookie; 401 wrong PIN; 429 wait (`wait_s`); 409 in use |
| `POST /local/v1/logout` | ends the session |
| `GET /local/v1/files[?dir=DATA/2026]` | the file list (JSON): `[{"path":…,"size":…}, {"path":"DATA/2026","dir":true}]` |
| `GET /local/v1/file?path=…` | download of a file of the list |
| `GET /local/v1/settings` | `{"wifi":"off"\|"client"\|"ap","network":…\|null,"ap":…,"ap_name":"implab-xxxx","ap_password":…,"pin":…,"screen":…,"time":"2026-12-08T16:05:12+01:00"\|null,"utc_offset_min":60,"dst":"none"\|"eu"\|"us","name":…}`: the Wi-Fi mode, the name of the network to join, whether this firmware has the own network, its name, whether its password and a PIN are set, whether Imp Nexus has a screen, the local time with its offset as in the files (`null` while the clock is not set), the time zone, Imp Nexus's name; never a password |
| `POST /local/v1/settings` | the whole form at once (the fields below); `{"saved":true,"login":…}`, `login` true when the PIN changed and a login is needed; one field not valid: nothing is saved, 400 `{"error":"invalid","field":…}` |
| `POST /local/v1/setup/end` | *Finish*: the setup mode ends, Wi-Fi as saved; 404 `not_setup` outside it |
| `GET /local/v1/info` | what *Info* on the screen shows: `{"firmware":…,"uptime_s":…,"card":"ok"\|"absent"\|"no_fat"\|"error"\|"newer"\|"none","queued":…,"lost":…,"settings_newer":…}`, with the card `ok` also `card_mb`, `free_kb`, `data_bytes`, `limit_bytes`, `level` (`ok`, `warning`, `critical`) and `next_seq`; no `hw_id` (the board's id from its MAC) |
| `GET /local/v1/seclog[?before=N]` | the security log from the flash, 5 entries from the newest (or below number N): `{"first":…,"next":…,"newer":…,"entries":[{"seq":…,"time":…,"uncertain":…,"event":…,"code":…,"detail":…}]}` |
| `GET /local/v1/recent/events`, `/recent/log` | the latest events or log lines in RAM, newest first, as text (`text/plain`); the whole files: the card's file list |
| `GET /local/v1/nodes` | the nodes' tiles of *Home*, in the screen order: `[{"id":…,"name":…,"offline":…,"active":…,"interval_s":…\|null,"last":moment\|null,"contact_s":…\|null,"error":{"code":"E1201","text":…}\|null,"warnings":[{"quantity":0,"short":"Temp","kind":"above"\|"below"}],"quantities":[quantity, quantity]}]`: `active` not silent, `contact_s` the contact without a break, `quantities` the first two |
| `GET /local/v1/node?id=N` | one node, what its screen and *Node info* show: `{"id","name","uuid","place","of","info":{"type","description","firmware","build","board","link","power"}\|null,"active","last","rssi","received","counter","contact_s","report":{"up","down","sent","unacked","at"}\|null,"status":{"firmware","uptime_s","interval_s","power","rssi","at"}\|null,"command_waiting","command_result":{"command","result":{"code","text"}}\|null,"interval_s","silent_s","no_data_n","offline","error":{"code","text","since"}\|null,"past_error":{…,"since","end"}\|null,"past_warning":{"quantity","kind","limit","since","end"}\|null,"quantities":[…]}`; 400 a bad `id`, 404 a node not known |
| `POST /local/v1/node/name` (`id=…&name=…`), `/node/forget` (`id=…[&here=yes]`) | as on the node's screen: a new name (the rules of the screen), `{"saved":true}`; forgetting: a node that sends gets the command `forget` (`{"forget":"waiting"}`; `GET /node` shows `command_waiting`, then 404 when the node confirmed), a silent one or `here=yes` is removed only on Imp Nexus (`{"forget":"removed"}`); 400 a bad `id`, `name` or `here`, 404 a node that is not known |
| `POST /local/v1/node/command` (`id=…&command=ping`\|`set_interval&interval=…`) | as *Node settings* on the screen: a command to the node, sent after its next message (it replaces one still waiting), `{"saved":true}`; `GET /node` shows `command_waiting`, then `command_result`; `interval` 2–3600 s, only with `set_interval`; 400 a bad `id`, `command` or `interval`, 404 a node that is not known |
| `POST /local/v1/node/warnings` (`id=…&no_data_n=…[&offline=yes]&q0_above=…&q0_below=…&q0_hysteresis=…&q0_delay_s=…&q1_…`) | as *Node settings → Warnings* on the screen, all of the node at once: `q<i>_` fields for each quantity of the node's list (an empty threshold is off, an empty hysteresis or delay 0), the numbers with at most the quantity's decimals, as typed; `no_data_n` 1–10, `delay_s` 0–3600; `{"saved":true}`, events `setting_changed` (and `node_offline`, `node_online`); 400 names the first field not valid (`q0_below` also when min is not under max) |
| `POST /local/v1/node/move` (`id=…&dir=-1`\|`1`) | as *Settings → Nodes* on the screen: the node one place earlier or later in the screen order (*Home*, `GET /nodes`), `{"saved":true}`; 409 `edge` when it is already the first or the last; `GET /node` gives `place` (from 1) and `of` |
| `GET /local/v1/node/history?id=…[&kind=all`\|`warnings`\|`errors][&older=yes]` | the node's history from the card (`EVENTS.CSV`) as the *History* screen: `{"node_id":…,"kind":"all","newest":…,"older":…,"periods":[{"type":"error"\|"warning"\|"no_data"\|"offline","code":"E1201","what":"E1201 read error (i2c0-38)","when":"11-25 10:06:00 - 10:07:00 (1 min 0 s)","still_on":…}]}`, 4 periods from the newest; `older=yes` reads the next ones after the last page of the same node and filter (else from the newest); `newest`: the page starts at the newest, `older`: there may be older ones; 503 `no_card`, 500 `card` on a card error |
| `GET /local/v1/node/chart?id=…&q=…[&range=1h`\|`24h`\|`7d]` | the chart of quantity `q` (its place in the node's list; `GET /node` gives `chart` for each quantity) from the card, as the *Chart* screen: `{"node_id","quantity","name","unit","decimals","range","start":"2026-11-27T11:31:00","step_s","points","above","below","min","avg","max","values":[[avg,min,max]\|null,…]}`; whole numbers with `decimals`, as in the files (2481 with 2: 24.81); `start`: the local time where point 0 begins; `null`: no data (a gap); 400 `q` for a quantity without a chart (`uptime`), 409 `time_not_set`, 503 `no_card`, 500 `card` |
| `GET /local/v1/warnings` | the screen's *Warnings* list, in the same order (errors first, then thresholds, then no data): `{"time_set":…,"count":N,"error":…,"warnings":[{"node_id":…,"node":"Cellar"\|null,"type":"error"\|"threshold"\|"no_data"\|"web_open"\|"settings_newer"\|"card_newer"\|"card_failed","text":…,"since":{"time","ago_s"}\|null}]}`; `node` null and `node_id` 0: Imp Nexus's own entry; `error`: the first entry is an error (red); `time_set`: whether the clock is set (*Set time* on the screen's bar) |
| `GET /local/v1/join` | the join window of *Add node*: `{"state":"closed"\|"open"\|"joining"\|"done"\|"failed","left_s":…,"node_id":…\|null,"error":{"code","text"}\|null,"requests":[{"uuid":…,"type":"IL-TH1","rssi":…,"known":…}]}`; the requests only while it is open; `type` comes from the request, which is not signed: a label |
| `POST /local/v1/join/open`, `/join/close`, `/join/accept` (`uuid=…`) | *Add node* as on the screen: opens the 2 min window, closes it, accepts the node with this `node_uuid`; the answer is the window as after `GET`; 400 a bad `uuid`, 404 the node does not ask (any more), 409 `not_open` |

- The nodes' answers:
  - a moment is `{"time":"2026-12-08T16:05:12+01:00"|null,"ago_s":5}`: the local time of Imp Nexus (`null` while its
    clock is not set) and how long ago;
  - a quantity is `{"quantity":"relative_humidity","name":"Humidity","short":"Hum","unit":"%RH","value":"46.8"|null}`:
    its name in the node's list, the names and the unit as the screen shows them, the latest value as text with its
    decimals (`uptime` as `3d 04:12:09 ALM`); `null` without data (`--` on the screen). In `/node` also `sensor`,
    `model`, `decimals`, the warning rule `above`, `below` (`null`: not set), `hysteresis`, `delay_s`, and
    `warning`: `{"kind","since"}` or `null`;
  - the latest values come with the nodes' messages over BLE; the node's key never leaves Imp Nexus.
- The settings and the files need the session: 401 without one, 409 while another device has it. Without a PIN
  the page is open and needs none.
- In the setup mode (Imp Nexus without a screen, BOOT 5 s, [first setup](devices.en.md#first-setup)) the settings
  need no session, and the files, *Info*, the logs, the nodes, their history and charts, renaming and forgetting them, their order, commands and warnings, the *Warnings* list and *Add node* get 403 `{"error":"setup"}`.
- **Every `POST` of the settings must carry the header `X-Implab: 1`** (403 without it). A page of another site
  cannot add it without asking Imp Nexus first (CORS), which Imp Nexus never allows. So such a page cannot change the
  settings through the browser of someone in Imp Nexus's network, also when there is no PIN.
- The fields of `POST /local/v1/settings` (an `application/x-www-form-urlencoded` form):

  | Field | Meaning |
  |---|---|
  | `mode` | required: `off`, `client` or `ap` (`ap` only with the own network in the firmware and its password); `client` needs a network (saved or given) |
  | `ssid`, `password` | a new network to join, typed by hand: no password for an open network, otherwise WPA2 (mixed WPA2/WPA3 networks too; WPA3 only cannot be set this way); empty: the saved network stays |
  | `forget=yes` | forgets the network to join (not together with `ssid`) |
  | `ap_password` | a new password of the own network, 8–63 characters, typed by the user; empty: the one set stays |
  | `pin` | a new PIN (4–8 digits); the session ends |
  | `pin_remove=yes` | removes the PIN (not together with `pin`) |
  | `utc` | the browser's clock: seconds since 1970 UTC (years 2000–2099); empty: the clock as it is |
  | `time` | or the local time typed by the user, `YYYY-MM-DDTHH:MM:SS`, in the time zone saved with it (not together with `utc`) |
  | `utc_offset_min` | the time zone: minutes from UTC, −720 to 840 in steps of 15; empty: the one set stays |
  | `dst` | the daylight saving rule: `none`, `eu`, `us`; empty: the one set stays |
  | `name` | Imp Nexus's name, the rules of the screen (up to 20 letters, digits, spaces and `_ . -`, not starting with `-`); empty: the one set stays |

- Every field is checked first, then saved in this order: the time zone, the time (event `time_set by=web ip=…
  uptime=N`, the clock's source: the user), the name, the network, the own network's password, the PIN, the mode. Wi-Fi starts again once, after the answer, and only if what it uses changed (the mode, the network in the
  mode `client`, the password in the mode `ap`). A flash write that failed gives 500 (`{"error":"not_saved"}`);
  what was saved before stays.
- Passwords are only written, never sent back. The own network's password is typed by the user: the page has no
  random one, because only a screen could show it.
- The settings are saved by the same functions as on the screen, so the events are the same
  (`setting_changed setting=…`, `pin_set`, `pin_removed`).
