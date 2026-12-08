# Format karty SD 1 — specyfikacja

> Pliki, które Imp Nexus zapisuje na karcie SD. Specyfikacja ma wystarczyć, żeby odczytać dane z karty w
> komputerze albo napisać narzędzie, które je czyta, bez czytania kodu. Opis działania (kiedy Imp Nexus pisze, ekrany,
> limit) jest w [urządzeniach](devices.md#przechowywanie-danych-na-karcie-sd), kody w [kodach](codes.md).
> Przykładowa karta z wszystkimi plikami: [`doc/card-example/`](card-example/IMPLAB/).
> English: [card.en.md](card.en.md).

## Spis treści

1. [Wstęp](#1-wstęp)
2. [Karta i pliki](#2-karta-i-pliki)
3. [FORMAT.TXT i numer formatu](#3-formattxt-i-numer-formatu)
4. [Zasady wspólne plików CSV](#4-zasady-wspólne-plików-csv)
5. [Pliki danych](#5-pliki-danych)
6. [CURRENT.TXT](#6-currenttxt)
7. [Zdarzenia](#7-zdarzenia)
8. [Historia węzłów](#8-historia-węzłów)
9. [Podsumowania](#9-podsumowania)
10. [Log](#10-log)
11. [Co Imp Nexus usuwa](#11-co-imp-nexus-usuwa)
12. [Wersja i zgodność](#12-wersja-i-zgodność)
13. [Wektory testowe](#13-wektory-testowe)

## 1. Wstęp

- Karta to **zapis wszystkich danych** Imp Nexus: każda wartość każdego pomiaru, zdarzenia, historia węzłów i
  log. Imp Nexus pisze na kartę zawsze, także bez serwera. Dane da się odczytać po wyjęciu karty, w każdym arkuszu
  i każdym języku programowania, bez narzędzi Imp Lab.
- Pliki danych, podsumowań, zdarzeń, historii węzłów i logu są **tylko dopisywane**: Imp Nexus nie poprawia w nich
  linii ani ich nie przestawia. Wyjątki: końcówka ucięta przy utracie zasilania ([4](#4-zasady-wspólne-plików-csv)),
  `CURRENT.TXT`, który Imp Nexus nadpisuje ([6](#6-currenttxt)), i całe pliki z [11](#11-co-imp-nexus-usuwa).
- Każda linia danych ma **sumę CRC**, więc linia uszkodzona albo ucięta (utrata zasilania) jest rozpoznawana.
- Karta może być wyjęta w każdej chwili i zmieniona w komputerze przez każdego, kto ma do niej dostęp. Imp Nexus
  traktuje jej zawartość jak dane z zewnątrz: sprawdza każdą linię, którą czyta, i nie trzyma na niej niczego, od
  czego zależy jego działanie albo bezpieczeństwo (klucze, PIN, hasła są tylko we flash).

## 2. Karta i pliki

- Karta: **FAT32 z tablicą partycji MBR** albo FAT32 bez tablicy partycji. GPT i exFAT nie są obsługiwane.
- Imp Nexus **nigdy nie formatuje karty** i nie usuwa niczego poza swoimi plikami z [11](#11-co-imp-nexus-usuwa).
- Wszystko jest w katalogu `IMPLAB/` w głównym katalogu karty. Inne pliki i katalogi na karcie Imp Nexus pomija.

```text
IMPLAB/
├── FORMAT.TXT               format plików na karcie (3)
├── EVENTS.CSV               zdarzenia (7)
├── NODES.CSV                historia węzłów (8)
├── DATA/
│   ├── CURRENT.TXT          bieżący plik danych (6)
│   ├── 2026/
│   │   ├── 20261123.CSV     dane jednej doby (5)
│   │   └── 20261123.SUM     podsumowania 15 min tej doby (9)
│   └── 2000/
│       └── 20000101.CSV     dane z czasem niepewnym (5)
└── LOG/
    └── LOG0.LOG … LOG3.LOG  log tekstowy, LOG0 najnowszy (10)
```

- Nazwy plików i katalogów wielkimi literami, mieszczą się w układzie 8.3.

## 3. FORMAT.TXT i numer formatu

- `IMPLAB/FORMAT.TXT` ma jedną linię: `implab card format 1`, zakończoną CRLF. Liczba to **numer formatu**
  plików na karcie. Ta specyfikacja opisuje format **1**.
- Imp Nexus z formatem *N* przy włożeniu karty:

  | Na karcie | Co robi Imp Nexus |
  |---|---|
  | brak `IMPLAB/FORMAT.TXT` i brak `IMPLAB/EVENTS.CSV` (karta nowa) | zapisuje `FORMAT.TXT` z formatem *N* i zaczyna pisać |
  | format od 1 do *N* | pisze |
  | format większy niż *N* | **nie pisze nic**: zdarzenie `card_newer` (`E4103`), dane zostają nietknięte |
  | `FORMAT.TXT` nieczytelny (inny tekst, 0, pusty) | jak format większy |
  | brak `FORMAT.TXT`, ale jest `EVENTS.CSV` (zapisane przez coś innego) | jak format większy: układ nieznany |

- Starszy firmware nie zna układu nowszego formatu, więc nie pisze na takiej karcie, żeby nie zepsuć jej
  danych. Odczyty czekają wtedy w pamięci jak bez karty.

## 4. Zasady wspólne plików CSV

Dotyczą plików `.CSV` i `.SUM`; `CURRENT.TXT` ma sumę tak samo ([6](#6-currenttxt)).

- Zgodne z CSV (RFC 4180): przecinek jako separator, pierwsza linia to **nagłówek**, linie kończą się **CRLF**
  (`\r\n`). Czytnik przyjmuje też linie zakończone samym LF (plik zmieniony w edytorze).
- Tylko znaki **ASCII**, bez cudzysłowów: żadne pole nie zawiera przecinka, cudzysłowu ani końca linii, więc
  nic nie jest ujęte w cudzysłów. Liczby z **kropką** dziesiętną.
- **CRC:** ostatnie pole linii to CRC-32 (IEEE 802.3, jak `zlib.crc32`) wszystkich bajtów linii **przed
  przecinkiem**, który je poprzedza, zapisane jako **8 małych cyfr szesnastkowych**. Nagłówek nie ma CRC. Linia ze
  złą sumą albo złą liczbą pól jest uszkodzona: czytnik ją pomija (i może zgłosić), reszta pliku jest ważna.

  ```python
  head, _, crc = line.rpartition(",")
  ok = zlib.crc32(head.encode("ascii")) == int(crc, 16)
  ```

- **Czas** w ISO 8601 co do sekundy, czas lokalny z przesunięciem od UTC: `2026-11-23T16:00:00+01:00`.
  Przesunięcie jednoznacznie wskazuje chwilę także w godzinie, która powtarza się przy zmianie czasu.
- **Flagi** (`flags`): litery, puste pole = brak flag. Dziś tylko `U`: **czas niepewny**, zegar nie był
  ustawiony i czas biegnie od `2000-01-01T00:00:00` od startu Imp Nexus. Taki czas **nie ma przesunięcia**
  (`2000-01-01T00:00:05`). Inne wielkie litery to flagi nowszego firmware'u: czytnik je pomija; znak inny
  niż wielka litera oznacza linię uszkodzoną.
- **Nazwy:**
  - czujnik i wielkość (`sensor`, `quantity`): `a-z 0-9 _ - .`, najwyżej 23 znaki (np. `i2c0-38`, `temperature`);
  - nazwa węzła (`node_name`): litery i cyfry ASCII, spacja, `_ - .`, najwyżej 20 znaków, nie zaczyna się od
    `= + - @` (arkusz nie potraktuje jej jak formuły).
- **Wartości** w jednostkach metrycznych/SI, zapisane z liczbą miejsc po przecinku podaną przy wielkości
  (lista wielkości, [8](#8-historia-węzłów)): `12.57`, `81.4`, `600`, `-3.5`.
- Utrata zasilania albo wyjęcie karty w trakcie zapisu może zostawić na końcu pliku uciętą linię albo zera.
  Zanim Imp Nexus dopisze coś do pliku (dane, `.SUM`, `EVENTS.CSV`, `NODES.CSV`), obcina wszystko po ostatnim
  końcu linii (LF); plik bez pełnej linii zostaje opróżniony i dostaje nowy nagłówek. Czytnik pomija taką
  końcówkę jak linię uszkodzoną.

## 5. Pliki danych

- `IMPLAB/DATA/rrrr/rrrrmmdd.CSV`: jeden plik na dobę (data lokalna), katalog na rok. Odczyty z czasem
  niepewnym (`U`) trafiają do pliku swojej daty, czyli do katalogu `2000`.
- **Jedna linia to jedna wartość.** Wszystkie wartości jednego pomiaru mają ten sam `seq`.

  ```text
  seq,time,flags,node,node_name,sensor,quantity,value,crc
  2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,temperature,12.57,1bba2313
  2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,relative_humidity,81.4,8fdd9cf9
  ```

  | Pole | Opis |
  |---|---|
  | `seq` | numer pomiaru, od 1, rośnie o 1 i **nigdy się nie powtarza** na karcie (także po cofnięciu zegara) |
  | `time` | czas pomiaru ([4](#4-zasady-wspólne-plików-csv)) |
  | `flags` | `U` albo puste |
  | `node` | `node_id`: 0 to Imp Nexus, węzły od 1; numer nie przechodzi na inny węzeł, także po zapomnieniu |
  | `node_name` | nazwa węzła w chwili zapisu (domyślnie `node-N`, Imp Nexus: `Imp Nexus`); zmiana nazwy nie zmienia `node` |
  | `sensor` | identyfikator czujnika w urządzeniu, np. `i2c0-38` (magistrala i adres), `sys` (sam układ) |
  | `quantity` | nazwa wielkości, np. `temperature`, `relative_humidity`, `uptime` |
  | `value` | wartość ([4](#4-zasady-wspólne-plików-csv)) |
  | `crc` | CRC linii |

- Czujnik `sys` Imp Nexus co 10 min: `mcu_temperature` (°C), `uptime` (s), `heap_free`, `heap_peak`,
  `kheap_free`, `kheap_peak`, `lvgl_peak` (B), `sd_free_mb` (MB); każda wielkość tylko wtedy, gdy build ma daną
  funkcję (np. `lvgl_peak` z ekranem). Węzły wysyłają własne `sys`
  (np. `mcu_temperature`, `uptime`).
- Co znaczy dana para `node` + `sensor` + `quantity` (typ czujnika, liczba miejsc po przecinku), mówi
  historia węzłów ([8](#8-historia-węzłów)).

## 6. CURRENT.TXT

- `IMPLAB/DATA/CURRENT.TXT` wskazuje plik, do którego Imp Nexus teraz pisze: jedna linia ścieżki względem
  `DATA/`, numeru `seq` z chwili wyboru pliku i CRC jak w CSV (bez nagłówka):

  ```text
  2026/20261123.CSV,2,8c1b90f9
  ```

- Imp Nexus zapisuje go za każdym razem, gdy otwiera plik danych do pisania (start, włożenie karty, nowa doba),
  **przed** pierwszą nową linią; `seq` w nim to numer, który dostanie następny pomiar. Przy starcie następny
  `seq` to większy z: `seq` z `CURRENT.TXT` i ostatni poprawny `seq` wskazanego pliku plus 1. Bez poprawnego
  `CURRENT.TXT` Imp Nexus przegląda końce wszystkich plików danych.
- Czytnik danych nie potrzebuje tego pliku: to pomoc dla Imp Nexus przy starcie.

## 7. Zdarzenia

- `IMPLAB/EVENTS.CSV`: krótkie zapisy tego, co się stało, jeden plik na kartę.

  ```text
  time,flags,event,code,detail,crc
  2026-11-23T16:05:12+01:00,,pin_wrong,E6901,attempt=1 by=web ip=192.168.0.23,8ad31308
  ```

  | Pole | Opis |
  |---|---|
  | `time`, `flags` | jak w danych ([4](#4-zasady-wspólne-plików-csv)) |
  | `event` | nazwa zdarzenia (tabela niżej): `a-z _` |
  | `code` | kod wyniku, litera i 4 cyfry ([kody](codes.md)); `S0000`, gdy zdarzenie nie jest błędem |
  | `detail` | pola `nazwa=wartość` oddzielone spacją, najwyżej 63 znaki; może być puste; nigdy kod |
  | `crc` | CRC linii |

- W `detail` są tylko znaki `a-z A-Z 0-9`, spacja i `_ . = : / -`. Nazwa pola znaczy wszędzie to samo
  (`node` to `node_id`, `count` ile sztuk, `devices` ile teraz, `repeats` ile razy to samo nie trafiło do zapisu od
  poprzedniej linii, najwyżej co godzinę). Czytnik pomija pola, których nie zna.
- W zdarzeniach **nie ma danych wrażliwych**: PIN-u, haseł, kluczy, nazwy sieci Wi-Fi ani adresów MAC.
  Zapisany jest fakt („błędny PIN”), nigdy dane.
- Kolumna *Dziennik* oznacza zdarzenia zapisywane też w **dzienniku bezpieczeństwa** we flash
  ([bezpieczeństwo](security.md)); należy do nich każde zdarzenie z kodem rodzaju 9.

| Zdarzenie | Kod | `detail` | Dziennik |
|---|---|---|---|
| `boot` | `S0000`; restart przez watchdog `E4501`, po awarii `E4502`, przy niskim napięciu `E4503` | `reset=` przyczyna (`power_on`, `reset_pin`, `software`, `watchdog`, `fault`, `brownout`, `unknown`, `other`), `fw=` wersja, `build=` wynik `git describe --always --dirty --abbrev=12` (np. `0123456789ab`, `0.1.0`, `0.1.0-3-g0123456789ab-dirty`) | ✓ |
| `time_set` | `S0000` | `by=user uptime=` s od startu (ekran); `by=web ip=… uptime=` s (strona lokalna); `by=sntp uptime=` s (zegar nie był ustawiony) albo `by=sntp diff_s=` poprawka w s | ✓ |
| `card_inserted` | `S0000` | `size_mb=` | ✓ |
| `card_removed` | `S0000` | — | ✓ |
| `card_unreadable` | `E4102` | `size_mb=` | |
| `card_newer` | `E4103` | `size_mb=` (zapisane na następnej karcie, na którą Imp Nexus może pisać) | ✓ |
| `card_failed` | `E4101` | `size_mb=` (zapisane na następnej karcie, na którą Imp Nexus może pisać) | |
| `data_warning`, `data_critical` | `E4104`, `E4105` | `used_pct=` | |
| `data_deleted` | `E4106` | `file=` ścieżka względem `IMPLAB/`, np. `DATA/2025/20251123.CSV` | |
| `values_lost` | `E4107` | `count=` utracone wartości | |
| `setting_changed` | `S0000` | `setting=` nazwa ustawienia, nigdy wartość; `node=` przy ustawieniu węzła | ✓ |
| `settings_newer` | `E4202` | `format=` | ✓ |
| `pin_set`, `pin_removed` | `S0901`, `S0902` | — | ✓ |
| `pin_wrong` | `E6901` | `attempt=` próba od ostatniego dobrego PIN-u; przy stronie lokalnej `by=web ip=` | ✓ |
| `pin_locked` | `E6902` | `wait=` s; przy stronie lokalnej `by=web ip=` | ✓ |
| `wifi_connected` | `S0000` | `ip=` adres Imp Nexus w sieci lokalnej | |
| `wifi_lost` | `E6105` | — | |
| `wifi_failed` | `E6101`–`E6104` (przyczyna) | — | |
| `wifi_ap_started` | `S0000` | — | ✓ |
| `wifi_ap_joined` | `S0000` | `devices=`, `repeats=` | ✓ |
| `wifi_ap_left` | `S0000` | `devices=` | |
| `node_joined` | `S0905` | `node=`, `again=` 1, gdy węzeł był znany | ✓ |
| `node_removed` | `S0906` | `node=` | ✓ |
| `node_error`, `node_error_cleared` | kod błędu czujnika, np. `E1201` (ten sam na początku i na końcu) | `node=`, przy początku `sensor=` | |
| `node_cmd` | `S0000` | `node=`, `cmd=` (`ping`, `set_interval`, `forget`), `arg=` | |
| `node_cmd_result` | wynik polecenia ([kody](codes.md#74-łącze-węzeł--imp-nexus-e3)) | `node=`, `cmd=`, `arg=` | |
| `node_refused` | `E3901`, `E3902` | `node=`, `repeats=` | ✓ |
| `node_silent` | `E3102` | `node=`, `quiet_s=` | |
| `node_back` | `S0000` | `node=` | |
| `node_firmware` | `S0000` | `node=`, `from=`, `to=` wersje `a.b.c` | ✓ |
| `node_event`, `node_event_cleared` | kod przysłany przez węzeł (ten sam na początku i na końcu stanu) | `node=` i pola zależne od kodu (niżej); `age_s=`, gdy zdarzenie było wcześniej niż odbiór | |
| `warning`, `warning_cleared` | `E1401` powyżej maksimum, `E1402` poniżej minimum | `node=`, `q=` wielkość, `limit=max` albo `limit=min`, przy początku `value=` | |
| `node_offline` | `S0000` | `node=` | |
| `node_online` | `S0000` | `node=`, `by=user` albo `by=messages` | |
| `web_certificate` | `S0904` | — | ✓ |
| `web_enabled` | `S0000`, bez PIN-u `E6904` | `auth=pin` albo `auth=none` | ✓ |
| `web_disabled` | `S0000` | — | ✓ |
| `web_login` | `S0903` | `ip=` | ✓ |
| `web_logout` | `S0000` | `by=` (`user`, `screen`, `timeout`, `pin`, `replaced`) | ✓ |
| `web_busy` | `E6903` | `ip=` | ✓ |
| `web_download` | `S0000` | `file=` ścieżka względem `IMPLAB/`, np. `EVENTS.CSV`, `DATA/2026/20261123.CSV` | ✓ |
| `setup_started` | `S0000` | `by=boot` (BOOT przytrzymany przez 5 s, Imp Nexus bez ekranu) | ✓ |
| `setup_ended` | `S0000` | `reason=saved` (*Finish* na stronie) albo `reason=timeout` | ✓ |

Pola `node_event` według kodu: `S0201`, `E2501`–`E2503` `reason=` (jak `reset=` w `boot`); `S0301` `up= down=`
(RSSI w dBm) `sent= unacked=`; `E3103` `repeats=`; `E2504` `temp=` (°C); `E2202` `free=` (B); inny kod `arg=`
(liczba z wiadomości).

- Nowe zdarzenia i nowe pola mogą dojść bez zmiany formatu ([12](#12-wersja-i-zgodność)); czytnik pomija
  zdarzenie, którego nie zna, ale może pokazać jego kod.

## 8. Historia węzłów

- `IMPLAB/NODES.CSV` łączy `node` z danych z węzłem: jego `node_uuid`, typem, nazwami w czasie i listą
  wielkości. Plik jest tylko dopisywany; **obowiązuje ostatnia linia danego węzła**.

  ```text
  time,flags,event,node,node_uuid,node_type,node_name,quantities,crc
  2026-11-23T16:00:04+01:00,,joined,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,node-1,i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0,9576edf8
  2026-11-23T16:01:30+01:00,,renamed,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,Cellar,,4241ec4b
  ```

  | Pole | Opis |
  |---|---|
  | `event` | `joined` dołączenie, `renamed` zmiana nazwy, `forgotten` zapomnienie, `known` stan węzła (niżej) |
  | `node` | `node_id` |
  | `node_uuid` | UUID węzła, 36 znaków, małe litery ([ImpTalk](imptalk.md#5-dołączanie)) |
  | `node_type` | kod typu węzła, np. `IL-TH1` ([ImpTalk](imptalk.md#5-dołączanie)); puste, gdy Imp Nexus go nie zna |
  | `node_name` | nazwa węzła ([4](#4-zasady-wspólne-plików-csv)) |
  | `quantities` | lista wielkości w `joined` i `known`, w pozostałych puste |

- **Lista wielkości:** pozycje oddzielone `;`, każda `czujnik/wielkość/miejsca_po_przecinku`. Przy pierwszej
  wielkości czujnika może być jego typ po dwukropku: `i2c0-38:AHT10/temperature/2`. Kolejność to numery wielkości
  w wiadomościach ImpTalk.
- `known`: linie ze stanem wszystkich węzłów, gdy plik jest nowy albo część linii przepadła (długo bez karty),
  oraz gdy podpisane informacje o węźle podają inny kod typu niż prośba o dołączenie (wtedy obowiązuje kod z `known`).
- Po `forgotten` numer `node` nie wraca do innego węzła. Ten sam węzeł dołączony ponownie przed zapomnieniem
  zachowuje `node` (linia `joined`, zdarzenie `node_joined again=1`).

## 9. Podsumowania

- `IMPLAB/DATA/rrrr/rrrrmmdd.SUM` obok pliku doby: dla każdej wielkości każdego węzła (i Imp Nexus) liczba
  wartości, minimum, maksimum i średnia z każdych **15 min**, do wykresów 24 h i 7 d. Plik danych zawsze ma każdą
  wartość; podsumowania to skrót.

  ```text
  time,node,sensor,quantity,count,min,max,avg,crc
  2026-11-23T16:00:00+01:00,1,i2c0-38,temperature,2,12.57,12.61,12.59,df642a9d
  ```

  | Pole | Opis |
  |---|---|
  | `time` | początek 15 min (`:00`, `:15`, `:30`, `:45`) |
  | `node`, `sensor`, `quantity` | jak w danych |
  | `count` | liczba wartości, od 1 |
  | `min`, `max`, `avg` | z tą samą liczbą miejsc po przecinku co wartości; `avg` zaokrąglona, połówka od zera |

- Wartości z czasem niepewnym nie mają podsumowań (katalog `2000` nie ma plików `.SUM`).
- Wartość spóźniona (odczyt węzła z jego wiekiem), której okno jest już zapisane, liczy się w oknie, które trwa.
- Imp Nexus liczy naraz najwyżej 40 wielkości (ustawienie firmware'u `CONFIG_IMPLAB_STORAGE_SUMMARY_CELLS`).
  Kolejne nie mają podsumowań w tym oknie; plik danych ma je wszystkie.
- Okno, które trwa, Imp Nexus zapisuje częściami (co 5 min i przy zamknięciu karty), więc **jedno okno może mieć
  kilka linii**. Czytnik je łączy: dodaje `count`, bierze najmniejsze `min` i największe `max`, a `avg` liczy jako
  średnią ważoną przez `count`.
- Po utracie zasilania albo wyjęciu karty w `.SUM` może brakować do 5 min ostatniego okna; plik danych ma każdą
  wartość.

## 10. Log

- `IMPLAB/LOG/LOG0.LOG` … `LOG3.LOG`: log tekstowy Imp Nexus dla diagnostyki, `LOG0` najnowszy. Po
  przekroczeniu 1 MB pliki przesuwają się o jeden numer, a najstarszy jest usuwany (liczba i rozmiar plików to
  ustawienia firmware'u).
- Linia zaczyna się od czasu od startu `[hh:mm:ss.mmm]`, a po ustawieniu zegara od daty
  `[2026-11-23T16:00:07.123+01:00]`. Tekst, który przepadł bez karty, zastępuje linia `[N B of log lost]`.
- Treść logu to tekst dla ludzi, **nie format**: może się zmieniać w każdej wersji. Narzędzia czytają
  `EVENTS.CSV`, nie log. W logu nie ma danych wrażliwych, tak jak w zdarzeniach.

## 11. Co Imp Nexus usuwa

- **Limit danych** (domyślnie cała karta minus 64 MB rezerwy, a karta mniejsza niż rezerwa: połowa karty) liczy
  tylko pliki `DATA/` (`.CSV` i `.SUM`); log, `EVENTS.CSV` i `NODES.CSV` się do niego nie liczą.
- Po przekroczeniu limitu, a także gdy wolnego miejsca na karcie jest mniej niż rezerwa (np. zajmują je inne
  pliki), Imp Nexus usuwa **najstarsze pliki doby** po jednym: najpierw `.CSV`, potem `.SUM` tej doby, każdy ze
  swoim zdarzeniem `data_deleted`. Katalog `2000` usuwa na końcu, a plików bieżącej doby (`.CSV` i `.SUM`)
  nigdy. Pusty katalog roku znika razem z ostatnim plikiem.
- Pliki logu przy rotacji ([10](#10-log)).
- Nic więcej: `EVENTS.CSV`, `NODES.CSV`, `FORMAT.TXT` i pliki spoza `IMPLAB/` zostają.

## 12. Wersja i zgodność

- Numer formatu rośnie **tylko wtedy, gdy starszy firmware odczytałby kartę źle**: inna kolumna, inne
  znaczenie pola, inna nazwa albo układ plików. Zgodne rozszerzenia go nie zmieniają: nowe zdarzenie, nowe pole w
  `detail`, nowa flaga, nowy plik albo katalog w `IMPLAB/`, nowy kod.
- Czytnik pomija to, czego nie zna: zdarzenia, pola `detail`, flagi, pliki. Nie pomija numeru formatu
  wyższego niż zna: wtedy nie powinien zakładać układu z tej specyfikacji.
- Format 1 to format wydany z Imp Lab 0.1.0.

## 13. Wektory testowe

- [`doc/card-example/IMPLAB/`](card-example/IMPLAB/) to przykładowa karta: start bez ustawionego czasu,
  ustawienie czasu, dołączenie węzła IL-TH1, zmiana jego nazwy, odczyty, błędny PIN, polecenie i błąd czujnika.
  Pliki mają końce linii CRLF i sumy CRC policzone niezależnie od firmware (`zlib.crc32`). Sprawdza je
  [`scripts/check-card.py`](../scripts/check-card.py):

  ```sh
  python3 scripts/check-card.py doc/card-example
  ```

- Te same linie testy firmware'u zapisują ze stałych danych i porównują bajt po bajcie (`tests/lib/storage`,
  `tests/lib/events`, `tests/lib/nodes`, `test_card_vectors`), więc opis, przykład i firmware się zgadzają.

`IMPLAB/FORMAT.TXT`

```text
implab card format 1
```

`IMPLAB/DATA/CURRENT.TXT`

```text
2026/20261123.CSV,2,8c1b90f9
```

`IMPLAB/DATA/2000/20000101.CSV`

```text
seq,time,flags,node,node_name,sensor,quantity,value,crc
1,2000-01-01T00:00:05,U,0,Imp Nexus,sys,mcu_temperature,38.9,ba6d09db
1,2000-01-01T00:00:05,U,0,Imp Nexus,sys,uptime,5,0ff0765c
```

`IMPLAB/DATA/2026/20261123.CSV`

```text
seq,time,flags,node,node_name,sensor,quantity,value,crc
2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,temperature,12.57,1bba2313
2,2026-11-23T16:00:10+01:00,,1,node-1,i2c0-38,relative_humidity,81.4,8fdd9cf9
3,2026-11-23T16:02:10+01:00,,1,Cellar,i2c0-38,temperature,12.61,c74f36be
3,2026-11-23T16:02:10+01:00,,1,Cellar,i2c0-38,relative_humidity,81.2,f0fd07ee
4,2026-11-23T16:10:00+01:00,,0,Imp Nexus,sys,mcu_temperature,41.3,0a3aca41
4,2026-11-23T16:10:00+01:00,,0,Imp Nexus,sys,uptime,600,c9731e6d
```

`IMPLAB/DATA/2026/20261123.SUM`

```text
time,node,sensor,quantity,count,min,max,avg,crc
2026-11-23T16:00:00+01:00,1,i2c0-38,temperature,2,12.57,12.61,12.59,df642a9d
2026-11-23T16:00:00+01:00,1,i2c0-38,relative_humidity,2,81.2,81.4,81.3,d4769a85
2026-11-23T16:00:00+01:00,0,sys,mcu_temperature,1,41.3,41.3,41.3,4099ee0e
2026-11-23T16:00:00+01:00,0,sys,uptime,1,600,600,600,8f0a0bd3
```

`IMPLAB/EVENTS.CSV`

```text
time,flags,event,code,detail,crc
2000-01-01T00:00:00,U,boot,S0000,reset=power_on fw=0.1.0 build=0123456789ab,6c8f7119
2000-01-01T00:00:02,U,card_inserted,S0000,size_mb=7580,aa75cfd3
2026-11-23T15:59:50+01:00,,time_set,S0000,by=user uptime=12,fd6e787a
2026-11-23T16:00:04+01:00,,node_joined,S0905,node=1 again=0,c526c8d7
2026-11-23T16:00:05+01:00,,node_event,S0201,node=1 reason=power_on,707c00ec
2026-11-23T16:05:12+01:00,,pin_wrong,E6901,attempt=1 by=web ip=192.168.0.23,8ad31308
2026-11-23T16:06:00+01:00,,node_cmd,S0000,node=1 cmd=set_interval arg=60,8e4e1a3f
2026-11-23T16:06:10+01:00,,node_cmd_result,S0000,node=1 cmd=set_interval arg=60,b9f43877
2026-11-23T16:07:20+01:00,,node_error,E1201,node=1 sensor=i2c0-38,953b8f7c
2026-11-23T16:08:20+01:00,,node_error_cleared,E1201,node=1,00fedff0
```

`IMPLAB/NODES.CSV`

```text
time,flags,event,node,node_uuid,node_type,node_name,quantities,crc
2026-11-23T16:00:04+01:00,,joined,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,node-1,i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0,9576edf8
2026-11-23T16:01:30+01:00,,renamed,1,315caf81-6c1e-4a2b-9d3f-0123456789ab,IL-TH1,Cellar,,4241ec4b
```
