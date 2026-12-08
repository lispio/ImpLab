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
| `GET /local/v1/settings` | `{"wifi":"off"\|"client"\|"ap","network":…\|null,"ap":…,"ap_name":"implab-xxxx","ap_password":…,"pin":…,"screen":…,"time":"2026-12-08T16:05:12+01:00"\|null,"utc_offset_min":60,"dst":"none"\|"eu"\|"us","name":…}`: tryb Wi-Fi, nazwa sieci, do której Imp Nexus się łączy, czy ten firmware ma własną sieć, jej nazwa, czy jej hasło i PIN są ustawione, czy Imp Nexus ma ekran, czas lokalny z przesunięciem jak w plikach (`null`, gdy zegar nie jest ustawiony), strefa czasowa, nazwa Imp Nexus; nigdy hasło |
| `POST /local/v1/settings` | cały formularz naraz (pola niżej); `{"saved":true,"login":…}`, `login` true, gdy po zmianie PIN-u trzeba się zalogować; jedno pole niepoprawne: nic nie jest zapisane, 400 `{"error":"invalid","field":…}` |
| `POST /local/v1/setup/end` | *Finish*: koniec trybu konfiguracji, Wi-Fi według ustawień; 404 `not_setup` poza nim |
| `GET /local/v1/info` | to, co *Info* na ekranie: `{"firmware":…,"uptime_s":…,"card":"ok"\|"absent"\|"no_fat"\|"error"\|"newer"\|"none","queued":…,"lost":…,"settings_newer":…}`, z kartą `ok` też `card_mb`, `free_kb`, `data_bytes`, `limit_bytes`, `level` (`ok`, `warning`, `critical`) i `next_seq`; bez `hw_id` (identyfikator płytki z MAC) |
| `GET /local/v1/seclog[?before=N]` | dziennik bezpieczeństwa z flasha, 5 wpisów od najnowszego (albo poniżej numeru N): `{"first":…,"next":…,"newer":…,"entries":[{"seq":…,"time":…,"uncertain":…,"event":…,"code":…,"detail":…}]}` |
| `GET /local/v1/recent/events`, `/recent/log` | ostatnie zdarzenia albo wiersze logu z RAM, od najnowszych, jako tekst (`text/plain`); całe pliki: lista plików karty |
| `GET /local/v1/nodes` | kafelki węzłów z *Home*, w kolejności ekranu: `[{"id":…,"name":…,"offline":…,"active":…,"interval_s":…\|null,"last":moment\|null,"contact_s":…\|null,"error":{"code":"E1201","text":…}\|null,"warnings":[{"quantity":0,"short":"Temp","kind":"above"\|"below"}],"quantities":[wielkość, wielkość]}]`: `active` nie milczy, `contact_s` kontakt bez przerwy, `quantities` dwie pierwsze |
| `GET /local/v1/node?id=N` | jeden węzeł, to, co pokazują jego ekran i *Node info*: `{"id","name","uuid","place","of","info":{"type","description","firmware","build","board","link","power"}\|null,"active","last","rssi","received","counter","contact_s","report":{"up","down","sent","unacked","at"}\|null,"status":{"firmware","uptime_s","interval_s","power","rssi","at"}\|null,"command_waiting","command_result":{"command","result":{"code","text"}}\|null,"interval_s","silent_s","no_data_n","offline","error":{"code","text","since"}\|null,"past_error":{…,"since","end"}\|null,"past_warning":{"quantity","kind","limit","since","end"}\|null,"quantities":[…]}`; 400 zły `id`, 404 nieznany węzeł |
| `POST /local/v1/node/name` (`id=…&name=…`), `/node/forget` (`id=…[&here=yes]`) | jak na ekranie węzła: nowa nazwa (zasady ekranu), `{"saved":true}`; zapominanie: węzeł, który nadaje, dostaje polecenie `forget` (`{"forget":"waiting"}`; `GET /node` pokazuje `command_waiting`, potem 404, gdy węzeł potwierdził), milczący albo `here=yes` zostaje usunięty tylko na Imp Nexus (`{"forget":"removed"}`); 400 zły `id`, `name` albo `here`, 404 nieznany węzeł |
| `POST /local/v1/node/command` (`id=…&command=ping`\|`set_interval&interval=…`) | jak *Node settings* na ekranie: polecenie do węzła, wysłane po jego następnej wiadomości (zastępuje czekające), `{"saved":true}`; `GET /node` pokazuje `command_waiting`, potem `command_result`; `interval` 2–3600 s, tylko z `set_interval`; 400 zły `id`, `command` albo `interval`, 404 nieznany węzeł |
| `POST /local/v1/node/warnings` (`id=…&no_data_n=…[&offline=yes]&q0_above=…&q0_below=…&q0_hysteresis=…&q0_delay_s=…&q1_…`) | jak *Node settings → Warnings* na ekranie, cały węzeł naraz: pola `q<i>_` dla każdej wielkości z listy węzła (pusty próg jest wyłączony, pusta histereza albo opóźnienie to 0), liczby z co najwyżej tyloma miejscami po przecinku, ile ma wielkość, tak jak wpisane; `no_data_n` 1–10, `delay_s` 0–3600; `{"saved":true}`, zdarzenia `setting_changed` (i `node_offline`, `node_online`); 400 podaje pierwsze niepoprawne pole (`q0_below` także, gdy min nie jest poniżej max) |
| `POST /local/v1/node/move` (`id=…&dir=-1`\|`1`) | jak *Settings → Nodes* na ekranie: węzeł o jedno miejsce wcześniej albo później w kolejności ekranu (*Home*, `GET /nodes`), `{"saved":true}`; 409 `edge`, gdy już jest pierwszy albo ostatni; `GET /node` podaje `place` (od 1) i `of` |
| `GET /local/v1/node/history?id=…[&kind=all`\|`warnings`\|`errors][&older=yes]` | historia węzła z karty (`EVENTS.CSV`) jak ekran *History*: `{"node_id":…,"kind":"all","newest":…,"older":…,"periods":[{"type":"error"\|"warning"\|"no_data"\|"offline","code":"E1201","what":"E1201 read error (i2c0-38)","when":"11-25 10:06:00 - 10:07:00 (1 min 0 s)","still_on":…}]}`, po 4 okresy od najnowszych; `older=yes` czyta dalsze po ostatniej stronie tego samego węzła i filtra (inaczej od najnowszych); `newest`: strona zaczyna się od najnowszych, `older`: mogą być starsze; 503 `no_card`, 500 `card` przy błędzie karty |
| `GET /local/v1/node/chart?id=…&q=…[&range=1h`\|`24h`\|`7d]` | wykres wielkości `q` (miejsce na liście węzła; `GET /node` podaje `chart` każdej wielkości) z karty, jak ekran *Chart*: `{"node_id","quantity","name","unit","decimals","range","start":"2026-11-27T11:31:00","step_s","points","above","below","min","avg","max","values":[[avg,min,max]\|null,…]}`; liczby całkowite z `decimals`, jak w plikach (2481 przy 2: 24.81); `start`: czas lokalny początku punktu 0; `null`: brak danych (przerwa); 400 `q` dla wielkości bez wykresu (`uptime`), 409 `time_not_set`, 503 `no_card`, 500 `card` |
| `GET /local/v1/warnings` | lista *Warnings* z ekranu, w tej samej kolejności (najpierw błędy, potem progi, potem brak danych): `{"time_set":…,"count":N,"error":…,"warnings":[{"node_id":…,"node":"Cellar"\|null,"type":"error"\|"threshold"\|"no_data"\|"web_open"\|"settings_newer"\|"card_newer"\|"card_failed","text":…,"since":{"time","ago_s"}\|null}]}`; `node` null i `node_id` 0: wpis samego Imp Nexus; `error`: pierwszy wpis to błąd (na czerwono); `time_set`: czy zegar jest ustawiony (*Set time* na pasku ekranu) |
| `GET /local/v1/join` | okno dołączania *Add node*: `{"state":"closed"\|"open"\|"joining"\|"done"\|"failed","left_s":…,"node_id":…\|null,"error":{"code","text"}\|null,"requests":[{"uuid":…,"type":"IL-TH1","rssi":…,"known":…}]}`; prośby tylko, gdy okno jest otwarte; `type` pochodzi z prośby, która nie jest podpisana: tylko etykieta |
| `POST /local/v1/join/open`, `/join/close`, `/join/accept` (`uuid=…`) | *Add node* jak na ekranie: otwiera okno 2 min, zamyka je, akceptuje węzeł o tym `node_uuid`; odpowiedź to okno jak po `GET`; 400 zły `uuid`, 404 węzeł (już) nie prosi, 409 `not_open` |

