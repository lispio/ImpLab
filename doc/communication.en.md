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
| `GET /local/v1/session` | `{"access":"open"\|"ok"\|"login"\|"busy"}`, the firmware version only after the login |
| `POST /local/v1/login` (`pin=…`) | 200 and the cookie; 401 wrong PIN; 429 wait (`wait_s`); 409 in use |
| `POST /local/v1/logout` | ends the session |
| `GET /local/v1/files[?dir=DATA/2026]` | the file list (JSON): `[{"path":…,"size":…}, {"path":"DATA/2026","dir":true}]` |
| `GET /local/v1/file?path=…` | download of a file of the list |
| `GET /local/v1/settings` | `{"wifi":"off"\|"client"\|"ap","network":…\|null,"ap":…,"ap_name":"implab-xxxx","ap_password":…,"pin":…,"screen":…}`: the Wi-Fi mode, the name of the network to join, whether this firmware has the own network, its name, whether its password and a PIN are set, whether Imp Nexus has a screen; never a password |
| `POST /local/v1/wifi` (`mode=off\|client\|ap`) | the Wi-Fi mode; `ap` only once the own network's password is set (400 `ap_password`) |
| `POST /local/v1/wifi/network` (`ssid=…&password=…`) | the network to join, typed by hand: no password for an open network, otherwise WPA2 (mixed WPA2/WPA3 networks too; WPA3 only cannot be set this way) |
| `POST /local/v1/wifi/forget` | forgets the network to join |
| `POST /local/v1/wifi/ap-password` (`password=…`) | the own network's password, 8–63 characters, typed by the user |
| `POST /local/v1/pin` (`pin=…`) | sets or changes the PIN (4–8 digits); the session ends |
| `POST /local/v1/pin/remove` (`confirm=yes`) | removes the PIN, only with `confirm=yes` |

- The settings and the files need the session: 401 without one, 409 while another device has it. Without a PIN
  the page is open and needs none.
- **Every `POST` of the settings must carry the header `X-Implab: 1`** (403 without it). A page of another site
  cannot add it without asking Imp Nexus first (CORS), which Imp Nexus never allows. So such a page cannot change the
  settings through the browser of someone in Imp Nexus's network, also when there is no PIN.
- A save answers `{"saved":true}`, a value that is not valid 400 (`{"error":"invalid"}`), a save that failed 500
  (`{"error":"not_saved"}`).
- Passwords are only written, never sent back. The own network's password is typed by the user: the page has no
  random one, because only a screen could show it.
- The settings are saved by the same functions as on the screen, so the events are the same
  (`setting_changed setting=…`, `pin_set`, `pin_removed`).
