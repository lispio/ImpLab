# Imp Lab — firmware

*[English version](firmware.en.md)*

> Część [architektury](architecture.md).

## Warstwy

```mermaid
flowchart TB
  APP[app — składa urządzenie<br/>start, wątki, połączenie modułów i sprzętu]
  LIB[lib — logika<br/>przechowywanie, czujniki, ImpTalk, węzły, zdarzenia, strona lokalna]
  UI[ui — ekrany LVGL<br/>dotyk / enkoder]
  Z[Zephyr RTOS<br/>sensor, fs, settings, net, crypto, LVGL, BLE]
  BRD[boards — overlaye devicetree i Kconfig]

  APP --> LIB
  APP --> UI
  LIB --> Z
  UI --> Z
  BRD -. konfiguruje .-> Z
```

Większość warstwy sprzętowej zapewnia Zephyr:

| Potrzeba | Podsystem Zephyr |
|---|---|
| Czujniki | Sensor API i sterowniki z drzewa Zephyr |
| Przechowywanie odczytów | system plików na karcie SD (FATFS) |
| Tożsamość i sekrety | podsystem `settings` |
| Kryptografia | mbedTLS / PSA Crypto, `entropy` |
| Sieć | stos sieciowy Zephyr, gniazda TLS |
| Czas | SNTP |
| Ekran, dotyk, enkoder | LVGL, podsystem `input` (kontrolery dotyku, `gpio-qdec`) |
| Strona lokalna | serwer HTTP Zephyr, mDNS |
| BLE (telefon, węzły) | stos Bluetooth Zephyr |
| Testy | ztest, Twister, `native_sim` |

Jedno repo z dwiema aplikacjami Zephyr (`app/nexus`, `app/nodes/IL-TH1`) i wspólnym kodem czujników
oraz formatem wiadomości węzłów.

## Struktura kodu

**Aplikacja tylko składa całość, logika jest w `lib/`.**

- `app/nexus/` i `app/nodes/IL-TH1/` zawierają start, konfigurację (`prj.conf`, `boards/`), wątki i połączenie modułów
  ze sobą oraz ze sprzętem z devicetree. Nie zawierają logiki, którą trzeba testować.
- `lib/<moduł>/` zawiera logikę: każdy moduł to osobna biblioteka włączana opcją Kconfig (`CONFIG_IMPLAB_<MODUŁ>`),
  z publicznym nagłówkiem w `include/implab/<moduł>.h` i testami w `tests/lib/<moduł>/`.
- Dzięki temu ta sama logika jest dostępna dla Imp Nexus, węzła i testów, a testy na `native_sim` sprawdzają moduł
  bez budowania całej aplikacji.
- Moduł w `lib/` nie zależy od aplikacji ani od konkretnej płytki; sprzęt dostaje przez API Zephyr albo przez
  parametry od aplikacji.

