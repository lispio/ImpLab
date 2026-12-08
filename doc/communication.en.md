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
| `GET /local/v1/settings` | `{"wifi":"off"\|"client"\|"ap","network":…\|null,"ap":…,"ap_name":"implab-xxxx","ap_password":…,"pin":…,"screen":…,"time":"2026-12-08T16:05:12+01:00"\|null,"utc_offset_min":60,"dst":"none"\|"eu"\|"us"}`: the Wi-Fi mode, the name of the network to join, whether this firmware has the own network, its name, whether its password and a PIN are set, whether Imp Nexus has a screen, the local time with its offset as in the files (`null` while the clock is not set), the time zone; never a password |
| `POST /local/v1/settings` | the whole form at once (the fields below); `{"saved":true,"login":…}`, `login` true when the PIN changed and a login is needed; one field not valid: nothing is saved, 400 `{"error":"invalid","field":…}` |
| `POST /local/v1/setup/end` | *Finish*: the setup mode ends, Wi-Fi as saved; 404 `not_setup` outside it |

- The settings and the files need the session: 401 without one, 409 while another device has it. Without a PIN
  the page is open and needs none.
- In the setup mode (Imp Nexus without a screen, BOOT 5 s, [first setup](devices.en.md#first-setup)) the settings
  need no session, and the files get 403 `{"error":"setup"}`.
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

- Every field is checked first, then saved in this order: the time zone, the time (event `time_set by=web ip=…
  uptime=N`, the clock's source: the user), the network, the own network's password, the PIN, the mode. Wi-Fi starts again once, after the answer, and only if what it uses changed (the mode, the network in the
  mode `client`, the password in the mode `ap`). A flash write that failed gives 500 (`{"error":"not_saved"}`);
  what was saved before stays.
- Passwords are only written, never sent back. The own network's password is typed by the user: the page has no
  random one, because only a screen could show it.
- The settings are saved by the same functions as on the screen, so the events are the same
  (`setting_changed setting=…`, `pin_set`, `pin_removed`).
