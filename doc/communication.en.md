# Imp Lab — communication

*[Wersja polska](communication.md)*

> Part of the [architecture](architecture.en.md). Imp Nexus–node link is described by the [ImpTalk](imptalk.en.md)
> specification; this document describes Imp Nexus's local page.

## Local page

- The page is a firmware add-on (`web.conf`): logging in with the PIN, the list of the card's files and their
  download ([local page](devices.en.md#local-page)).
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
