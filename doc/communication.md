# Imp Lab — komunikacja

*[English version](communication.en.md)*

> Część [architektury](architecture.md). Łącze Imp Nexus–węzeł opisuje specyfikacja [ImpTalk](imptalk.md); ten dokument
> opisuje stronę lokalną Imp Nexus.

## Strona lokalna

- Strona to dodatek firmware'u (`web.conf`): logowanie PIN-em, ustawienia Wi-Fi i PIN, lista plików karty i ich
  pobieranie ([strona lokalna](devices.md#strona-lokalna)).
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
| `GET /local/v1/settings` | `{"wifi":"off"\|"client"\|"ap","network":…\|null,"ap":…,"ap_name":"implab-xxxx","ap_password":…,"pin":…,"screen":…}`: tryb Wi-Fi, nazwa sieci, do której Imp Nexus się łączy, czy ten firmware ma własną sieć, jej nazwa, czy jej hasło i PIN są ustawione, czy Imp Nexus ma ekran; nigdy hasło |
| `POST /local/v1/wifi` (`mode=off\|client\|ap`) | tryb Wi-Fi; `ap` dopiero po ustawieniu hasła własnej sieci (400 `ap_password`) |
| `POST /local/v1/wifi/network` (`ssid=…&password=…`) | sieć do połączenia, wpisana ręcznie: bez hasła sieć otwarta, z hasłem WPA2 (także sieci mieszane WPA2/WPA3; samego WPA3 tak się nie ustawi) |
| `POST /local/v1/wifi/forget` | zapomina sieć do połączenia |
| `POST /local/v1/wifi/ap-password` (`password=…`) | hasło własnej sieci, 8–63 znaki, wpisane przez użytkownika |
| `POST /local/v1/pin` (`pin=…`) | ustawia albo zmienia PIN (4–8 cyfr); sesja się kończy |
| `POST /local/v1/pin/remove` (`confirm=yes`) | usuwa PIN, tylko z `confirm=yes` |

- Ustawienia i pliki wymagają sesji: 401 bez niej, 409, gdy ma ją inne urządzenie. Bez PIN-u strona jest otwarta i
  sesji nie potrzeba.
- **Każdy `POST` ustawień musi mieć nagłówek `X-Implab: 1`** (bez niego 403). Strona innej witryny nie może go dodać
  bez zgody Imp Nexus (CORS), a Imp Nexus takiej zgody nigdy nie daje. Dlatego taka strona nie zmieni ustawień przez
  przeglądarkę kogoś w sieci Imp Nexus, także gdy PIN-u nie ma.
- Zapis odpowiada `{"saved":true}`, niepoprawna wartość 400 (`{"error":"invalid"}`), nieudany zapis 500
  (`{"error":"not_saved"}`).
- Hasła są tylko zapisywane, nigdy odsyłane. Hasło własnej sieci wpisuje użytkownik: strona nie ma losowego, bo
  pokazać je mógłby tylko ekran.
- Ustawienia zapisują te same funkcje co ekran, więc zdarzenia są te same (`setting_changed setting=…`, `pin_set`,
  `pin_removed`).