Ogólna struktura repo jest w [architekturze](architecture.md#struktura-repo). Podział na moduły:

```text
app/
├── nexus/                   # składa Imp Nexus: start, wątki, połączenie modułów i sprzętu
│   ├── CMakeLists.txt
│   ├── prj.conf
│   ├── VERSION
│   ├── *.conf               # dodatki i pomiary (konfiguracja buildu)
│   ├── boards/              # <płytka>.overlay + <płytka>.conf
│   └── src/
└── nodes/IL-TH1/            # składa węzeł IL-TH1: tabela czujników i własna pętla
    ├── prj.conf, Kconfig, VERSION, *.conf
    ├── boards/
    └── src/

lib/                         # logika (każdy katalog = moduł z testami w tests/lib/<moduł>/)
├── value/                   # liczby całkowite ze skalą
├── boot_delay/              # opóźnienie startu dla testów na płytce
├── clock/                   # zegar UTC, strefa czasowa i czas letni, zapis czasu ISO 8601
├── config/                  # ustawienia we flash, PIN
├── wifi/                    # połączenie Wi-Fi, DHCP, SNTP
├── web/                     # lokalna strona: serwer HTTPS, własny klucz i certyfikat
├── setup/                   # bez ekranu: tryb konfiguracji (BOOT 5 s), dioda stanu
├── events/                  # zdarzenia i log w RAM, backend logów, okresy historii węzła
├── seclog/                  # log bezpieczeństwa we flash
├── reset/                   # przyczyna startu jako jeden z kilku powodów, kody E4501–E4503 i E2501–E2503
├── warnings/                # reguły ostrzeżeń: progi, histereza, opóźnienie
├── sysmon/                  # stan Imp Nexus jako odczyty czujnika sys
├── storage/                 # zapis na karcie, seq, limit, wątek karty, odczyt od końca, podsumowania .SUM,
│                            # wykresy
├── sensors/                 # czujniki jako wielkości: modele, odczyt, lista wielkości
├── imptalk/                # format i kryptografia wiadomości węzłów
├── nodes/                   # rejestr węzłów, historia NODES.CSV, stan błędów
├── nodes_ble/               # strona Imp Nexus: nasłuch BLE, dołączanie
├── node/                    # wspólne życie węzła: zestaw funkcji dla własnej pętli, transport BLE
├── node_state/              # strona węzła: node_uuid, klucz, licznik
├── node_events/             # kolejka zdarzeń węzła czekających na Imp Nexus
└── rf_switch/               # przełącznik anteny XIAO ESP32-C6
```

### Węzeł: `lib/node` i `lib/sensors`

**Wspólny kod węzła to zestaw funkcji, nie szkielet.** Aplikacja węzła pisze własną pętlę i wywołuje funkcje
z [`include/implab/node.h`](../include/implab/node.h) tam, gdzie ich potrzebuje:

| Funkcja | Co robi |
|---|---|
| `implab_node_start(build, list, len)` | stan we flash, wersja, build i `node_uuid` w logu, radio, dioda i przycisk BOOT; inna lista wielkości niż przy dołączaniu oznacza ponowne dołączanie |
| `implab_node_join()` | prośba o dołączenie, aż użytkownik przyjmie węzeł na Imp Nexus |
| `implab_node_measure(sensors, n, &r)` | odczyt czujników do wiadomości: wartości albo wpis błędu dla każdego czujnika |
| `implab_node_send(&r)` | najpierw to, co czeka: informacje o węźle, zdarzenia z kolejki, raport łącza; potem podpis i wysłanie odczytów |
| `implab_node_listen()` | do 3 okien odbioru: potwierdzenie albo polecenie Imp Nexus (odpowiedź statusem) |
| `implab_node_interval(domyślny)` | odstęp ustawiony przez Imp Nexus, a bez niego domyślny |

- Transport (BLE) jest ukryty za wewnętrznym `lib/node/transport.h` i wybierany
  w Kconfig (`CONFIG_IMPLAB_NODE_BLE`); funkcje węzła nie mają w nazwie ani parametrach nic o radiu.
- `lib/sensors` opisuje czujniki jako wielkości: *wielkość* (nazwa, kanał Zephyra albo funkcja, miejsca po
  przecinku, zakres poprawnych wartości), *model* (np. AHT10 z listą wielkości, opisany raz w
  [`lib/sensors/models.c`](../lib/sensors/models.c)) i *czujnik* (urządzenie z devicetree, miejsce jak `i2c0-38`,
  model). Z tabeli czujników powstaje lista wielkości wysyłana przy dołączaniu.
- Czujnik działa w całości albo wcale: gdy któraś jego wielkość się nie odczyta albo wyjdzie poza zakres,
  węzeł zamiast wartości tego czujnika wysyła jeden wpis błędu (np. `E1201`), a pozostałe czujniki wysyłają swoje
  wartości normalnie. Np. czujnik `sys` (temperatura układu i czas pracy) bez czujnika temperatury układu wysyła
  `E1101`.
- Lista wielkości pochodzi z konfiguracji buildu, a nie z tego, które czujniki odpowiedziały: brak czujnika
  przy starcie daje błąd `E1101`, a nie krótszą listę (inna lista oznaczałaby ponowne dołączanie).

#### Nowy typ węzła

1. Nowy katalog `app/nodes/<kod typu>/` (wzór: [`app/nodes/IL-TH1/`](../app/nodes/IL-TH1/)): `CMakeLists.txt`, `prj.conf`
   z `CONFIG_IMPLAB_NODE=y`, kodem typu `CONFIG_IMPLAB_NODE_TYPE` ([nazwy typów](devices.md#typy-węzłów-i-ich-nazwy);
   zły kod zatrzymuje build) i sterownikami czujników, `boards/<płytka>.overlay` z czujnikami i aliasami,
   `src/main.c` z tabelą czujników i pętlą.
2. Czujnik nowego modelu: model w [`lib/sensors/models.c`](../lib/sensors/models.c) (wielkości, kanały, miejsca
   po przecinku, zakres) i jego deklaracja w [`include/implab/sensors.h`](../include/implab/sensors.h). Źródło,
   które nie jest kanałem Zephyra (licznik, czas trwania), to funkcja odczytu w modelu.
3. Inny rytm niż stały odstęp (zdarzenie, paczka odczytów): własna pętla z tymi samymi funkcjami; wspólny kod
   nie narzuca harmonogramu.
4. Pozycja na liście aplikacji zadania **Build** (lista `app` w [`.vscode/tasks.json`](../.vscode/tasks.json), z kodem
   typu w nazwie) i scenariusz `implab.node.<kod typu>` w `sample.yaml` (build dla płytki).
5. Wpis w tabeli typów węzłów ([devices](devices.md#typy-węzłów-i-ich-nazwy): kod, opis, czujniki, płytka, wersje).

- Węzeł może powstać także bez `lib/node` (inny system, inny mikrokontroler): wystarczy, że mówi ImpTalk
  z Imp Nexus. Format wiadomości i dołączania jest w [`include/implab/imptalk.h`](../include/implab/imptalk.h)
  i [`imptalk_ble.h`](../include/implab/imptalk_ble.h), a kody wyników w
  [`errors.h`](../include/implab/errors.h).

## Konfiguracja buildu

Build składa konfigurację z kilku plików w tej kolejności, a późniejszy plik nadpisuje wartość z wcześniejszego:

1. `prj.conf` aplikacji: wspólny dla wszystkich płytek;
2. `boards/<płytka>.conf`: tylko dla danej płytki (sprzęt, pamięć, stosy z pomiaru);
3. pliki z `EXTRA_CONF_FILE`: dodatki i pomiary, w podanej kolejności.

Piny i sprzęt opisuje osobny plik devicetree `boards/<płytka>.overlay` ([sprzęt](hardware.md)). Wartości domyślne
opcji Imp Lab są w `Kconfig` modułów (`lib/<moduł>/Kconfig`, `ui/Kconfig`) i aplikacji. Każda opcja Zephyra
w plikach `.conf` ma komentarz z powodem albo pomiarem.

**`EXTRA_CONF_FILE`** to lista plików oddzielonych `;`, a przy kilku plikach cała wartość jest w cudzysłowie:
`"-DEXTRA_CONF_FILE=stacks.conf;web.conf;web_probe.conf"`. Kolejność ma znaczenie, bo późniejszy plik wygrywa:
`web_probe.conf` skraca odstęp raportu stosów z `stacks.conf` z 10 min do 1 min. **Pusta wartość**
(`-DEXTRA_CONF_FILE=`) oznacza build podstawowy, bez dodatków. CMake pamięta `EXTRA_CONF_FILE` w katalogu buildu,
dlatego każda pozycja listy **Build** podaje go jawnie, także pusty; inaczej build bez niego zostawiłby dodatek
z poprzedniego buildu. Przy ręcznym `west build` zmiana wariantu potrzebuje `-p always`.

**`EXTRA_DTC_OVERLAY_FILE`** działa tak samo dla devicetree: pliki overlay aplikacji nakładane po
`boards/<płytka>.overlay`, pusty bez nich. Ma go Imp Nexus bez ekranu (`headless.overlay`). CMake też go pamięta,
dlatego każda pozycja listy **Build** podaje go jawnie, także pusty.

### Pliki konfiguracji

**Imp Nexus** ([`app/nexus/`](../app/nexus/)):

| Plik | Rodzaj | Co ustawia |
|---|---|---|
| `prj.conf` | wspólny | logi; ekran i LVGL (pula 22 KB, tylko używane widżety i formaty rysowania); moduły Imp Lab: UI, zdarzenia, ustawienia we flash, dziennik bezpieczeństwa, węzły; kanarki stosu |
| `boards/xiao_esp32c6_esp32c6_hpcore.conf` | płytka | sprzętowa ochrona stosu; SPI i I2C ekranu; karta SD bez automatycznego formatowania; zapis na kartę i odczyty `sys`; Wi-Fi jako klient; BLE do węzłów; sterta jądra 80 KB; stosy wątków z pomiaru; dziennik bezpieczeństwa 64 wpisy |
| `boards/native_sim_native_64.conf` | płytka (PC) | większa pula LVGL do podglądu UI na PC (64-bitowe wskaźniki) |
| `boards/<płytka>.overlay` | devicetree | piny ekranu, dotyku, karty i aliasy Imp Lab ([sprzęt](hardware.md#imp-nexus)) |
| `web.conf` | dodatek | strona lokalna HTTPS i własna sieć: TLS (wersje, szyfry), serwer HTTP, nazwa `implab-xxxx.local` (mDNS), więcej buforów sieci, większe stosy ([dodatki](#dodatki-firmwareu)) |
| `headless.conf` | dodatek, z `web.conf` i `headless.overlay` | Imp Nexus bez ekranu: bez wyświetlacza, dotyku, LVGL i ekranów (`ui/`), strona zawsze włączona, tryb konfiguracji (BOOT 5 s) ([dodatki](#dodatki-firmwareu)) |
| `headless.overlay` | dodatek devicetree | bez modułu ekranu: czytnik kart sam na SPI (CS D7), AHT10 na I2C ([sprzęt](hardware.md#imp-nexus-bez-ekranu)) |
| `budget.conf` | tylko build, nigdy nie wgrywany | razem z `web.conf` dokłada klienta TLS serwera, DNS, SNTP i pełne BLE, żeby raport buildu pokazał RAM i flash pełnego Imp Nexus (`CONFIG_IMPLAB_BUDGET_PROBE`, [bilans pamięci](#testy-i-analiza)) |
| `stacks.conf` | pomiar | co 10 min zużycie stosów wszystkich wątków w logu; większe bufory logu |
| `web_probe.conf` | pomiar, z `stacks.conf` i `web.conf` | co 30 s sterta libc (mbedTLS) i bufory sieci w logu; stosy co minutę |
| `tls_probe.conf` | pomiar | łączy się z `https://impcauldron.com/` (TLS 1.2 i 1.3) i podaje szczyt sterty mbedTLS (`CONFIG_IMPLAB_TLS_PROBE`) |
| `Kconfig` | opcje aplikacji | `IMPLAB_BUDGET_PROBE`, `IMPLAB_TLS_PROBE`, włączane tylko przez pliki wyżej |
| `sample.yaml` | scenariusze Twister | [warianty builda](#warianty-builda) |

**Węzeł IL-TH1** ([`app/nodes/IL-TH1/`](../app/nodes/IL-TH1/)):

| Plik | Rodzaj | Co ustawia |
|---|---|---|
| `prj.conf` | wspólny | kod typu `IL-TH1` i opis; moduł węzła; BLE: rozgłaszanie odczytów, nasłuch poleceń, połączenie do dołączania; kanarki stosu |
| `boards/xiao_esp32c6_esp32c6_hpcore.conf` | płytka | sprzętowa ochrona stosu |
| `boards/<płytka>.overlay` | devicetree | czujnik, dioda, BOOT ([sprzęt](hardware.md#węzeł-il-th1)) |
| `link.conf` | pomiar | raport łącza (`S0301`) co minutę zamiast co godzinę |
| `stacks.conf` | pomiar | co 10 min zużycie stosów w logu |
| `Kconfig` | opcje aplikacji | `IMPLAB_NODE_SEND_S` ([opcje](#opcje-imp-lab-do-zmiany)) |
| `sample.yaml` | scenariusze Twister | [warianty builda](#warianty-builda) |

### Warianty builda

| Aplikacja | `EXTRA_CONF_FILE` | `EXTRA_DTC_OVERLAY_FILE` | Pozycja listy **Build** | Scenariusz Twister | Do czego | Uwagi |
|---|---|---|---|---|---|---|
| Imp Nexus | pusty | pusty | *Imp Nexus* | `implab.nexus` (XIAO i native_sim) | zwykły firmware | na PC to samo w zadaniu **UI on PC** |
| Imp Nexus | `web.conf` | pusty | *Imp Nexus + web page and own network (web.conf)* | `implab.nexus.web` | firmware ze stroną lokalną i własną siecią | dodatek, więcej RAM-u ([dodatki](#dodatki-firmwareu)) |
| Imp Nexus | `web.conf;headless.conf` | `headless.overlay` | *Imp Nexus without a screen: web page, card reader and AHT10 (…)* | `implab.nexus.headless` | Imp Nexus bez ekranu | okrojona wersja tej samej aplikacji, ten sam numer wersji; inny sprzęt, więc własna rola w familiar (`nexus-headless`) |
| Imp Nexus | `stacks.conf;web.conf;web_probe.conf` | pusty | *Imp Nexus + web.conf, measurement: memory and stacks in the log (…)* | `implab.nexus.web_probe` | pomiar pamięci strony | pomiar: wgrywany tylko na czas testu |
| Imp Nexus | `stacks.conf` | pusty | *Imp Nexus, measurement: stacks in the log (stacks.conf)* | `implab.nexus.stacks` | pomiar stosów | pomiar: tylko na czas testu, po zmianach wątków, Wi-Fi albo BLE |
| Imp Nexus | `tls_probe.conf` | pusty | *Imp Nexus, measurement: TLS client memory (tls_probe.conf)* | `implab.nexus.tls_probe` | pomiar pamięci TLS klienta | pomiar: tylko na czas testu; potrzebuje Wi-Fi z internetem |
| Imp Nexus | `web.conf;budget.conf` | pusty | brak | `implab.nexus.budget` | bilans pamięci | tylko build przy zadaniu **Test**, nigdy nie wgrywany, dlatego bez pozycji **Build** |
| węzeł | pusty | pusty | *node IL-TH1 (temperature and humidity, AHT10)* | `implab.node.IL-TH1` | zwykły firmware | |
| węzeł | `link.conf` | pusty | *node IL-TH1, measurement: link every minute (link.conf)* | `implab.node.IL-TH1.link` | raport łącza co minutę | pomiar: do sprawdzenia łącza w danym miejscu |
| węzeł | `stacks.conf` | pusty | *node IL-TH1, measurement: stacks in the log (stacks.conf)* | `implab.node.IL-TH1.stacks` | pomiar stosów | pomiar: tylko na czas testu |

### Dodatki firmware'u

Funkcje, na które słabsza płytka nie ma pamięci, są dodatkiem: osobny plik `.conf` w aplikacji, który włącza je w
Kconfig razem z ich ustawieniami. Rdzeń ma je domyślnie wyłączone. Dla Imp Nexus to strona lokalna z własną siecią
(`app/nexus/web.conf`):

```
west build -p always -b xiao_esp32c6/esp32c6/hpcore ImpLab/app/nexus -d build/xiao -- -DEXTRA_CONF_FILE=web.conf
```

W VS Code to pozycja *Imp Nexus + web page and own network (web.conf)* zadania **Build**. Ekrany pokazują tylko to, co jest
w firmware (`CONFIG_IMPLAB_UI_WEB`, `CONFIG_IMPLAB_UI_WIFI_AP`); bez biblioteki Wi-Fi, czyli w podglądzie UI i testach,
pokazują wszystko. Twister buduje oba warianty (`implab.nexus`, `implab.nexus.web`) i testuje oba ekrany oraz Wi-Fi
(`implab.ui.screens.basic`, `implab.lib.wifi.no_ap`). Bilans pamięci (`implab.nexus.budget`) liczy pełnego Imp Nexus,
czyli z `web.conf`.

**Imp Nexus bez ekranu** to okrojona wersja tej samej aplikacji, z tym samym numerem wersji: dodatki `web.conf`
i `headless.conf` oraz devicetree `headless.overlay`. `headless.conf` wyłącza wyświetlacz, dotyk, LVGL i ekrany
(`CONFIG_IMPLAB_UI`); `main.c` uruchamia wtedy kartę bez wstrzymywania ekranu (karta jest sama na swojej magistrali).
Reszta jest taka sama jak w Imp Nexus ze stroną, ale strona jest zawsze włączona (`CONFIG_IMPLAB_WEB_ALWAYS_ON`):
bez ekranu nie ma przełącznika, a strona to jedyna droga do ustawień. Do niej prowadzi tryb konfiguracji
(`CONFIG_IMPLAB_SETUP`, [`lib/setup`](../lib/setup/)): BOOT przytrzymany przez 5 s otwiera otwartą sieć i
ustawienia bez logowania ([pierwsza konfiguracja](devices.md#pierwsza-konfiguracja)); ten moduł steruje też diodą.
Linie LVGL z `prj.conf` nic tam nie zmieniają: Kconfig ostrzega, że
dostały wartość, a wyszło `n`; to oczekiwane i nie przerywa buildu.

```
west build -p always -b xiao_esp32c6/esp32c6/hpcore ImpLab/app/nexus -d build/xiao -- \
  "-DEXTRA_CONF_FILE=web.conf;headless.conf" -DEXTRA_DTC_OVERLAY_FILE=headless.overlay
```

**Nowy dodatek albo wariant builda** zawsze dostaje: plik `.conf` w aplikacji, pozycję na liście zadania **Build** (z
jawnym `EXTRA_CONF_FILE` i `EXTRA_DTC_OVERLAY_FILE`; bez niej tylko build, którego nigdy się nie wgrywa, jak
`budget.conf`), scenariusz Twister,
wiersz w tabelach wyżej, opis w dokumentacji (co włącza, ile kosztuje RAM-u i flasha, co znika z ekranów bez niego, jak
go zbudować) i wpis `[[variants.app]]` w [`familiar.toml`](../familiar.toml) z tym samym katalogiem, `EXTRA_CONF_FILE`
(`conf`), `EXTRA_DTC_OVERLAY_FILE` (`overlay`) i opisem co pozycja listy Build (`scripts/check-variants.py` porównuje obie listy).

### Opcje Imp Lab do zmiany

Moduły włącza się w plikach z tabeli wyżej. Tu są wartości, które można zmienić we własnym `.conf` albo
w `boards/<płytka>.conf` (każda opcja z przedrostkiem `CONFIG_`).

| Opcja | Domyślnie (zakres) | Co robi | Uwagi |
|---|---|---|---|
| **Węzeł** | | | |
| `IMPLAB_NODE_SEND_S` | 10 s (2–3600) | odstęp odczytów | Imp Nexus może go zmienić poleceniem, węzeł trzyma nową wartość we flash |
| `IMPLAB_NODE_RX_WINDOW_MS` | 1000 (100–10000) | okno odbioru poleceń po każdej wiadomości | |
| `IMPLAB_NODE_LINK_REPORT_S` | 3600 (10–86400) | odstęp raportu łącza `S0301` | 60 w `link.conf` |
| `IMPLAB_NODE_TEMP_MAX_C` | 75 (0–150) | bezpieczna temperatura układu węzła | 0 = nie pilnuje |
| `IMPLAB_NODE_TYPE`, `IMPLAB_NODE_DESCRIPTION` | brak, `""` | kod typu i opis, wysyłane przy dołączaniu | w `prj.conf` węzła; zły kod zatrzymuje build |
| **Węzły na Imp Nexus** | | | |
| `IMPLAB_NODES_MAX` | 8 (1–64) | najwięcej znanych węzłów | |
| `IMPLAB_NODES_ACTIVE_S` | 60 (5–86400) | po tylu sekundach bez danych węzeł jest cichy | dopóki odstęp węzła nie jest znany |
| `IMPLAB_NODES_BLE_COMMAND_MS` | 1000 (100–10000) | jak długo polecenie do węzła jest nadawane | |
| **Karta SD** | | | |
| `IMPLAB_STORAGE_SYNC_INTERVAL_S` | 5 (1–3600) | co ile dane z RAM idą na kartę | |
| `IMPLAB_STORAGE_QUEUE_VALUES` | 64 (8–4096) | wartości w RAM czekające na zapis | |
| `IMPLAB_STORAGE_SUMMARY_CELLS` | 40 (4–512) | wielkości liczone naraz w podsumowaniach 15 min (`.SUM`) | |
| `IMPLAB_STORAGE_SUMMARY_WRITE_S` | 300 (10–900) | co ile zapisywane jest liczone podsumowanie | |
| `IMPLAB_STORAGE_POLL_S` | 5 (1–3600) | co ile sprawdzane jest wyjęcie i włożenie karty | |
| `IMPLAB_STORAGE_LOG_FILES` | 4 (2–100) | pliki logu na karcie | `LOG0.LOG` najnowszy |
| `IMPLAB_STORAGE_LOG_FILE_KB` | 1024 (1–65536) | rozmiar jednego pliku logu w KB | |
| `IMPLAB_STORAGE_LIMIT_MB` | 0 | limit danych na karcie w MB | 0 = cała karta poza rezerwą |
| `IMPLAB_STORAGE_RESERVE_MB` | 64 | wolne miejsce zostawiane na karcie w MB | |
| **Zdarzenia, logi, dziennik** | | | |
| `IMPLAB_EVENTS_QUEUE` | 16 (4–256) | ostatnie zdarzenia w RAM | |
| `IMPLAB_LOG_BUFFER` | 2048 B (512–65536) | ostatni tekst logu w RAM, też ten zapisywany na kartę | 12288 w `stacks.conf` |
| `IMPLAB_LOG_LEVEL` | 3 (1–4) | najwyższy zatrzymywany poziom logu | 1 błąd, 2 ostrzeżenie, 3 info, 4 debug |
| `IMPLAB_SECLOG_ENTRIES` | 128 (8–1024) | wpisy dziennika bezpieczeństwa we flash | 64 na XIAO ESP32-C6 |
| `IMPLAB_SYSMON_INTERVAL_S` | 600 (1–86400) | odstęp odczytów `sys` Imp Nexus | |
| **Zegar, Wi-Fi** | | | |
| `IMPLAB_CLOCK_UTC_OFFSET` | 0 min (−720–840) | domyślna strefa czasowa | |
| `IMPLAB_CLOCK_DST` | 0 (0–2) | domyślny czas letni | 0 brak, 1 UE, 2 USA |
| `IMPLAB_WIFI_SNTP_SERVER` | `pool.ntp.org` | serwer czasu | |
| `IMPLAB_WIFI_SNTP_INTERVAL_H` | 6 (1–168) | co ile godzin aktualizacja czasu | |
| `IMPLAB_WIFI_RETRY_MAX_S` | 300 | najdłuższa przerwa między próbami połączenia | |
| `IMPLAB_WIFI_AP_CHANNEL` | 6 (1–13) | kanał własnej sieci | z `web.conf` |
| **Strona lokalna** | | | z `web.conf` |
| `IMPLAB_WEB_PORT` | 443 | port strony | |
| `IMPLAB_WEB_SESSION_IDLE_S` | 600 (1–86400) | koniec sesji po tylu sekundach bez żądań | |
| `IMPLAB_WEB_SEND_TIMEOUT_S` | 15 (1–300) | zamyka połączenie bez postępu wysyłania | |
| **PIN** | | | |
| `IMPLAB_PIN_ITERATIONS` | 4000 | iteracje PBKDF2 dla nowego PIN-u | |
| **Stosy wątków** | | | |
| `IMPLAB_*_THREAD_STACK` | 3072 albo 4096 | stosy wątków Imp Lab | z pomiaru w `boards/<płytka>.conf` |

Poza tabelą: kolory wykresów `IMPLAB_UI_CHART_COLOR_*` ([`ui/Kconfig`](../ui/Kconfig)) i opcje do testów
(`IMPLAB_BOOT_DELAY_MS`, `IMPLAB_STORAGE_TIMING`, `IMPLAB_STORAGE_BUS_LOCK_ALL`).

## Przenośność między płytkami

Kod ma się budować i działać na różnych płytkach obsługiwanych przez Zephyr.

Zasady:

1. **Funkcje płytki opisuje devicetree i Kconfig, a nie nazwa płytki w kodzie.** Aplikacja korzysta z własnych węzłów
   aliasów Imp Lab i węzłów `chosen` Zephyra, np.:

   ```dts
   / {
       chosen {
           zephyr,display = &st7796;            /* ekran Imp Nexus, wymagany */
       };
       aliases {
           implab-status-led = &yellow_led;     /* dioda stanu Imp Nexus, opcjonalna */
           implab-rejoin-button = &boot_button; /* przycisk ponownego dołączania węzła, opcjonalny */
           implab-node-sensor = &aht10;         /* czujnik węzła IL-TH1, wymagany */
       };
   };
   ```

   Funkcje opcjonalne są wyłączane w czasie kompilacji (`DT_HAS_ALIAS(...)`, `IS_ENABLED(CONFIG_...)`);
   brak elementu wymaganego kończy build błędem.
2. **W kodzie aplikacji nie ma nagłówków producenta** — tylko API Zephyr.
3. **Brak protokołów dostępnych tylko u jednego producenta** (np. ESP-NOW).
4. **`hw_id` z `hwinfo_get_device_id()`.** Gdy płytka go nie udostępnia, log pokazuje `unknown`, a nazwa w sieci
   to samo `implab`.
5. **Imp Nexus wymaga sprzętowego źródła entropii** (klucze, `nonce`, UUID).

Dodawanie płytki krok po kroku: [niżej](#dodawanie-płytki).

### Wnioski z testów na sprzęcie

Etap 1 (XIAO ESP32-C6 + moduł ekranu, [sprzęt](hardware.md#moduł-ekranu)):

- **Dotyk:** sterownik `focaltech,ft5336` już zamienia osie panelu (rejestr Y → x). Zephyr odwraca surowe osie przed
  ich zamianą (`drivers/input/input_touch.c`). Dla ekranu poziomego z tym modułem: bez `swapped-x-y`, z `inverted-y`,
  `screen-width`/`screen-height` = 480/320.
- **Linia przerwania dotyku wymaga rezystora podciągającego** (`GPIO_PULL_UP`). Bez niego szum dawał lawinę fałszywych
  przerwań: rysowanie trwało minuty, a zdarzenia dotyku ginęły.
- **LVGL startuje po sprawdzeniu karty SD** (`CONFIG_LV_Z_AUTO_INIT=n`, `lvgl_init()` w aplikacji). Od etapu 4
  rysowanie jest wstrzymywane tylko na czas startu karty (niżej).
- **DMA dla SPI jest wyłączone.** Włączenie (`dma-enabled`, `dmas`) dawało biały ekran i zawieszenie magistrali;
  dodatkowo wymaga `CONFIG_HEAP_MEM_POOL_SIZE` na bufory tymczasowe. Bez DMA ekran rysuje się w < 1 s.
- **Stosy dobrane z pomiaru:** wątek LVGL 8 KB (było 4 KB, zajęte w 93%), wątek logów 2 KB (było 768 B, zajęte w 98%).
- **Czcionki przycięte do potrzebnych znaków** ([`ui/fonts/`](../ui/fonts/README.md)): wartości odczytów czcionką
  36 px z samymi cyframi i jednostkami zajmują 4,4 KB flash; pełna wbudowana czcionka LVGL 48 px — ok. 129 KB.
- **Na ESP32 plik obrazu rośnie skokami po 64 KB** (segmenty wyrównane do stron pamięci flash): mała zmiana może
  powiększyć `zephyr.bin` o 64 KB. Rzeczywisty koszt mierzy się po rozmiarach symboli albo w buildzie bilansu.
- **Bilans pamięci (etap 2):** największe dopasowania RAM to pula i bufor LVGL (−31 KB) oraz kod biblioteki Wi-Fi
  we flash zamiast w RAM (`CONFIG_ESP32_WIFI_EXTRA_IRAM_OPT=n`, `CONFIG_ESP32_WIFI_SLP_IRAM_OPT=n`). Zmniejszenie
  sterty TLS (60 → 40 KB, −19 KB) wymaga pomiaru w trakcie pracy: serwer może wysyłać rekordy TLS do 16 KB.

Etap 3 (interfejs użytkownika):

- **W pamięci jest jeden ekran naraz.** Przy zmianie ekranu najpierw usuwany jest stary ekran, a dopiero potem
  budowany nowy; budowanie nowego przed usunięciem starego wymagało chwilowo pamięci na dwa pełne ekrany. Zużycie puli
  zależy więc od największego ekranu, a nie od liczby ekranów.
- **Zmiana ekranu po kliknięciu jest odroczona** (`lv_async_call`). Zmiana bezpośrednio w obsłudze kliknięcia usuwała
  kliknięty przycisk, a LVGL dalej go używał (awaria).
- **Pula LVGL 16 KB wystarcza:** największy ekran (Date & time) zajmuje ok. 10 KB, szczyt przy rysowaniu ok. 12 KB.
  Rollery (`lv_roller`) odrzucono: ekran z pięcioma rollerami zajmował 14,4 KB, a przy rysowaniu dochodził do 15,9 KB
  (maski zaokrągleń). Klawiatura numeryczna (`lv_buttonmatrix`) to jeden obiekt z klawiszami w stałej tablicy we flash.
- **Po wyczerpaniu puli LVGL program się wywraca** (część alokacji nie jest sprawdzana). Dlatego test
  `tests/ui/screens` sprawdza każdy ekran i szczyt zużycia wobec limitu 90% puli oraz klika przyciski jak użytkownik.
- **Ekran odświeża się co 250 ms**, żeby sekundy zegara zmieniały się na czas; napisy są zmieniane tylko wtedy, gdy
  zmienia się ich treść, więc niezmieniony ekran nie jest przerysowywany.

Etap 4 (karta SD):

- **Przed poleceniem CMD0 karta pracuje w trybie SD i ignoruje CS.** Ruch ekranu na wspólnej magistrali bierze za
  własne polecenia, dlatego start karty w trakcie rysowania się nie udawał (etap 1). Po przejściu w tryb SPI karta
  słucha tylko przy niskim CS. Blokada magistrali (wstrzymanie rysowania) obejmuje więc tylko start karty, a zapisy
  i odczyty idą równolegle z ekranem (`CONFIG_IMPLAB_STORAGE_BUS_LOCK_ALL` przywraca blokadę dla każdej operacji).
- **Karta ma jeden własny wątek** (`implab_card`) i jest jego jedynym użytkownikiem. Pozostały kod oddaje pomiary do
  kolejki w RAM. Wcześniej sprawdzanie karty w wątku ekranu zamrażało go do kilkunastu sekund (sterownik ponawia
  operacje z długimi limitami czasu).
- **Własna sonda obecności karty** (CMD0 + CMD8 przez API `sdhc`, ok. 20 ms). Bez niej stos SD przy braku karty
  zakładał starą kartę i czekał ok. 2,2 s przy każdym sprawdzeniu.
- **Dotknięcia ginęły**, bo wątek wejścia miał najniższy priorytet. Pomogło `CONFIG_INPUT_MODE_SYNCHRONOUS` i kolejka
  zdarzeń LVGL 32 (`CONFIG_LV_Z_POINTER_INPUT_MSGQ_COUNT`).
- **Klawisz wyglądał na przytrzymany**, gdy rysowanie było wstrzymane. Na klawiaturze jest więc
  `LV_BUTTONMATRIX_CTRL_NO_REPEAT`, a test sprawdza, że przytrzymanie daje jedną cyfrę.
- **Własny backend logów wymaga trybu innego niż minimalny** (`!LOG_MODE_MINIMAL`). Testy używają
  `CONFIG_LOG_MODE_DEFERRED` i `log_flush()`.

Etap 7 (ustawienia, Wi-Fi, czas, TLS):

- **Ustawienia w ZMS.** Skasowanie flash pod zamontowanym ZMS psuje jego stan. Testy kasują flash tylko raz, przed
  pierwszym wczytaniem ustawień.
- **PBKDF2 na ESP32-C6:** 10000 iteracji trwało 1,8 s, a w tym czasie ekran stoi. Przyjęte 4000 iteracji (0,74 s,
  `CONFIG_IMPLAB_PIN_ITERATIONS`). Liczba iteracji jest zapisana razem z hashem.
- **Znaczniki czasu logów są 64-bitowe** (`LOG_TIMESTAMP_64BIT`). Licznik 32-bitowy przy 16 MHz przekręca się co
  268 s, przez co data w wierszach logu była błędna po 4,5 min.
- **Pula LVGL 20 KB.** *Settings* ma 7 wierszy i przewija się, a szczyt zajęcia doszedł do ok. 16 KB. Przy puli 16 KB
  pamięć się kończyła.
- **Własne układy klawiatury.** Domyślna klawiatura LVGL powtarza przytrzymane litery, a nieznany klawisz wpisuje swoją
  nazwę jako tekst.
- **Wi-Fi ESP32:**
  - sterownik uruchamia Wi-Fi przy starcie i nie ma funkcji, która by je zatrzymała,
  - DHCP robi sam (`WIFI_STA_AUTO_DHCPV4`) i zgłasza połączenie dopiero po otrzymaniu adresu; pierwsza wersja
    `lib/wifi` czekała na adres po tym zgłoszeniu i nigdy go nie dostała,
  - sztuczny sterownik w testach (`tests/lib/wifi`) zgłasza zdarzenia w tej samej kolejności co ESP32.
- **SNTP:** pierwsze zapytanie DNS zaraz po połączeniu czasem nie dostaje odpowiedzi (`-101`). Stąd ponowienie już po
  30 s.
- **mbedTLS 4:**
  - łańcuch Cloudflare zawiera certyfikat podpisany RSA, a nazwy podpisów RSA są dostępne tylko z włączonymi parami
    kluczy RSA (`PSA_WANT_KEY_TYPE_RSA_KEY_PAIR_IMPORT`); bez tego pojawia się błąd `-0x2100`
    (`MBEDTLS_ERR_X509_UNKNOWN_OID`),
  - BLE sugeruje sterownik p256-m, a mbedTLS nie pozwala na TLS, gdy tylko część krzywych ma taki sterownik; sterownik
    jest więc wyłączony (`CONFIG_MBEDTLS_PSA_P256M_DRIVER_ENABLED=n`),
  - przy włączonych TLS 1.2 i 1.3 serwer wybrał 1.3.
- **Pomiar TLS:** build testowy [`tls_probe.conf`](../app/nexus/tls_probe.conf) (scenariusz Twister
  `implab.nexus.tls_probe`, tylko budowanie): sterta mbedTLS najwyżej 35,7 KB, nawiązanie połączenia 2,6 s. Bilans
  (`budget.conf`): sterta 44 KB, bufor odbioru 16 KB, wysyłania 4 KB.

Etap węzłów (BLE, pierwszy węzeł):

- **Przełącznik anteny XIAO ESP32-C6:** Zephyr ustawia go (GPIO3, GPIO14) tylko z `CONFIG_XIAO_ESP32C6_EXT_ANTENNA`.
  Z anteną wbudowaną przełącznik zostawał nieustawiony: RSSI −91 dBm tuż obok i 12% zgubionych wiadomości.
  `lib/rf_switch` ustawia go przy starcie; po poprawce −62…−70 dBm i 0 strat. Dotyczy też Wi-Fi Imp Nexus.
- **Klucz wyliczany w wątku `main`,** a nie w wątku odbioru Bluetooth: ten ma mały stos.
- **Bufory BLE zmniejszone** (zdarzenia 8, ACL TX 3, L2CAP TX 3, jedno połączenie w kontrolerze): RAM Imp Nexus
  77,4% → 76,2%.
- **Sterta jądra z pomiaru.** Sterowniki ESP32 rezerwują w niej 105,7 KB (BLE 50000 B, Wi-Fi 51200 B, płytka
  4096 B), a odczyty `sys` `kheap_peak` i `kheap_free` pokazały najwyżej 61–66 KB zajęte (15 h pracy, dołączanie
  węzła, ponowne łączenie Wi-Fi). `CONFIG_HEAP_MEM_POOL_IGNORE_MIN` + `CONFIG_HEAP_MEM_POOL_SIZE` = 80 KB (szczyt
  + ok. 20%): RAM Imp Nexus −23,6 KB, budżet 88,2% → 83,6%. Po zmianach w Wi-Fi, Bluetooth albo TLS trzeba sprawdzić
  `kheap_free`.
  - **Ten pomiar był tylko w trybie klienta Wi-Fi.** W teście na płytce 2026-12-02 (własna sieć, PC i telefon naraz,
    strona) sterta się skończyła: `kheap_peak` 76,8 KB z 80 KB, w logu `esp32c6_wifi_adapter: memory allocation
    failed`. Urządzenia dołączały do sieci, ale nie dostawały adresu, a strona nie odpowiadała. W trybie klienta
    strona działała, bo DHCP, rozgłoszenia i ramki dla uśpionych urządzeń obsługuje wtedy router.
  - **Przyczyna:** sterownik Wi-Fi bierze bufory z tej sterty (`k_malloc`, do ok. 1,6 KB każdy). Domyślnie może mieć
    32 dynamiczne bufory RX i 32 TX, czyli w najgorszym razie ok. 100 KB, więcej niż cała sterta.
  - **Górna granica:** `CONFIG_ESP32_WIFI_DYNAMIC_RX_BUFFER_NUM=16` i `CONFIG_ESP32_WIFI_DYNAMIC_TX_BUFFER_NUM=16`, czyli
    najwyżej ok. 51 KB, z miejscem dla Bluetooth. RX nie może być mniej niż buforów statycznych RX (10).
  - **Imp Nexus bez ekranu: 112 KB** (`app/nexus/headless.conf`). Tam strona jest jedynym dostępem, zwykle we własnej
    sieci. Pomiar 2026-12-08 (jedna przeglądarka, strona czytana co 2 s, jeden węzeł): `kheap_peak` 79,3 KB z 80 KB
    i znów `memory allocation failed`; sterta libc miała zapas (`heap_free` 130,8 KB ze 149 KB, `heap_peak` 23,3 KB),
    bo nie ma LVGL. Dodatkowe 32 KB idą z niej, dla TLS zostaje ok. 117 KB.
  - **Pomiar 112 KB, ok. 12 h** (2026-12-08/09; strona używana na początku i na końcu, przez resztę czasu węzeł
    wysyłał dane): `kheap_peak` 70,9 KB ze 112 KB, `kheap_free` stale ok. 50,5 KB (bez wycieku), `heap_free` 111,6 KB,
    `heap_peak` 23,3 KB, ani razu `memory allocation failed`. Przy 80 KB zapotrzebowanie przekraczało 79,3 KB, więc
    z regułą szczyt + ok. 20% potrzeba co najmniej ok. 95 KB: 112 KB to pokrywa z zapasem i zostaje.
- **Pamięć LVGL na kafelkach:** właściwość stylu ustawiona na pojedynczym obiekcie zajmuje pamięć tego obiektu (ok.
  2,5 KB na kafelek). Po przejściu na wspólne `lv_style_t` jest to ok. 0,84 KB, a strony po 6 kafelków ograniczają
  pamięć niezależnie od liczby węzłów.
- **Sterownik DHT20 działa z AHT10** (to samo polecenie pomiaru, bez CRC). Czujnik, który nie wystartował, zostaje
  niedostępny do restartu, bo Zephyr inicjuje urządzenie raz.
- **Pula LVGL 22 KB.** Home z kafelkami węzłów po 5 linii (wartości, LMT, czas kontaktu) ma szczyt ok. 18,4 KB, czyli
  89,7% puli 20 KB przy limicie testu 90%.
- **Wskaźnik do widżetu z poprzedniego ekranu** zawiesił Imp Nexus: ekran edycji zapisał etykietę, która już nie
  istniała (zapis do zwolnionej pamięci, puste klawisze, potem awaria w stercie LVGL). Wskaźniki do widżetów ekran
  zeruje na początku budowy. Test ekranów ma `CONFIG_LV_USE_ASSERT_OBJ`: wywołanie z usuniętym obiektem przerywa test
  (bez poprawki test się wysypuje).
- **Pamięć LVGL zależy głównie od liczby obiektów i stylów ustawionych na każdym z nich.** Edycja 8 pól naraz
  zajmowała 16,1 KB; jedna wielkość naraz, pole jako jeden przycisk z jedną etykietą i wspólny styl: 13,3 KB (ekran PIN
  11,5 KB).
- **Logi LVGL** (`CONFIG_LV_USE_LOG`) kosztują ok. 110 KB obrazu: tylko do diagnostyki, nie w zwykłym firmware.
- **Zmiana listy wielkości bez ponownego dołączenia** dawała ciche przekłamanie (28.03 °C pokazane jako 280.3). Stąd
  CRC listy w węźle.

Etap 8 (ekran docelowy):

- **Karta jest czytana tylko w wątku karty.** Ekran zleca odczyt (`implab_storage_read_start()`), a wątek obsługuje go
  między swoimi zadaniami co 1 s. Ekran sprawdza wynik przy odświeżeniu. Żądanie i bufory są statyczne, więc wyjście z
  ekranu w trakcie odczytu niczego nie psuje. Na płytce odczyty historii, logów i wykresów są szybkie.
- **Pliki są czytane od końca**, w kawałkach po 512 B (`implab_storage_lines_back()`). Strony idą od najnowszych, a
  ostatni, niedokończony wiersz jest pomijany. W newlib Zephyra nie ma `memrchr()`.
- **Podsumowania `.SUM` zamiast pełnego pliku dnia.** Wykres 24 h z samych danych wymagałby odczytu całej doby (do ok.
  2 MB przy węźle nadającym co 10 s). Liczenie podsumowań w RAM zajmuje ok. 2,9 KB
  (`CONFIG_IMPLAB_STORAGE_SUMMARY_CELLS` = 40).
- **`lv_chart`:**
  - serie mają statyczne tablice (`lv_chart_set_series_ext_y_array()`), więc punkty nie zajmują puli LVGL;
  - LVGL rysuje serie od ostatnio dodanej;
  - nie wypełnia obszaru między seriami, więc min i max to linie;
  - ekran wykresu zajmuje 12,8 KB puli;
  - RAM Imp Nexus wzrósł o ok. 1,5 punktu procentowego (tablice 6,7 KB i kod wykresu), do 87,4%.
- **Krótkie dotknięcie to `LV_EVENT_SHORT_CLICKED`**, a nie `LV_EVENT_CLICKED`: `CLICKED` przychodzi też po
  przytrzymaniu (`LV_EVENT_LONG_PRESSED`).
- **Największy ekran:** *Settings → Nodes* w trybie przesuwania, 18,6 KB z 22 KB puli (limit testu 90%). Kafelki i
  przyciski mają wspólne style; z osobnymi stylami pięć wierszy zajmowało o ok. 1 KB więcej.
- **W testach ekranów nie działa okresowe odświeżanie**, więc obsługa kliknięcia od razu wywołuje odświeżenie ekranu.
  Na płytce dzięki temu wynik też widać od razu, a nie po sekundzie.

Optymalizacja Imp Nexus (krok O, przed etapem 7):

- **Stosy wątków z pomiaru.** Build testowy `app/nexus/stacks.conf` (scenariusz `implab.nexus.stacks`) co 10 min
  zapisuje w logu, także na karcie, zużycie stosu każdego wątku (`thread_analyzer`). Pomiar trwał 24 h i 3 h, plus
  przebieg kontrolny z dołączaniem węzła i PIN-em. Obejmował wszystkie ekrany, wykresy, wyjmowanie karty, Wi-Fi
  off/on i polecenia do węzłów.
  - Rozmiar w `boards/<płytka>.conf` to najwyższe zużycie + 25%, zaokrąglone w górę do 256 B. Wątki sterowników
    Espressif (kod zamknięty) mają większy zapas.
  - RAM Imp Nexus 87,7% → 85,1% (ok. 13 KB).
  - Po zmianach, które mogą zwiększyć stos, pomiar trzeba powtórzyć.
- **Wątek karty doszedł do końca stosu** (3072/3072 B).
  - Na ścieżce zapisu (kolejka → `implab_storage_append()` → `.SUM` → FAT → SD → SPI) leżały duże bufory lokalne,
    m.in. 8 rekordów w `write_queue()` (1,2 KB).
  - Bufory przeniesione do pamięci statycznej: zużycie 1764 B.
  - Ramki funkcji pokazuje kompilator: `-DEXTRA_CFLAGS=-fstack-usage` daje pliki `.su`.
- **Stos zadania Wi-Fi** sterownik ESP32 bierze ze sterty jądra, w rozmiarze, o który prosi biblioteka (3584 B).
  Opcja `CONFIG_ESP32_WIFI_TASK_STACK_SIZE` go nie zmniejszy.
- **Jeden bufor roboczy `lib/storage`** (1025 B) zamiast czterech: ogon pliku, odczyt od końca, log na kartę, sonda
  obecności karty. Wszystkie działają w jednym wątku i nie wołają się nawzajem: −1,8 KB.
- **Wspólna pamięć ekranów czytających kartę** (wykres, logi, historia węzła) i jedno żądanie odczytu: −3,4 KB.
  - Przy zmianie ekranu odczyt jest przerywany przy następnej linii (`implab_storage_read_cancel()`).
  - Ekran nie czeka na zakończenie odczytu, bo wątek karty przy wkładaniu karty bierze blokadę LVGL, a czekanie z
    nią groziłoby zakleszczeniem.
  - Nowy ekran zapisuje do pamięci dopiero po zakończeniu poprzedniego odczytu.
- **Nieużywane widżety i formaty rysowania LVGL** (domyślnie włączone) wyłączone w `prj.conf`: obraz 1468 → 1373 KB.
  - Testy ekranów używają tego samego pliku, więc ekran wymagający wyłączonego widżetu nie przejdzie kompilacji.
  - Format ARGB8888 zostaje (ok. 10 KB), bo LVGL rysuje w nim warstwy obiektów z przycinaniem i przezroczystością.
- **Bilans po optymalizacji: RAM statyczny 84,0%, obraz 82% slotu.**

Strona lokalna (krok W1):

- **Logi sieci Zephyra są domyślnie wyłączone** (poziom 0). `CONFIG_NET_LOG` włącza je tylko dla wszystkich modułów
  sieci naraz.
  - Błąd serwera był przez to niewidoczny. Przyczynę pokazał dopiero jednorazowy build z logami sieci.
  - `http_server_start()` tylko budzi wątek serwera. Nieudane `listen()` jest widoczne wyłącznie w logu tego wątku,
    więc ekran może pokazać adres, choć nic nie nasłuchuje.
- **`CONFIG_NET_MAX_CONN=4` z etapu 2 było za mało.** Każde przychodzące połączenie TCP zajmuje miejsce już przy
  pierwszym pakiecie, a przeglądarka dostawała odmowę połączenia. Teraz 8 (44 B każde).
- **Bufory sieci:** 12 × 128 B w każdą stronę nie mieściło uścisku dłoni TLS:
  - certyfikat czeka w buforach do potwierdzenia;
  - `ClientHello` ma ok. 1,8 KB;
  - przeglądarka otwiera dwa połączenia naraz.

  Teraz 32 bufory i 10 pakietów w każdą stronę (+6,8 KB).
- **Uścisk dłoni TLS odbywa się w `accept()`** i blokuje wątek serwera, najdłużej do
  `CONFIG_NET_SOCKETS_TLS_CONNECT_TIMEOUT`.
- **Wysyłanie bez limitu czasu blokowało stronę** (2026-12-02, Zephyr 4.5.0). Serwer ma jeden wątek, a
  `http_server_sendall()` czeka na klienta bez końca. TCP sonduje zerowe okno bez limitu prób (`tcp_send_zwp()`),
  więc klient, który przestał odbierać, trzymał stronę dla siebie do restartu. Odtworzone na PC
  (`test_stalled_client`), zanim powstała poprawka:
  - `SO_SNDTIMEO` na gnieździe TLS ustawia limit warstwy TLS (bez opcji Kconfig) i oznacza „brak postępu”, a nie
    czas całego pobierania;
  - połączenia przyjęte przez serwer dziedziczą opcje TLS gniazda nasłuchującego (`tls_clone()`), więc limit
    ustawia raz hak `socket_create` usługi (`lib/web/web.c`, `CONFIG_IMPLAB_WEB_SEND_TIMEOUT_S` = 15 s);
  - po zamknięciu połączenia z zerowym oknem TCP kończy je po 9 ponowieniach (ok. 15 s) i oddaje bufory.
- **Certyfikat w mbedTLS 4:**
  - klucz powstaje przez PSA, potem `mbedtls_pk_copy_from_psa()` i zapis przez `x509write`;
  - w konfiguracji Zephyra rdzeń zapisu X.509 włącza się tylko razem z `CONFIG_MBEDTLS_X509_CSR_WRITE_C`.
- **Test przez loopback na `native_sim`** (`tests/lib/web`, scenariusz `server`) robi prawdziwe połączenie TLS.
  Nie wykrył jednak limitów sieci, bo nie ma w nim DHCP, DNS ani prawdziwej przeglądarki.
- **Pomiar** (`app/nexus/web_probe.conf`, trzy przeglądarki):
  - sterta mbedTLS: najwyżej 23,1 KB, prawie wyłącznie bufory jednej sesji (16 KB wejściowy, 4 KB wyjściowy);
  - stosy: serwer 2808 B → 3584 B, `rx_q` 1128 B → 1536 B, `tcp_work` 724 B → 1024 B;
  - sterta jądra: szczyt 68,2 KB z 80 KB.
- **Strażnik budżetu pomijał RAM**, gdy linker podawał rozmiar w KB (zdarza się przy wielokrotności 1024).
  Poprawione: brak wiersza RAM kończy się błędem.
- **Bilans: RAM statyczny 88,2%, obraz 83% slotu.**

Strona lokalna (krok W2):

- **Serwer HTTP Zephyra gubi wartości nagłówków dłuższe niż `CONFIG_HTTP_SERVER_MAX_HEADER_LEN`** (domyślnie 32 B),
  więc ciasteczko sesji (71 znaków) nie docierało. Teraz 128 B, a `BUILD_ASSERT` pilnuje tego przy kompilacji.
- **Zamknięte połączenie TCP jeszcze chwilę zajmuje swoje miejsce:** kolejne zapytania strony potrzebują zapasu w
  `CONFIG_NET_MAX_CONN`. Teraz 10, z mDNS.
- **Praca na karcie z innego wątku:** `implab_storage_job()` wykonuje funkcję w wątku karty i czeka na wynik. Nigdy z
  wątku LVGL, bo wątek karty przy wkładaniu karty bierze blokadę LVGL.
- **Pobieranie trzyma plik otwarty:** kawałek 1 KB to sam odczyt, bez szukania ścieżki i przewijania łańcucha klastrów
  FAT. Wyraźnie szybciej na płytce.
- **Pętla zależności w Kconfig:** `IMPLAB_WEB` nie może zależeć od `IMPLAB_EVENTS` (zdarzenia → tryb logowania →
  gniazda → serwer HTTP).
- **Obraz ESP32 rośnie skokami po 64 KB** (mapowanie flash stronami). Przyrost kodu ocenia się po sekcjach (`.text`,
  `.flash.rodata`), a nie po pliku `.bin`: W2 dodało ok. 12 KB, a plik urósł o 72 KB.
- **Bilans: RAM statyczny 88,6%, obraz 87% slotu.**

Strona lokalna (krok W3, własna sieć):

- **Sterownik ESP32 w Zephyrze przełącza jeden interfejs** między klientem a punktem dostępu, bez obu trybów naraz.
  Limit 5 urządzeń jest w nim stały, a połączenie z siecią znów ustawia tryb klienta.
- **WPA3 w sterowniku wymaga `CONFIG_ESP32_WIFI_ENABLE_WPA3_SAE`**, które dociąga szyfrowanie mbedTLS w sterowniku. Bez
  tej opcji punkt dostępu WPA2/WPA3 kończy się `-EINVAL`. Własna sieć działa na WPA2.
  - Klient też: połączenie z siecią tylko WPA3 (SAE) kończy się `-EINVAL` („WPA3 not supported for STA mode”), a
    sieć mieszana WPA2/WPA3 łączy się jako WPA2. `CONFIG_IMPLAB_WIFI_WPA3_ONLY` (domyślnie razem z opcją
    sterownika) mówi `lib/wifi`, czy sieci tylko WPA3 da się wybrać; dla innych sterowników ustawia się ją w
    konfiguracji płytki.
- **Nagłówki DHCP** (`dhcpv4.h`, `dhcpv4_server.h`) używają `struct net_if`, nie dołączając `net_if.h`, więc trzeba go
  dołączyć przed nimi.
- **`CONFIG_ZVFS_POLL_MAX`** (domyślnie 3): jeden wątek obsługuje gniazda klienta DNS, mDNS i serwera DHCP, plus własne
  wybudzenie, czyli potrzeba 4 pozycji. Przy zbyt małej wartości wątek nie startuje: serwer DHCP zwraca `-EIO`, a mDNS
  przestaje działać, czego bez logów sieci nie widać.
- **Praca Wi-Fi szła do systemowej kolejki** (1280 B) zamiast do `implab_net`, a start własnej sieci przepełniał jej
  stos. Teraz cała praca Wi-Fi idzie przez `implab_net`.
- **Analizator wątków przy 100% nie mówi, ile potrzeba.** Pierwszy pomiar pokazał trzy pełne stosy. Drugi, z
  powiększonymi stosami, dał: `sysworkq` 1636 B, zdarzenia sterownika Wi-Fi 1188 B, `net_socket_service` 2512 B.
  Domyślne 2400 z serwerem DHCP było za mało. W `web.conf` stosy wynoszą teraz 2048, 1536 i 3328 B.
- **Pule sieci z pomiaru** (`CONFIG_NET_BUF_POOL_USAGE`, `CONFIG_MEM_SLAB_TRACE_MAX_UTILIZATION` w `web_probe.conf`):
  najwyżej pakiety RX 4 i TX 2, bufory RX 14 i TX 24. Teraz pakiety 6/6, bufory 18/32 (−2,7 KB).
- **Strona jako dodatek:** RAM statyczny bez niej 72,8%, z nią 87,6% (około 74 KB). Od 2026-12-02 bez własnej sterty
  mbedTLS (44 KB, przeniesiona do sterty libc): około 30 KB statycznie ([sterty](#testy-i-analiza)).
  **Bilans: RAM statyczny 89,6% → 80,8%, sterta libc 95 KB (próg 72 KB), obraz 89% slotu.**

## Testy i analiza

Deklaracja „działa na wielu płytkach” łatwo przestaje być prawdą: ktoś dopisze kod pod jedną płytkę i nikt tego
nie zauważy, dopóki ktoś inny nie spróbuje zbudować firmware na swojej. Dlatego przy każdej zmianie uruchamia się
**Twister** — narzędzie Zephyr, które buduje aplikacje i testy dla listy płytek, a tam, gdzie się da, od razu
uruchamia testy.

**Budowanie, testy i analiza odbywają się lokalnie** (zadania VS Code). Automatycznego CI (np. GitHub Actions)
nie ma; zadania to zwykłe skrypty i polecenia, więc da się je uruchomić także poza VS Code.

| Cel | Co sprawdza | Budowanie | Uruchomienie testów |
|---|---|---|---|
| `native_sim` | logikę urządzenia (moduły z `lib/`) | ✓ | ✓ — firmware działa jako zwykły program na Linuksie, bez płytki |
| `native_sim/native/64` | że aplikacja Imp Nexus z ekranem buduje się na PC (podgląd interfejsu w oknie SDL, zadanie **UI on PC**) | ✓ | ręcznie, w oknie |
| XIAO ESP32-C6 | że aplikacje i testy budują się na płytce docelowej i mieszczą w pamięci | ✓ | na płytce, okresowo (niżej) |

Twister traktuje ostrzeżenia kompilatora jako błędy.

**Bilans pamięci przy każdym teście.** Scenariusz `implab.nexus.budget` (`app/nexus/budget.conf`) buduje Imp Nexus
z pełnym zestawem funkcji — ekran, karta SD, Wi-Fi, TLS, BLE, mDNS — tylko do kompilacji; sonda
(`CONFIG_IMPLAB_BUDGET_PROBE`) trzyma w obrazie funkcje sieci i BLE, które linker inaczej by usunął. Po Twisterze
[`scripts/check-budget.sh`](../scripts/check-budget.sh) sprawdza, czy RAM statyczny nie przekracza **90%**, czy reszta RAM-u
(sterta libc dla mbedTLS) ma co najmniej **72 KB** i czy obraz mieści się w **slocie aktualizacji**; przekroczenie
kończy zadanie **Test** błędem. 72 KB to TLS strony i serwera naraz (ok. 59 KB) + 20%. Wzrost zużycia pamięci wychodzi
więc od razu, a nie dopiero na płytce.

**Kody w dokumentacji przy każdym teście.** Na końcu zadania **Test**
[`scripts/check-codes.py`](../scripts/check-codes.py) porównuje tabele [kodów](codes.md) (PL i EN) z
[`errors.h`](../include/implab/errors.h): każdy kod z tym samym tekstem, teksty rodzajów i obszarów, waga pasująca do
litery i ta sama w obu językach. Różnica kończy zadanie błędem, więc specyfikacja nie rozjedzie się z firmware.

**Sterty w pracy na płytce.** RAM statyczny to nie wszystko: reszta RAM-u to sterta libc
(`CONFIG_COMMON_LIBC_MALLOC_ARENA_SIZE=-1`). Odczyty `sys` co 10 min pokazują, ile każda sterta naprawdę zajęła od
startu: `heap_peak` (libc), `kheap_peak` (jądro: sterowniki Wi-Fi i Bluetooth), `lvgl_peak` (pula LVGL). Build `web_probe.conf`
(na liście **Build**: *Imp Nexus + web.conf, measurement*) pokazuje szczyt sterty libc, a co 30 s także to, co jest
wolne teraz: pakiety i bufory sieci oraz stertę jądra.
- **Sterta libc jest tylko dla mbedTLS** (TLS i kryptografia PSA): klucze i certyfikat strony, hasło własnej sieci,
  klucze węzłów. Pomiar 2026-12-02 (`Imp Nexus + web.conf`, ok. 2 h): nic innego nie używało `malloc` (`heap_peak` 0).
  Dlatego mbedTLS nie ma już własnej sterty 44 KB (`CONFIG_MBEDTLS_ENABLE_HEAP=n` w `web.conf`), a klucze PSA nie mają
  statycznych buforów (`CONFIG_MBEDTLS_PSA_STATIC_KEY_SLOTS=n`: Zephyr włącza je domyślnie bez sterty mbedTLS, 16
  buforów na największy klucz, RSA, 38,4 KB). RAM statyczny dodatku spadł o te 44 KB, a TLS jest dalej odizolowany od reszty, bo nikt inny tej sterty nie używa.
- **Nowe funkcje nie używają `malloc`:** dostają pamięć statyczną albo własną pulę (`k_heap`, `k_mem_slab`) o
  rozmiarze z pomiaru. Wyjątek, np. zewnętrzna biblioteka, która wymaga `malloc`, tylko jako świadoma decyzja zależna
  od płytki (`boards/<płytka>.conf`), z progiem strażnika w `check-budget.sh` podniesionym o jej zmierzony szczyt.
- **Pula LVGL zostaje osobno:** LVGL po nieudanej alokacji się wywraca, więc klient sieci nie może mu zabrać pamięci.
- Sterta libc to „reszta RAM-u”, więc każda nowa funkcja statyczna ją zmniejsza; pilnuje tego strażnik w
  `check-budget.sh` (wyżej). Prawdziwy rozmiar pokazuje log startu (`libc heap size … kB`).

**Brak sekretów w logach przy każdym teście.** Scenariusz `implab.security.secrets` ([`tests/security`](../tests/security/))
przechodzi przez wszystko, co ma sekrety (PIN, hasła, nazwa sieci, sesja strony, klucze węzłów), z wymyślonymi
wartościami, a własny backend logów szuka ich w każdej linii logu, w zdarzeniach i w logu dla karty (także klucze
jako hex i zrzut hex). Pierwszy test sprawdza, że wykrywacz znajduje celowo zapisany sekret; zgubiona linia logu
też kończy test błędem. Nowy sekret w firmware (np. klucz API serwera) dostaje tu swój przypadek
([bezpieczeństwo](security.md#testy-bezpieczeństwa)).

**Stosy wątków z pomiaru na płytce.** Build `app/nexus/stacks.conf` (i `app/nodes/IL-TH1/stacks.conf`), scenariusze
`implab.nexus.stacks` i `implab.node.IL-TH1.stacks` (tylko kompilacja), włącza `thread_analyzer`. Co 10 min trafia on do logu,
więc i na kartę, w większym buforze logu. Po kilku godzinach zwykłej pracy rozmiary stosów w `boards/<płytka>.conf`
ustawia się na najwyższe zużycie + 25%.
- Mierzy się **w każdym trybie pracy**, także we własnej sieci z kilkoma urządzeniami i ze stroną. W teście na płytce
  2026-12-02 wątek `net_mgmt` miał w trybie własnej sieci zajęte 1280 z 1280 B, a w pomiarze w trybie klienta 836 B.
- **Callbacki `net_mgmt` i Bluetooth robią tylko to, co lekkie.** Działają w wątkach Zephyra z małym stosem. Nie
  zapisują do flash i nie wysyłają zdarzeń audytu, bo te trafiają od razu do dziennika bezpieczeństwa we flash.
  Taka praca idzie do własnego wątku modułu. Przykład: dołączenie urządzenia do własnej sieci trafia z callbacku do
  kolejki, a licznik i zdarzenie `wifi_ap_joined` powstają w wątku `implab_net` (`lib/wifi`).

**Raport łącza co minutę.** Build `app/nodes/IL-TH1/link.conf` (scenariusz `implab.node.IL-TH1.link`, tylko
kompilacja; na liście **Build**: *node IL-TH1, measurement: link every minute*) ustawia
`CONFIG_IMPLAB_NODE_LINK_REPORT_S=60`: węzeł wysyła raport łącza (`S0301`) co minutę zamiast co godzinę (albo co 240
wiadomości), do sprawdzenia łącza w danym miejscu ([zdarzenia węzła](devices.md#imptalk-w-imp-lab)).

**Strategia testów:**

| Gdzie | Kiedy | Jak |
|---|---|---|
| `native_sim` | przy każdej zmianie | zadanie VS Code **Test** |
| płytka (XIAO ESP32-C6) | okresowo i **zawsze przed nową wersją** | ręcznie: zadanie VS Code **Test on board** (Twister `--device-testing`) |

Większość testów działa na `native_sim`; na płytce sprawdza się to, czego symulator nie pokaże (sprzęt, pamięć,
zależności czasowe). Testy uruchamiane na płytce mają ją w `platform_allow` w `testcase.yaml`.

Testy na płytce uruchamia [`scripts/test-on-board.sh`](../scripts/test-on-board.sh): wybiera płytkę, tworzy dla Twistera
mapę sprzętu (runner `esp32`, wgranie przed otwarciem portu) i włącza `CONFIG_IMPLAB_BOOT_DELAY_MS=3000`.
Płytki z wbudowanym portem USB (USB Serial/JTAG) po wgraniu łączą się z komputerem od nowa; bez opóźnienia
pierwsze linie wyników testów przepadają, zanim Twister otworzy port.
Automatyczne testy na płytce (sprzęt podłączony do komputera z CI) nie są planowane.

**Ręczne testy na płytce** (przed nową wersją i po zmianach w danym obszarze), tego nie sprawdzą testy
automatyczne:
- **Ekrany, które czytają flash albo kartę** (dziennik bezpieczeństwa, historia węzła, logi): otwarte na płytce, z
  pełnym dziennikiem i kartą z danymi. Na PC flash i karta są szybkie, na płytce odczyt potrafi zablokować ekran.
- **Własna sieć i strona z każdym nowym typem urządzenia:** telefon z danymi komórkowymi i bez nich, komputer z
  internetem z kabla. Sprawdzić, czy strona się otwiera, czy urządzenie dalej ma internet z innej drogi i czy liczba
  urządzeń na ekranie się zgadza. Sprawdzone urządzenia: [devices](devices.md#wi-fi).
- **Wymagające konkretnych urządzeń** (gdy będą pod ręką; do tego czasu niesprawdzone):
  - router ustawiony na **tylko WPA3**: sieć na liście skanowania wyszarzona z *WPA3 only: not supported*, nie da
    się jej wybrać; router w trybie mieszanym WPA2/WPA3: Imp Nexus się łączy;
  - inne telefony z własną siecią i stroną (inne wersje Androida, iOS), [devices](devices.md#wi-fi).

### Analiza statyczna

Kod Imp Lab jest sprawdzany analizatorem statycznym GCC (`-fanalyzer`, w Zephyr: `ZEPHYR_SCA_VARIANT=gcc`) —
wykrywa m.in. dereferencję NULL, wycieki i podwójne zwolnienie pamięci, użycie po zwolnieniu. Nie wymaga instalowania
dodatkowych narzędzi. Uruchamia go [`scripts/analyze.sh`](../scripts/analyze.sh) (zadanie VS Code **Analyze**):
buduje wszystkie aplikacje i testy dla XIAO ESP32-C6 z analizatorem i zgłasza **tylko uwagi w kodzie Imp Lab**
(uwagi w kodzie Zephyr i modułów są tylko liczone). Analiza powinna przechodzić bez uwag przed każdym commitem.
Jak czytać wynik i co zrobić z uwagą: [przygotowanie środowiska, „Wyniki zadań Test i Analyze”](getting-started.md#wyniki-zadań-test-i-analyze).

Analizator nie wykrywa wszystkiego (np. części przypadków niezainicjowanych zmiennych) — uzupełnia testy,
nie zastępuje ich.

Przykład opisu testów w repo (`tests/lib/value/testcase.yaml`):

```yaml
tests:
  implab.lib.value:
    platform_allow:
      - native_sim
      - xiao_esp32c6/esp32c6/hpcore
    integration_platforms:
      - native_sim
    tags:
      - implab
      - value
```

Przykład opisu aplikacji (`app/nexus/sample.yaml`) — tylko budowanie, tu bilans pamięci pełnego Imp Nexus:

```yaml
tests:
  implab.nexus.budget:
    build_only: true
    extra_args:
      - EXTRA_CONF_FILE="web.conf;budget.conf"
    platform_allow:
      - xiao_esp32c6/esp32c6/hpcore
    integration_platforms:
      - xiao_esp32c6/esp32c6/hpcore
```

Zadanie **Test** uruchamia w katalogu roboczym:

```sh
west twister -T ImpLab/tests -T ImpLab/app -p native_sim -p native_sim/native/64 -p xiao_esp32c6/esp32c6/hpcore -O build/twister
```

Zadania **Test**, **Analyze** i **Test on board** działają z niskim priorytetem i z ograniczoną liczbą buildów
naraz; jak to dopasować do swojego komputera:
[przygotowanie środowiska, krok 10](getting-started.md#10-vs-code).

### Pokrycie testami

Zadanie **Coverage** ([`scripts/coverage.sh`](../scripts/coverage.sh)) uruchamia testy z `tests/` na
`native_sim` z pomiarem pokrycia (Twister `--coverage`, `gcov` systemowego GCC) i robi raport tylko kodu Imp Lab:
`lib/`, `ui/`, `app/`, bez testów i Zephyra. Raport: `build/coverage/report/index.html`, podsumowanie w terminalu.
Nie jest częścią **Test**, bo kompilacja z pomiarem i testy trwają dłużej; wystarczy co jakiś czas i przed wydaniem.

- **Jak czytać:** dla każdego pliku procent wykonanych linii i gałęzi; w szczegółach pliku linie bez testu są
  czerwone, a gałęzie, z których test przeszedł tylko jedną stronę, żółte. Najwięcej mówią nietestowane ścieżki
  błędów (karta niezapisywalna, pełna kolejka, odrzucona wiadomość): tam zwykle są błędy.
- **Ograniczenia:**
  - pokrycie to nie poprawność: linia wykonana przez test nie znaczy, że test sprawdził jej wynik;
  - kod działający tylko na płytce (sterowniki, prawdziwe Bluetooth i Wi-Fi, ESP32) jest na PC zastąpiony
    fałszywymi sterownikami, więc raport go nie obejmuje; błędy takie jak przepełniony stos czy brak pamięci na
    płytce widać tylko w testach na płytce ([ręczne testy](#testy-i-analiza)).
- **Bez progu procentowego i bez testów dla procentu.** Raport służy do szukania nietestowanych ścieżek, a nie
  do liczby. Test ma rzetelnie sprawdzać zachowanie (wynik, a nie samo wykonanie linii). Czego nie da się w prosty
  sposób sprawdzić automatycznie na PC, idzie do [ręcznych testów](#testy-i-analiza) na płytce, a nie do sztucznego
  testu: testy pisane dla procentu szybko ukrywają prawdziwe problemy.
- **Stan 2026-12-02** (punkt odniesienia: spadek przy kolejnych przebiegach znaczy, że nowy kod przyszedł bez
  testów): linie 86,7% (6412 z 7397), funkcje 93,6% (610 z 652), gałęzie 67,6% (3325 z 4918). Najniżej ekrany
  zależne od sprzętu: `ui/screens/node_join.c` 34,5% (dołączanie przez Bluetooth), `node_history.c` 45,5% (okresy z
  karty), `wifi_scan.c` 50% (skanowanie Wi-Fi); pozostałe pliki powyżej 60%. Dołączanie i historia są sprawdzane
  ręcznie na płytce; przypadki do testu UI dopisuje się przy następnej zmianie w tych ekranach, jeśli da się je
  rzetelnie odtworzyć na PC.

## Wersja Zephyr i budowanie

- Zależności pobiera automatycznie `west` na podstawie manifestu `west.yml`. Repo Imp Lab jest
  repozytorium manifestu; `west update` pobiera Zephyr i moduły.
- Manifest wskazuje **dokładną wersję** Zephyr (tag lub commit) i pobiera **tylko wybrane moduły**
  (lista dozwolonych, np. `hal_espressif`, `lvgl`, `mbedtls`, `fatfs`) — szybsze pobieranie i powtarzalne buildy.
  Na liście są też moduły, których firmware nie używa (`mcuboot`, `zcbor`, `littlefs`).
- Repo Imp Lab i Zephyr leżą obok siebie w jednym katalogu roboczym (`ImpLab/`, `zephyr/`, `modules/`, …);
  obszar roboczy tworzy `west init -l ImpLab`.
- Wersja Zephyr: v4.5.0 — najnowsze wydanie, bo aktualne LTS (3.7) nie obsługuje XIAO ESP32-C6.
- Repo zawiera pełną instrukcję krok po kroku: [`getting-started.md`](getting-started.md).

### Numer wersji firmware

- Wersja aplikacji jest w jej pliku `VERSION` (np. `app/nexus/VERSION`), w formacie `X.Y.Z-dev` dla wersji
  rozwojowych, np. `0.0.1-dev`.
- Każdy build ma dodatkowo **identyfikator z gita**: `git describe --always --dirty --abbrev=12 --match
  '<prefiks>/v*'` liczony tylko z tagów wydań swojej części (prefiks `nexus` albo kod typu węzła,
  [tagi wydań](architecture.md#wersje-firmwareu-protokołu-i-wydania)), z uciętym `<prefiks>/`: `v0.1.0` na commicie
  wydania, `v0.1.0-3-g0123456789ab` trzy commity po nim, sam skrót commita (`0123456789ab`), gdy część nie ma
  jeszcze tagu, i dopisek `-dirty`, gdy build zawiera niezatwierdzone zmiany. Firmware pokazuje go w logu startowym, np.
  `0.0.1-dev (build 0123456789ab)`, więc wiadomo dokładnie, jaki kod jest na płytce. Imp Nexus pokazuje swój także na
  ekranie, a węzeł wysyła swój w informacji o węźle (pole `build`, do 40 znaków,
  [ImpTalk](imptalk.md#6-wiadomości)), więc Imp Nexus pokazuje go w *Node info*, np. `0.0.1 (0123456789ab)`.
  Identyfikator jest wyliczany przy każdym buildzie ([`scripts/build_id.cmake`](../scripts/build_id.cmake)), więc
  jest zawsze aktualny.

## Aktualizacje firmware

- W 0.1.0 firmware wgrywa się **tylko przez USB** (zadanie **Flash**). Obrazy nie są podpisane: bez secure boot
  podpis nie chroni przed kimś z kablem USB.
- Układ flasha ma partycję bootloadera (0x0), dwa sloty obrazu i partycję ustawień (0x3B0000), a budżet obrazu
  (`check-budget.sh`) jest liczony dla jednego slotu, żeby dodanie bootloadera nie przesuwało ustawień ani dziennika
  bezpieczeństwa.

## Dodawanie płytki

> Zasady przenośności: [firmware.md](firmware.md#przenośność-między-płytkami).

Kod Imp Lab nie zależy od płytki: funkcje płytki opisuje devicetree i Kconfig. Od płytki zależą natomiast
konfiguracja, lista płytek w testach i narzędzia pomocnicze (skrypty, zadania VS Code), które
obsługują tylko płytki Espressif.

W przykładach `<płytka>` to pełna nazwa celu Zephyr, np. `xiao_esp32c6/esp32c6/hpcore`, a `<płytka_>` — ta sama
nazwa z `/` zamienionym na `_`, np. `xiao_esp32c6_esp32c6_hpcore` (tak Zephyr nazywa pliki płytki).

### Kroki

#### 1. Sprawdzenie płytki

- [ ] Płytka jest obsługiwana przez wersję Zephyr z [`west.yml`](../west.yml) (`west boards | grep <nazwa>`).
- [ ] Ma **sprzętowe źródło entropii** — wymagane dla Imp Nexus (klucze, UUID) i przez kanarki stosu.
- [ ] Ma elementy wymagane dla danej roli ([Imp Nexus](devices.md#wymagane-i-opcjonalne-elementy), [węzeł](devices.md#węzły)).
- [ ] Moduły producenta (HAL) są w `name-allowlist` w [`west.yml`](../west.yml); po zmianie `west update`.
- [ ] Kompilator dla architektury płytki jest zainstalowany (`west sdk install -t <toolchain>`,
      [getting-started](getting-started.md#7-kompilator-zephyr-sdk)).

#### 2. Konfiguracja aplikacji

W każdej aplikacji, która ma działać na płytce (`app/nexus/`, `app/nodes/IL-TH1/`):

- [ ] `boards/<płytka_>.overlay` — aliasy Imp Lab (np. `implab-status-led`) i węzły `chosen` Zephyra wskazujące
      elementy płytki. Bez nich funkcja jest wyłączana (opcjonalne) albo build kończy się błędem (wymagane).
- [ ] `boards/<płytka_>.conf` — **sprzętowa ochrona stosu** `CONFIG_HW_STACK_PROTECTION=y`, jeśli płytka ją
      obsługuje (RISC-V PMP, ARM MPU). Kanarki stosu z `prj.conf` działają na każdej płytce bez zmian.
- [ ] Podłączenie i przydział pinów opisane w [sprzęcie](hardware.md) (np. [Imp Nexus](hardware.md#przydział-pinów-na-xiao-esp32-c6)).

#### 3. Testy i budowanie

- [ ] Płytka dopisana w `platform_allow` (i `integration_platforms`) w `sample.yaml` aplikacji.
- [ ] Płytka dopisana w `platform_allow` w `testcase.yaml` testów, które mają działać na płytce.
- [ ] Płytka dodana do zadania **Test** w [`.vscode/tasks.json`](../.vscode/tasks.json) (`-p <płytka>`),
      żeby każda zmiana była budowana także dla niej.
- [ ] **Test** przechodzi bez ostrzeżeń.
- [ ] **Analyze** dla nowej płytki (`ImpLab/scripts/analyze.sh <płytka>`), jeśli płytka włącza inne ścieżki
      kodu niż XIAO — bez uwag w kodzie Imp Lab.
- [ ] Rozmiar dziennika bezpieczeństwa (`CONFIG_IMPLAB_SECLOG_ENTRIES`) dobrany do partycji ustawień: wpis zajmuje
      około 100 B, a dziennik nie powinien przekraczać około połowy partycji (na native_sim, z 16 KB, 16 wpisów).

#### 4. Narzędzia dla innego producenta niż Espressif

Skrypty i zadania zakładają płytki Espressif. Dla płytki innego producenta trzeba je rozszerzyć:

- [ ] [`scripts/select-board.sh`](../scripts/select-board.sh) — szuka portów `usb-Espressif_*`; dodać wzorzec
      nazwy portu nowej płytki w `/dev/serial/by-id/`.
- [ ] [`scripts/test-on-board.sh`](../scripts/test-on-board.sh) — mapa sprzętu ma `runner: esp32`; ustawić runner
      płytki (np. `nrfutil`, `jlink`, `openocd`) i sprawdzić, czy potrzebne jest opóźnienie startu
      (`CONFIG_IMPLAB_BOOT_DELAY_MS` — potrzebne przy wbudowanym porcie USB, który po wgraniu łączy się od nowa).
- [ ] Zadania **Build**, **Flash**, **Monitor**, **Flash + Monitor** w [`.vscode/tasks.json`](../.vscode/tasks.json) —
      mają wpisaną płytkę XIAO, `--esp-device` i `west espressif monitor`; dodać zadania dla nowej płytki
      (wgrywanie: opcje jej runnera; monitor: np. rozszerzenie *Serial Monitor*).

#### 5. Weryfikacja i dokumentacja

- [ ] Aplikacja wgrana i sprawdzona na płytce (logi, dioda, elementy z overlay).
- [ ] **Test on board** przechodzi.
- [ ] Stosy wątków zmierzone na płytce (`stacks.conf`) we wszystkich trybach (klient Wi-Fi, własna sieć z kilkoma
  urządzeniami i stroną) i ustawione w `boards/<płytka>.conf`.
- [ ] Sterta jądra zmierzona w **obu** trybach Wi-Fi (klient i własna sieć z kilkoma urządzeniami), a sterownik Wi-Fi
  ma górną granicę buforów, która mieści się w stercie razem z Bluetooth (`kheap_peak`, build *measurement*).
- [ ] Płytka opisana w [getting-started.md](getting-started.md) i [wersji angielskiej](getting-started.en.md)
      (kompilator, pliki binarne producenta, wgrywanie, port).
- [ ] Płytka dopisana w tabeli celów w [firmware.md](firmware.md#testy-i-analiza) i
      [firmware.en.md](firmware.en.md#tests-and-analysis).

## Dobre praktyki w projekcie

**Problem na płytce: najpierw przyczyna, potem decyzja.** Zasady z testu na płytce 2026-12-02 (własna sieć i
strona: przepełniony stos `net_mgmt`, sterta jądra bez granicy dla Wi-Fi, a na końcu telefon wysyłający ruch przez
dane komórkowe):

1. **Diagnoza krok po kroku z obserwacji.** Log, sonda (build *measurement*), jedna zmiana naraz. Sprawdza się też
   rzeczy pozornie niepowiązane (tu: dane komórkowe w telefonie). Szuka się przyczyny, a nie samego obejścia.
2. **Błąd jest błędem, dopóki test nie pokaże inaczej.** Zachowanie można uznać za właściwość albo nowy scenariusz
   użycia dopiero wtedy, gdy ten scenariusz został przetestowany i opisany (tu: zamknięta sieć Imp Nexus jako dobra
   praktyka dla Imp Nexus w pełni offline, [bezpieczeństwo](security.md#dobre-praktyki)).
3. **Gdy na danej płytce nie da się tego naprawić,** opcja zostaje na niej wyłączona: dodatek (`.conf`) albo
   `boards/<płytka>.conf` ([dodatki](#dodatki-firmwareu)).
4. **Ta sama funkcja na mocniejszej płytce.** Jeśli i tam są podobne problemy, rozważa się przebudowę tej funkcji.
   Przebudowa nigdy nie jest pierwszym krokiem.

**Wnioski z tego testu, które dotyczą całego projektu:**
- **Pomiar w każdym trybie pracy.** Stosy i sterty mierzone w jednym trybie (klient Wi-Fi) nie mówią nic o innym
  (własna sieć z kilkoma urządzeniami).
- **Zmiana przekrojowa to nowy pomiar całości.** Dziennik bezpieczeństwa zmienił koszt zwykłego zdarzenia w każdym
  module (zapis do flash), także w callbacku Wi-Fi. Po zmianie w zdarzeniach, logach albo zapisie stosy mierzy się
  od nowa wszędzie, a nie tylko w zmienionym module.
- **Każdy duży użytkownik wspólnej pamięci ma górną granicę albo własną pulę:** sterownik Wi-Fi (bufory), TLS
  (sterta libc tylko dla mbedTLS), LVGL (własna pula). Wyjątki tylko świadome i zależne od płytki.
