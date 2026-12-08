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
| `GET /local/v1/session` | `{"access":"open"\|"ok"\|"login"\|"busy"\|"setup"}`, wersja firmware dopiero po zalogowaniu; w trybie konfiguracji też `setup_s`, sekundy do końca |
| `POST /local/v1/login` (`pin=…`) | 200 i ciasteczko; 401 zły PIN; 429 czekaj (`wait_s`); 409 zajęte |
| `POST /local/v1/logout` | koniec sesji |
| `GET /local/v1/files[?dir=DATA/2026]` | lista plików (JSON): `[{"path":…,"size":…}, {"path":"DATA/2026","dir":true}]` |
| `GET /local/v1/file?path=…` | pobranie pliku z listy |
| `GET /local/v1/settings` | `{"wifi":"off"\|"client"\|"ap","network":…\|null,"ap":…,"ap_name":"implab-xxxx","ap_password":…,"pin":…,"screen":…,"time":"2026-12-08T16:05:12+01:00"\|null,"utc_offset_min":60,"dst":"none"\|"eu"\|"us"}`: tryb Wi-Fi, nazwa sieci, do której Imp Nexus się łączy, czy ten firmware ma własną sieć, jej nazwa, czy jej hasło i PIN są ustawione, czy Imp Nexus ma ekran, czas lokalny z przesunięciem jak w plikach (`null`, gdy zegar nie jest ustawiony), strefa czasowa; nigdy hasło |
| `POST /local/v1/settings` | cały formularz naraz (pola niżej); `{"saved":true,"login":…}`, `login` true, gdy po zmianie PIN-u trzeba się zalogować; jedno pole niepoprawne: nic nie jest zapisane, 400 `{"error":"invalid","field":…}` |
| `POST /local/v1/setup/end` | *Finish*: koniec trybu konfiguracji, Wi-Fi według ustawień; 404 `not_setup` poza nim |

- Ustawienia i pliki wymagają sesji: 401 bez niej, 409, gdy ma ją inne urządzenie. Bez PIN-u strona jest otwarta i
  sesji nie potrzeba.
- W trybie konfiguracji (Imp Nexus bez ekranu, BOOT 5 s, [pierwsza konfiguracja](devices.md#pierwsza-konfiguracja))
  ustawienia nie wymagają sesji, a pliki dostają 403 `{"error":"setup"}`.
- **Każdy `POST` ustawień musi mieć nagłówek `X-Implab: 1`** (bez niego 403). Strona innej witryny nie może go dodać
  bez zgody Imp Nexus (CORS), a Imp Nexus takiej zgody nigdy nie daje. Dlatego taka strona nie zmieni ustawień przez
  przeglądarkę kogoś w sieci Imp Nexus, także gdy PIN-u nie ma.
- Pola `POST /local/v1/settings` (formularz `application/x-www-form-urlencoded`):

  | Pole | Znaczenie |
  |---|---|
  | `mode` | wymagane: `off`, `client` albo `ap` (`ap` tylko z własną siecią w firmware i z jej hasłem); `client` wymaga sieci (zapisanej albo podanej) |
  | `ssid`, `password` | nowa sieć do połączenia, wpisana ręcznie: bez hasła sieć otwarta, z hasłem WPA2 (także sieci mieszane WPA2/WPA3; samego WPA3 tak się nie ustawi); puste: zapisana sieć zostaje |
  | `forget=yes` | zapomina sieć do połączenia (nie razem z `ssid`) |
  | `ap_password` | nowe hasło własnej sieci, 8–63 znaki, wpisane przez użytkownika; puste: ustawione zostaje |
  | `pin` | nowy PIN (4–8 cyfr); sesja się kończy |
  | `pin_remove=yes` | usuwa PIN (nie razem z `pin`) |
  | `utc` | zegar z przeglądarki: sekundy od 1970 UTC (lata 2000–2099); puste: zegar bez zmian |
  | `time` | albo czas lokalny wpisany przez użytkownika, `YYYY-MM-DDTHH:MM:SS`, w strefie zapisanej razem z nim (nie razem z `utc`) |
  | `utc_offset_min` | strefa: minuty od UTC, od −720 do 840 co 15; puste: ustawiona zostaje |
  | `dst` | reguła czasu letniego: `none`, `eu`, `us`; puste: ustawiona zostaje |

- Najpierw sprawdzane są wszystkie pola, potem zapis w kolejności: strefa, czas (zdarzenie `time_set by=web ip=…
  uptime=N`, źródło zegara: użytkownik), sieć, hasło własnej sieci, PIN, tryb. Wi-Fi
  startuje od nowa raz, po odpowiedzi, i tylko gdy zmieniło się to, czego używa (tryb, sieć w trybie `client`,
  hasło w trybie `ap`). Nieudany zapis we flashu daje 500 (`{"error":"not_saved"}`); to, co zapisało się
  wcześniej, zostaje.
- Hasła są tylko zapisywane, nigdy odsyłane. Hasło własnej sieci wpisuje użytkownik: strona nie ma losowego, bo
  pokazać je mógłby tylko ekran.
- Ustawienia zapisują te same funkcje co ekran, więc zdarzenia są te same (`setting_changed setting=…`, `pin_set`,
  `pin_removed`).
