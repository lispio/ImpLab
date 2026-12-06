# Imp Lab — architektura

*[English version](architecture.en.md)*

> Dokument opisuje architekturę Imp Lab w ogólnym zarysie. Szczegóły części są w osobnych dokumentach
> ([lista](#dokumenty)).

## Czym jest Imp Lab

Imp Lab to otwarte oprogramowanie (firmware) urządzeń IoT do **pomiarów** w zastosowaniach takich jak fermentacja,
dojrzewalnie serów i wędlin, piwnice z winem, szklarnie, wędzarnie czy małe stacje pogodowe. W 0.1.0 mierzy
temperaturę i wilgotność.

## Zasady

- **KISS (Keep It Simple, Stupid).** Wybieramy najprostsze rozwiązanie, które działa — w kodzie, narzędziach,
  dokumentacji i architekturze. Bez warstw, opcji i funkcji „na zapas”; standardowe mechanizmy Zephyr zamiast własnych.
- **Bezpieczeństwo jest wyjątkiem od KISS.** Nie upraszczamy go kosztem ochrony, ale też nie komplikujemy:
  sprawdzone standardy i znane mechanizmy, żadnej własnej kryptografii, żadnych warstw bez konkretnego zagrożenia.
- **Działa bez serwera.** Imp Nexus zbiera, przechowuje i pokazuje dane samodzielnie.
- **Łącza i formaty mają publiczną specyfikację** ([ImpTalk](imptalk.md), [kody](codes.md),
  [format karty](card.md)); żadna funkcja urządzenia nie jest dostępna wyłącznie przez zamknięte oprogramowanie.
- **Wiele płytek.** Firmware jest budowany na Zephyr RTOS i nie korzysta z funkcji dostępnych tylko u jednego
  producenta. Jedyną płytką w 0.1.0 jest Seeed XIAO ESP32-C6.
- **Dane należą do użytkownika.** Imp Nexus zapisuje surowe pomiary, zawsze najpierw na własnej karcie SD.

## Elementy systemu

```mermaid
flowchart LR
  N1[Węzeł] -- "ImpTalk (BLE)" --> M[Imp Nexus]
  N2[Węzeł] -- "ImpTalk (BLE)" --> M
  M -- "strona lokalna (Wi-Fi)" --> B[Przeglądarka]
```

| Element | Rola | Szczegóły |
|---|---|---|
| **Imp Nexus** | ekran dotykowy, karta SD, Wi-Fi, zasilanie z sieci; zbiera dane z węzłów, przechowuje je i pokazuje | [urządzenia: Imp Nexus](devices.md#imp-nexus) |
| **Węzeł** | same czujniki, bez ekranu; zasilanie z sieci (IL-TH1); raportuje do Imp Nexus przez BLE | [urządzenia: węzły](devices.md#węzły) |
| **Przeglądarka** | strona lokalna serwowana przez Imp Nexus (dodatek `web.conf`): pobieranie plików z karty | [komunikacja: strona lokalna](communication.md#strona-lokalna) |

| | Imp Nexus | Węzeł |
|---|---|---|
| Sieć IP | do czasu z SNTP i strony lokalnej; bez niej Imp Nexus działa dalej | niepotrzebna |
| Ekran | wymagany | brak |
| Czujniki | czujnik `sys` (stan Imp Nexus) | dowolny zestaw czujników (IL-TH1: AHT10 i `sys`) |
| Przechowywanie danych | karta SD | brak |
| Identyfikator | `hw_id` (tylko lokalnie) | `node_uuid` + `node_id` nadany przez Imp Nexus |
| Zasilanie | z sieci | z sieci (IL-TH1) |

## Przepływ danych

1. Czujnik Imp Nexus albo węzła wykonuje pomiar okresowo.
2. Węzeł przekazuje odczyty do Imp Nexus przez `ImpTalk`.
3. Imp Nexus nadaje odczytowi rosnący numer `seq` i **zapisuje go na karcie SD**.
4. Odczyty są dostępne lokalnie: na ekranie, na karcie i jako pliki do pobrania z lokalnej strony.

Imp Nexus zapisuje surowe odczyty bez zmian; podsumowania 15-minutowe do wykresów są osobnymi plikami `.SUM` obok
([format karty](card.md)). Nie kalibruje i nie przelicza jednostek. Szczegóły: [model danych](#model-danych),
[przechowywanie na karcie](devices.md#przechowywanie-danych-na-karcie-sd).

## Model danych

### Hierarchia

Dane opisuje hierarchia **Imp Nexus → węzeł → czujnik → wielkość**:

```
Imp Nexus
 ├── węzeł 0 = sam Imp Nexus
 │     └── czujnik "sys"                    → mcu_temperature, uptime, heap_free, …, sd_free_mb
 └── węzeł 1 (IL-TH1)
       ├── czujnik "i2c0-38"     (aht10)    → temperature, relative_humidity
       └── czujnik "sys"                    → mcu_temperature, uptime
```

- `sensor_id` jest **stały i wyliczany ze sprzętu**, żeby przetrwał restart: `i2c<magistrala>-<adres>`, `sys` dla
  diagnostyki. Nowy czujnik = nowy `sensor_id`.
- Lista typów czujników jest otwarta. Wielkości pochodzą z katalogu w specyfikacji protokołu;
  wielkości spoza katalogu mają przedrostek `x_`.

### Surowe dane

- **Imp Nexus zapisuje wyłącznie surowe wartości.** Nie uśrednia ich w zapisie, nie kalibruje i nie przelicza
  jednostek; podsumowania do wykresów są osobnymi plikami.

### Wersje formatów

- Dane zapisane na urządzeniu mają numer formatu: ustawienia we flash (`implab/format`) i pliki na karcie
  (`IMPLAB/FORMAT.TXT`). Numer rośnie tylko przy zmianie, którą starszy firmware odczytałby źle.
- Starszy firmware nie zapisuje karty w nowszym formacie, a z nowszych ustawień używa tych, które zna
  ([pliki na karcie](devices.md#pliki-na-karcie), [ustawienia](devices.md#ustawienia-i-pin)).

### Wersje firmware'u, protokołu i wydania

- **Każda część ma własną wersję.** Imp Nexus i każdy typ węzła (np. `IL-TH1`, także typy innych autorów) mają
  osobny numer w swoim pliku `VERSION` (`app/nexus/VERSION`, `app/nodes/IL-TH1/VERSION`). Imp Nexus może zostać na
  stabilnej wersji, gdy prace idą nad węzłami.
- **Numery według semver** (`major.minor.patch`):

  | Zmiana | Numer | Przykłady |
  |---|---|---|
  | **niezgodna**: stare urządzenia albo dane przestają działać z nowym | **major** | nowa wersja ImpTalk, której stary firmware nie rozumie; dane, których nowy firmware nie odczyta bez działania użytkownika (np. węzeł trzeba dołączyć ponownie) |
  | **nowa funkcja**, a stare działa dalej | **minor** | nowy typ węzła, zmiany w UI, **zgodne rozszerzenie protokołu**: nowe pole informacji o węźle, nowy kod zdarzenia, nowy typ wiadomości z zakresu zarezerwowanego, nowe łącze dla tych samych wiadomości |
  | **poprawka** bez nowych funkcji | **patch** | poprawka błędu, zmiana czcionki |

  Przed 1.0.0 kolejne wydania Imp Lab to minor (0.1.0, 0.2.0, …); zasady zgodności obowiązują od 0.1.0 (np. 0.2.0
  czyta dane z 0.1.0).
- **Zgodność Imp Nexus–węzeł wyznacza wersja ImpTalk, a nie numery firmware'u.** Wersja ImpTalk (1, pierwszy bajt
  każdej wiadomości i dane dołączenia) rośnie **tylko przy zmianie niezgodnej**; zgodne rozszerzenia, w tym nowe
  łącze, zostawiają ją bez zmian.
  - Imp Nexus obsługuje każdy węzeł, który mówi obsługiwaną przez niego wersją ImpTalk, niezależnie od numeru firmware'u
    węzła (Imp Nexus nie zna numeracji typów innych autorów i nie musi).
  - Wpis wydania w liście zmian podaje przy Imp Nexus obsługiwane wersje ImpTalk (np. „ImpTalk 1”), a przy typie
    węzła wymaganą (np. „ImpTalk 1, Imp Nexus ≥ 0.1.0”). Podniesienie wersji ImpTalk to major tego firmware'u, który
    przestaje rozumieć poprzednią.
- **Wydania jako tagi git** (adnotowane `git tag -a`, tylko na gałęzi `main`, tworzy je tylko właściciel repo):
  - `nexus/v0.1.1`, `IL-TH1/v0.1.2`: wydanie **jednej części**, zwykły rodzaj wydania. Prefiks to `nexus` albo kod
    typu węzła, numer to numer z pliku `VERSION` tej części.
  - `v0.1.0`, `v0.2.0`, …: rzadkie wydanie **całego Imp Lab**; części w tym commicie działają razem. Ten sam commit
    ma też tagi części, które się zmieniły. Pierwsze wydanie open source ma trzy tagi: `v0.1.0`, `nexus/v0.1.0` i
    `IL-TH1/v0.1.0`.
  - Wydanie poprawkowe powstaje na gałęzi `fix/<wydana wersja>-<nazwa>` od tagu tej wersji i dostaje następny wolny
    numer.
- **Identyfikator buildu** liczy się tylko z tagów swojej części i jest bez prefiksu
  ([numer wersji firmware](firmware.md#numer-wersji-firmware)), np. `v0.1.0-3-g0123456789ab`.
- Każde wydanie ma wpis w [liście zmian](CHANGELOG.pl.md) (EN: [`CHANGELOG.md`](../CHANGELOG.md)); nagłówek wpisu
  to dokładnie tag, np. `## nexus/v0.1.1 — 2027-01-15`.

### Reprezentacja wartości

- Dane to głównie liczby całkowite i zmiennoprzecinkowe o małej precyzji; przesyłane ilości są małe.
- Wartości są zapisywane jako **liczby całkowite ze skalą** (np. `2481` przy skali `0.01` = 24,81).
  Unika to błędów zaokrągleń i zmniejsza rozmiar wiadomości.
- Skala to liczba miejsc po przecinku **dla każdej wielkości** z listy wielkości
  ([`lib/sensors/models.c`](../lib/sensors/models.c)), bo jedna precyzja nie wystarcza wszystkim.
  Przykłady:

  | Wielkość | Przykładowa skala | Powód |
  |---|---|---|
  | `temperature` | `0.01` | 24,81 °C |
  | `specific_gravity` | `0.0001` | 1,0480 — przy 2 miejscach po przecinku 1,048 i 1,052 dają tę samą wartość |
  | `co2` | `1` | ppm, liczba całkowita |

- Implementacja: `implab_value_from_sensor()` w [`lib/value`](../lib/value/value.c)
  ([nagłówek](../include/implab/value.h)) — zamiana odczytu czujnika Zephyr na liczbę całkowitą ze skalą,
  z zaokrągleniem do najbliższej wartości; testy w [`tests/lib/value`](../tests/lib/value/src/main.c).

### Kody błędów i poleceń

- Wyniki, błędy i polecenia systemowe są przesyłane jako **numery**, a nie jako tekst.
- **Jeden kod wyniku wszędzie:** ten sam kod widać na ekranie Imp Nexus, w logu, w zdarzeniach na karcie
  i na serwerze, bez tłumaczenia jednego kodu na drugi. Zapisuje się go jako literę i 4 cyfry: `E` dla błędów,
  `S` dla sukcesu:

  ```text
  E 1 101                                     S 0 000
    │  └── konkretny błąd w obszarze (101)      │  └── rodzaj sukcesu (000 = wykonane)
    └───── obszar, czyli grupa błędów             └───── obszar 0 = sukces
           (1 = czujnik)
  ```

  Pierwsza z trzech cyfr to rodzaj (przyczyny albo sukcesu), np. `E12xx` to odczyt czujnika, a `x00` to ogólny
  kod danego rodzaju. W wiadomościach (ImpTalk, ImpSync) jest tylko liczba (2 bajty); litera wynika z liczby:
  poniżej 1000 `S`, od 1000 `E`. W bazie danych `code = 0` to wykonane, `code < 1000` to sukces, a
  `code >= 1000` to błąd.

  | Obszar | Czego dotyczy | Rodzaje |
  |---|---|---|
  | S0xxx | sukces | rodzaj to obszar, którego sukces dotyczy, jak w błędach: 0 wykonane (`S0000`, w wiadomościach 0, to samo co „brak błędu”), 2 węzeł (`S0201` start węzła), 3 łącze węzeł ↔ Imp Nexus (`S0301` raport łącza), 8 własne wyniki typu węzła (`S0801`–`S0899`), 9 udane działania związane z bezpieczeństwem; reszta zarezerwowana |
  | E1xxx | czujnik | 1 niedostępny, 2 odczyt, 3 kalibracja i ustawienia, 4 progi użytkownika |
  | E2xxx | sam węzeł | 1 zasilanie, 2 pamięć i ustawienia, 3 firmware, 4 konfiguracja, 5 sprzęt i system (jak 45 Imp Nexus: restart, temperatura), 8 własne kody typu węzła (`E2801`–`E2899`), 9 bezpieczeństwo (`E2901`–`E2949` wspólne, `E2950`–`E2999` własne typu węzła); teksty własnych kodów w tabeli typu węzła, nie w wiadomościach ([kody](codes.md#8-kody-własne-i-rozszerzenia)) |
  | E3xxx | łącze węzeł ↔ Imp Nexus (ImpTalk) | 1 radio i zasięg, 2 dołączanie, 4 polecenia, 9 bezpieczeństwo |
  | E4xxx | sam Imp Nexus | 1 karta SD, 2 pamięć i ustawienia, 3 czas, 4 limity, 5 sprzęt i system |
  | E5xxx | łącze Imp Nexus ↔ serwer (ImpSync) | 1 sieć, 2 TLS i certyfikat, 3 parowanie, 4 protokół, 5 polecenia serwera, 9 bezpieczeństwo |
  | E6xxx | Imp Nexus ↔ sieć lokalna i użytkownik | 1 Wi-Fi, 2 własna sieć Imp Nexus, 3 strona lokalna, 9 bezpieczeństwo (PIN) |
  | E7xxx, E8xxx | zarezerwowane na przyszłe obszary | — |
  | E9xxx | rozszerzenia spoza projektu (własne węzły, serwery) | — |

- `S0001`–`S0999` to rodzaje sukcesu według obszaru (np. `S02xx` węzeł, `S03xx` łącze) i etapy dłuższych
  operacji: np. przy aktualizacji osobny kod dla przesłania i dla instalacji, a kod błędu dopiero przy etapie, który
  się nie udał. Kody dostają numery wtedy, gdy są potrzebne.
- Każdy kod ma w tabeli kodów **wagę**: kody `S` zawsze **info**, kody `E` **ostrzeżenie** albo
  **błąd**. Waga nie zmienia kodu i nie jest przesyłana osobno; serwer bierze ją z tabeli kodów. Kod nieznany
  danemu firmware albo serwerowi ma wagę **błąd**, żeby nowy problem nie został przeoczony.
- **Rodzaj 9 to w każdym obszarze bezpieczeństwo i podejrzane zachowania**: błędny PIN, blokada po
  kilku błędnych PIN-ach, wiadomość ze złym podpisem, powtórzona (nagrana) wiadomość, polecenie spoza listy zgód.
  **Złota zasada:** rodzaj 9 zawsze i wyłącznie oznacza bezpieczeństwo, w każdym obszarze, na Imp Nexus i na
  węzłach, w kodach `E` (błędy i podejrzane zachowania, `Ex9xx`) i `S` (udane działania związane
  z bezpieczeństwem, np. zmiana PIN-u, `S09xx`), także we własnych kodach typów węzłów i w rozszerzeniach
  (`E99xx`). Rodzaje 1–8 nigdy nie oznaczają bezpieczeństwa.

  ```text
  E 3 9 01
    │ │ └── konkretny przypadek
    │ └──── rodzaj 9 = bezpieczeństwo (w każdym obszarze to samo)
    └────── obszar 3 = łącze węzeł ↔ Imp Nexus
  ```

  Kod bezpieczeństwa widać po samej liczbie, także gdy firmware albo serwer nie zna danego kodu (nieznany kod
  rodzaju 9 ma tekst `security alert`); w bazie danych wystarczy `(code / 100) % 10 = 9`. Obszar mówi, gdzie
  to się stało. Kody bezpieczeństwa mają wagę co najmniej **ostrzeżenie** (pojedyncze zdarzenie, np. jeden
  błędny PIN), a powtarzające się albo groźne, np. blokada albo polecenie spoza listy zgód, wagę **błąd**.
  Jak wszystkie kody nie niosą danych: „błędny PIN” bez cyfr, „zły podpis” bez klucza i treści wiadomości.
- Kody `S` i `E` to kody **systemu**. Ostrzeżenia ustawiane przez użytkownika (progi, np. temperatura
  powyżej maksimum) są osobne: to reguły użytkownika z własnymi zdarzeniami
  ([ostrzeżenia](devices.md#ostrzeżenia)).
- Najważniejszy jest **kod**: zawsze jest pokazywany w całości i na początku. Tekst przy kodzie to tylko
  krótka podpowiedź: najwyżej **48 znaków**, ASCII, bez danych urządzenia (`IMPLAB_ERROR_TEXT_MAX`
  w [`errors.h`](../include/implab/errors.h); test sprawdza każdy tekst). Gdzie brakuje miejsca, tekst może zostać
  obcięty, kod nigdy. Pełny opis przyczyny i rozwiązania jest w dokumentacji przy danym kodzie. Nowy kod dostaje
  tekst, który mieści się w limicie, oraz wagę, a opis i zalecenia trafiają do tabeli w dokumentacji.
- Kod nieznany danemu firmware (np. z nowszej wersji) jest pokazywany z opisem swojego rodzaju albo
  obszaru, np. `E1250 sensor reading error`; serwer zapisuje nieznany kod bez interpretacji.
  Konkretne kody: [błędy węzła](devices.md#błędy-węzła), [błędy dołączania](devices.md#błędy-dołączania),
  [wyniki poleceń](devices.md#polecenia-do-węzła). Pełna lista kodów z wagą,
  tekstem i zaleceniami: [specyfikacja kodów](codes.md#7-lista-kodów); w firmware:
  [`include/implab/errors.h`](../include/implab/errors.h).
- Nieznany kod polecenia węzeł odrzuca kodem `E3401` (polecenie nieobsługiwane).

### Szczegóły zdarzeń

Szczegóły zdarzenia to pola `nazwa=wartość` (np. `node=3 repeats=56`). Kod jest w osobnej kolumnie, a nazwa
pola znaczy wszędzie to samo:

| Pole | Znaczenie | Przykład |
|---|---|---|
| `devices=N` | stan: ile jest **teraz** | `wifi_ap_joined devices=2` |
| `count=N` | ile sztuk | `values_lost count=5` |
| `repeats=K` | ile razy to samo **nie** trafiło do zapisu od poprzedniego wpisu | `node_refused E3901 node=3 repeats=56` |

- Zdarzenie, które może przychodzić w kółko, jest zapisywane najwyżej raz na `IMPLAB_EVENT_REPEAT_EVERY_MS`
  (1 h) na źródło (węzeł i kod, urządzenie w sieci). `repeats` znaczy wtedy zawsze „na godzinę” i da się je porównać
  między zdarzeniami. Tak działają `node_refused`, `wifi_ap_joined`, a w węźle `E3103`.
- Nowe zdarzenie używa tych nazw, zamiast tworzyć własne.
### Tryby raportowania

Węzły wysyłają odczyty co zadany czas (`interval`); Imp Nexus może ten czas zmienić poleceniem.

### Błędy i obecność czujników

Nieudany odczyt od razu daje zdarzenie `E1201`, bez ponawiania; czujnik, który nie wystartował, daje `E1101`
i pozostaje niedostępny do restartu.

## Kanały dostępu

| Kanał | Rola |
|---|---|
| **Ekran** Imp Nexus | główny interfejs: wszystkie informacje, ustawienia i operacje, w tym wrażliwe |
| **Lokalna strona WWW** (Wi-Fi) | dodatek: lista plików karty i ich pobieranie po zalogowaniu PIN-em |

Ustawienia i operacje wrażliwe (np. PIN, zapomnienie węzła) są tylko na ekranie Imp Nexus. Szczegóły:
[interfejs Imp Nexus](devices.md#interfejs-użytkownika).

## Tożsamość

- Węzeł ma własny `node_uuid`; w komunikacji z Imp Nexus używa krótkiego `node_id`.
- UUID identyfikuje, ale nie zabezpiecza — tożsamość węzła wobec Imp Nexus potwierdza podpis kluczem pary.

Szczegóły: [UUID węzła](devices.md#uuid-węzła).

## Bezpieczeństwo

- Kod jest publiczny, więc w firmware nie ma wspólnych sekretów — sekrety powstają na urządzeniu.
- W 0.1.0 firmware wgrywa się tylko przez USB.

Szczegóły: [security.md](security.md).

## Firmware

Firmware jest budowany na **Zephyr RTOS**, który zapewnia większość warstwy sprzętowej: sterowniki, system plików,
sieć, kryptografię, BLE i LVGL. Funkcje płytki opisuje devicetree i Kconfig, a nie kod, więc ten sam firmware buduje
się dla różnych płytek. Przenośność, testy i analizę statyczną sprawdza się lokalnie (Twister, analizator GCC).

Zależności pobiera `west` na podstawie manifestu [`west.yml`](../west.yml). Instrukcja przygotowania środowiska,
budowania i wgrywania: [getting-started.md](getting-started.md).

Szczegóły: [firmware.md](firmware.md).

## Struktura repo

```text
ImpLab/
├── west.yml                 # manifest west: dokładna wersja Zephyr i potrzebnych modułów
├── zephyr/module.yml        # repo jako moduł Zephyr (udostępnia lib/ i include/ aplikacjom i testom)
├── app/
│   ├── nexus/               # aplikacja Imp Nexus — składa całość z modułów lib/
│   └── nodes/IL-TH1/        # aplikacja węzła IL-TH1 (folder na rodzinę typu) — składa całość z modułów lib/
├── lib/                     # logika: moduły wspólne dla aplikacji i testów
├── include/implab/          # nagłówki kodu wspólnego
├── ui/                      # ekrany LVGL (dotyk i enkoder)
├── tests/                   # ztest + Twister
├── scripts/                 # skrypty pomocnicze środowiska (np. wybór płytki do wgrania)
├── .vscode/                 # ustawienia, zalecane rozszerzenia i zadania VS Code
└── doc/                     # dokumentacja (lista niżej)
```

Struktura katalogów `app/`, `lib/` i pozostałych powstaje razem z kodem i może się zmieniać.
Zasada podziału (aplikacja składa całość, logika w `lib/`) i lista modułów: [firmware.md](firmware.md#struktura-kodu).

## Dokumenty

Każdy dokument jest po polsku (`nazwa.md`) i po angielsku (`nazwa.en.md`); obie wersje są aktualizowane razem.
Gdy część dokumentu bardzo się rozrośnie, zostanie wydzielona do osobnego pliku.

| Dokument | Zawartość |
|---|---|
| [getting-started.md](getting-started.md) | przygotowanie środowiska, budowanie i wgrywanie krok po kroku |
| [architecture.md](architecture.md) | ten dokument: zasady, elementy systemu, przepływ i model danych, struktura repo, słownik, licencje |
| [devices.md](devices.md) | Imp Nexus (wymagane elementy, interfejs, karta SD), węzły (typy, ImpTalk w Imp Lab, dołączanie, polecenia), ostrzeżenia |
| [hardware.md](hardware.md) | obsługiwany sprzęt i jego podłączenie: płytki, pinout Imp Nexus i węzła, czujnik, RTC |
| [imptalk.md](imptalk.md) | specyfikacja ImpTalk v1 (węzeł ↔ Imp Nexus): wiadomości bajt po bajcie, kryptografia, dołączanie, BLE, wektory testowe |
| [card.md](card.md) | specyfikacja formatu karty SD 1: pliki, pola, CRC, zdarzenia, zgodność, przykładowa karta jako wektory testowe |
| [codes.md](codes.md) | specyfikacja kodów wyników v1: budowa kodu, waga, kod nieznany, pełna lista kodów |
| [communication.md](communication.md) | strona lokalna: endpointy, logowanie, HTTPS |
| [firmware.md](firmware.md) | warstwy, struktura kodu, przenośność, testy i analiza statyczna, aktualizacje, dodawanie płytki |
| [security.md](security.md) | założenia i mechanizmy bezpieczeństwa, zgłaszanie podatności |
| [CHANGELOG.pl.md](CHANGELOG.pl.md) | lista zmian: wpis dla każdego wydania, z wersjami części, protokołów i formatów |

Specyfikacje: [ImpTalk](imptalk.md), [kody](codes.md), [format karty](card.md).

## Słownik

| Termin | Znaczenie |
|---|---|
| **Imp Nexus** | Urządzenie z ekranem dotykowym, kartą SD i Wi-Fi, zasilane z sieci. Zbiera dane z węzłów i własnego czujnika `sys`, przechowuje je na karcie i pokazuje. |
| **Węzeł** (node) | Urządzenie z samymi czujnikami (bez ekranu), które raportuje do Imp Nexus przez BLE (ImpTalk). Nie potrzebuje sieci IP. |
| **Czujnik** | Fizyczny układ pomiarowy podłączony do Imp Nexus lub węzła. |
| **Wielkość** | Mierzona wartość z jednostką, np. `temperature` w `C`. Jeden czujnik może mierzyć kilka wielkości. |
| **`node_uuid`** | Trwały UUID węzła. |
| **`node_id`** | Krótki numer węzła nadawany przez Imp Nexus przy dołączaniu węzła; `0` = sam Imp Nexus. |
| **`hw_id`** | Identyfikator sprzętu odczytany z układu. Używany tylko lokalnie (np. w nazwie urządzenia w sieci). |
| **`seq`** | Rosnący numer odczytu nadawany przez Imp Nexus i zapisywany na karcie; nigdy się nie powtarza. |
| **LMT** | *Last message time*: godzina ostatniej wiadomości węzła (zegar Imp Nexus). |
| **ALM** | *At last message*: wartość z ostatniej wiadomości węzła, nie doliczana przez Imp Nexus między wiadomościami (np. czas pracy węzła). |

## Licencje

- Firmware: **GPL-3.0** (plik `LICENSE`).
- Zephyr RTOS i jego moduły mają własne licencje (głównie Apache-2.0); lista zależności w [`THIRD_PARTY.md`](../THIRD_PARTY.md).
