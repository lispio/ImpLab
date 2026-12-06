# Imp Lab — komunikacja

*[English version](communication.en.md)*

> Część [architektury](architecture.md). Łącze Imp Nexus–węzeł opisuje specyfikacja [ImpTalk](imptalk.md); ten dokument
> opisuje stronę lokalną Imp Nexus.

## Strona lokalna

- Strona to dodatek firmware'u (`web.conf`): logowanie PIN-em, lista plików karty i ich pobieranie
  ([strona lokalna](devices.md#strona-lokalna)).
- Strona to jeden plik HTML z CSS i JS w środku, wbudowany w firmware (`lib/web/page.html`). Firmware udostępnia
  tylko pliki i surowe dane.
- Nazwa w sieci `implab-xxxx.local` (mDNS).
- We własnej sieci Imp Nexus strona jest pod stałym adresem `https://192.168.4.1/`. Nazwa `.local` może tam nie
  działać na telefonach.
- Strona **nie udostępnia sekretów** urządzenia.

### Logowanie i HTTPS

- Logowanie PIN-em Imp Nexus, sesja w ciasteczku ([bezpieczeństwo](security.md#mechanizmy-na-urządzeniu)).
- HTTPS z certyfikatem tworzonym na Imp Nexus. Przeglądarka ostrzega o niezaufanym certyfikacie, więc odcisk
  porównuje się z ekranem.

### Endpointy

Odpowiedzi są w JSON.

| Endpoint | Opis |
|---|---|
| `GET /` | lokalna strona |
| `GET /local/v1/session` | `{"access":"open"\|"ok"\|"login"\|"busy"}`, wersja firmware dopiero po zalogowaniu |
| `POST /local/v1/login` (`pin=…`) | 200 i ciasteczko; 401 zły PIN; 429 czekaj (`wait_s`); 409 zajęte |
| `POST /local/v1/logout` | koniec sesji |
| `GET /local/v1/files[?dir=DATA/2026]` | lista plików (JSON): `[{"path":…,"size":…}, {"path":"DATA/2026","dir":true}]` |
| `GET /local/v1/file?path=…` | pobranie pliku z listy |