- Odpowiedzi o węzłach:
  - chwila to `{"time":"2026-12-08T16:05:12+01:00"|null,"ago_s":5}`: czas lokalny Imp Nexus (`null`, gdy zegar nie
    jest ustawiony) i jak dawno;
  - wielkość to `{"quantity":"relative_humidity","name":"Humidity","short":"Hum","unit":"%RH","value":"46.8"|null}`:
    jej nazwa z listy węzła, nazwy i jednostka jak na ekranie, ostatnia wartość jako tekst z jej miejscami po
    przecinku (`uptime` jako `3d 04:12:09 ALM`); `null` bez danych (`--` na ekranie). W `/node` także `sensor`,
    `model`, `decimals`, reguła ostrzeżenia `above`, `below` (`null`: nie ustawiona), `hysteresis`, `delay_s` oraz
    `warning`: `{"kind","since"}` albo `null`;
  - ostatnie wartości przychodzą z wiadomościami węzłów przez BLE; klucz węzła nigdy nie opuszcza Imp Nexus.
- Ustawienia i pliki wymagają sesji: 401 bez niej, 409, gdy ma ją inne urządzenie. Bez PIN-u strona jest otwarta i
  sesji nie potrzeba.
- W trybie konfiguracji (Imp Nexus bez ekranu, BOOT 5 s, [pierwsza konfiguracja](devices.md#pierwsza-konfiguracja))
  ustawienia nie wymagają sesji, a pliki, *Info*, dzienniki, węzły, ich historia i wykresy, zmiana nazwy, zapominanie, kolejność, polecenia i ostrzeżenia, lista *Warnings* oraz *Add node* dostają 403 `{"error":"setup"}`.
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
  | `name` | nazwa Imp Nexus, zasady jak na ekranie (do 20 liter, cyfr, spacji i `_ . -`, nie od `-`); puste: ustawiona zostaje |

- Najpierw sprawdzane są wszystkie pola, potem zapis w kolejności: strefa, czas (zdarzenie `time_set by=web ip=…
  uptime=N`, źródło zegara: użytkownik), nazwa, sieć, hasło własnej sieci, PIN, tryb. Wi-Fi
  startuje od nowa raz, po odpowiedzi, i tylko gdy zmieniło się to, czego używa (tryb, sieć w trybie `client`,
  hasło w trybie `ap`). Nieudany zapis we flashu daje 500 (`{"error":"not_saved"}`); to, co zapisało się
  wcześniej, zostaje.
- Hasła są tylko zapisywane, nigdy odsyłane. Hasło własnej sieci wpisuje użytkownik: strona nie ma losowego, bo
  pokazać je mógłby tylko ekran.
- Ustawienia zapisują te same funkcje co ekran, więc zdarzenia są te same (`setting_changed setting=…`, `pin_set`,
  `pin_removed`).
