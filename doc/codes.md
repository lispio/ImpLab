# Kody wyników v1 — specyfikacja

> Kody wyników, błędów i zdarzeń Imp Lab: jeden kod dla jednego wyniku na ekranie Imp Nexus, w logu, w zdarzeniach na
> karcie, w wiadomościach ImpTalk i na serwerze. Specyfikacja ma wystarczyć, żeby inna implementacja (węzeł, serwer,
> narzędzie do karty) rozumiała i pokazywała kody tak samo. Lista kodów w firmware:
> [`include/implab/errors.h`](../include/implab/errors.h); tabele niżej sprawdza z nią
> [`scripts/check-codes.py`](../scripts/check-codes.py). English: [codes.en.md](codes.en.md).

## Spis treści

1. [Budowa kodu](#1-budowa-kodu)
2. [Obszary i rodzaje](#2-obszary-i-rodzaje)
3. [Bezpieczeństwo: rodzaj 9](#3-bezpieczeństwo-rodzaj-9)
4. [Waga](#4-waga)
5. [Tekst kodu](#5-tekst-kodu)
6. [Kod nieznany](#6-kod-nieznany)
7. [Lista kodów](#7-lista-kodów)
8. [Kody własne i rozszerzenia](#8-kody-własne-i-rozszerzenia)
9. [Wersja i zgodność](#9-wersja-i-zgodność)

## 1. Budowa kodu

- Kod to **liczba 0–9999**. W tekście (ekran, log, pliki na karcie) zapisuje się ją jako **literę i 4 cyfry**:
  `S` dla sukcesu (liczba poniżej 1000), `E` dla błędu (od 1000). Litera wynika z liczby, więc w wiadomościach
  (ImpTalk, ImpSync) jest tylko liczba (`u16`): `0` to `S0000`, `3402` to `E3402`.

  ```text
  E 1 2 01                                    S 0 0 00
    │ │ └── przypadek (01)                      │ │ └── przypadek (00 = ogólny)
    │ └──── rodzaj w obszarze (2 = odczyt)      │ └──── rodzaj (0 = wykonane)
    └────── obszar (1 = czujnik)                └────── obszar 0 = sukces
  ```

- Cyfry od lewej: **obszar** (czego dotyczy), **rodzaj** (przyczyna albo rodzaj sukcesu) i dwie cyfry
  **przypadku**. Przypadek `00` to ogólny kod danego rodzaju (`E1200` „jakiś błąd odczytu czujnika”).
- `S0000` (0) znaczy „wykonane” i zarazem „brak błędu”: wynik polecenia, które się udało, zdarzenie bez
  błędu, brak bieżącego błędu czujnika.
- W bazie danych: `code = 0` wykonane, `code < 1000` sukces, `code >= 1000` błąd; obszar `code / 1000`,
  rodzaj `(code / 100) % 10`.
- Kod nie niesie danych. Szczegóły (numer węzła, wartość, liczba prób) są obok kodu, np. w kolumnie `detail`
  zdarzenia ([format karty](card.md)) albo w argumencie wiadomości ImpTalk ([ImpTalk](imptalk.md#65-zdarzenia-typ-5)).
  Danych wrażliwych (PIN, hasło, klucz) nie ma nigdzie: kod mówi „błędny PIN”, nigdy jaki.

## 2. Obszary i rodzaje

| Obszar | Czego dotyczy | Rodzaje |
|---|---|---|
| S0xxx | sukces | rodzaj to obszar, którego sukces dotyczy, jak w błędach: 0 wykonane, 2 węzeł, 3 łącze węzeł ↔ Imp Nexus, 8 własne wyniki typu węzła, 9 bezpieczeństwo; reszta zarezerwowana |
| E1xxx | czujnik | 1 niedostępny, 2 odczyt, 3 kalibracja i ustawienia, 4 progi użytkownika |
| E2xxx | sam węzeł | 1 zasilanie, 2 pamięć i ustawienia, 3 firmware, 4 konfiguracja, 5 sprzęt i system, 8 własne kody typu węzła, 9 bezpieczeństwo |
| E3xxx | łącze węzeł ↔ Imp Nexus (ImpTalk) | 1 radio i zasięg, 2 dołączanie, 4 polecenia, 9 bezpieczeństwo |
| E4xxx | sam Imp Nexus | 1 karta SD, 2 pamięć i ustawienia, 3 czas, 4 limity, 5 sprzęt i system |
| E5xxx | łącze Imp Nexus ↔ serwer (ImpSync) | 1 sieć, 2 TLS i certyfikat, 3 parowanie, 4 protokół, 5 polecenia serwera, 9 bezpieczeństwo |
| E6xxx | Imp Nexus ↔ sieć lokalna i użytkownik | 1 Wi-Fi, 2 własna sieć Imp Nexus, 3 strona lokalna, 9 bezpieczeństwo (PIN) |
| E7xxx, E8xxx | zarezerwowane na przyszłe obszary | — |
| E9xxx | rozszerzenia spoza projektu ([8](#8-kody-własne-i-rozszerzenia)) | dowolne, ale 9 zawsze bezpieczeństwo |

- Rodzaj 5 węzła (sprzęt i system) odpowiada rodzajowi 5 Imp Nexus: restarty mają tę samą końcówkę kodu
  (`E2501` węzeł, `E4501` Imp Nexus: watchdog).
- Rodzaje sukcesu `S0001`–`S0999` służą też etapom dłuższych operacji: np. przy aktualizacji osobny kod dla
  przesłania i dla instalacji, a kod błędu dopiero przy etapie, który się nie udał.
- Kody dostają numery wtedy, gdy są potrzebne. Rodzaj bez kodów w [liście](#7-lista-kodów) jest
  zarezerwowany na swój cel.

## 3. Bezpieczeństwo: rodzaj 9

- **Złota zasada:** rodzaj 9 zawsze i wyłącznie oznacza **bezpieczeństwo**, w każdym obszarze, na Imp Nexus
  i na węzłach, w kodach `E` (błędy i podejrzane zachowania: błędny PIN, blokada, zły podpis, powtórzona
  wiadomość) i `S` (udane działania związane z bezpieczeństwem: ustawienie PIN-u, logowanie, nowy klucz węzła),
  także we własnych kodach typów węzłów i w rozszerzeniach. Rodzaje 1–8 nigdy nie oznaczają bezpieczeństwa.

  ```text
  E 3 9 01
    │ │ └── przypadek
    │ └──── rodzaj 9 = bezpieczeństwo (w każdym obszarze to samo)
    └────── obszar 3 = łącze węzeł ↔ Imp Nexus
  ```

- Kod bezpieczeństwa rozpoznaje się po samej liczbie, także nieznany: `code > 0` i `(code / 100) % 10 = 9`.
  Obszar mówi, gdzie to się stało.
- Imp Nexus zapisuje każde zdarzenie z kodem rodzaju 9 także w **dzienniku bezpieczeństwa** we flash
  ([bezpieczeństwo](security.md)), więc wyjęcie karty go nie usuwa.

## 4. Waga

- Każdy kod ma w [liście](#7-lista-kodów) **wagę**: **info**, **ostrzeżenie** albo **błąd**. Kody `S` mają
  zawsze wagę info, kody `E` ostrzeżenie albo błąd:
  - **ostrzeżenie**: coś odbiega od normy, ale dane są ważne albo stan ustępuje sam (słaby sygnał, ucięte dane przy
    limicie, pojedynczy błędny PIN);
  - **błąd**: dane przepadają albo bez działania użytkownika nic się nie poprawi (brak czujnika, karta nieczytelna,
    nieudane dołączenie).
- Waga nie zmienia kodu i nie jest przesyłana: odbiorca bierze ją z tej listy. **Kod nieznany ma wagę
  błąd**, żeby nowy problem nie został przeoczony.
- Wagi są określone **tylko w tej specyfikacji**: firmware ich nie zna i nie używa, a `check-codes.py`
  sprawdza jedynie, że pasują do litery i są takie same w obu językach. Są dla serwera i innych implementacji.
- Kody bezpieczeństwa (`Ex9xx`) mają wagę co najmniej **ostrzeżenie**; groźne (blokada) **błąd**.

## 5. Tekst kodu

- Najważniejszy jest **kod**: zawsze pokazywany w całości i **na początku**, np. `⚠ E3402 invalid value for
  the node`. Tekst to krótka podpowiedź po angielsku: najwyżej **48 znaków**, ASCII, bez danych urządzenia. Gdzie
  brakuje miejsca, tekst może zostać obcięty, kod nigdy.
- Teksty w [liście](#7-lista-kodów) są dokładnie takie jak w firmware. Inna implementacja może pokazywać
  własne teksty (np. w innym języku), ale kod musi być ten sam.

## 6. Kod nieznany

- Kod, którego dana implementacja nie zna (np. z nowszego firmware'u), jest pokazywany z tekstem swojego
  rodzaju, a gdy rodzaj nie ma tekstu, swojego obszaru. Kod nieznany jest zapisywany bez zmian i bez interpretacji.
  Teksty sprawdzane są po kolei:
  1. rodzaj 9 (bezpieczeństwo): `security done` dla `S09xx`, `security alert` dla `Ex9xx`;
  2. tekst rodzaju z tabeli niżej;
  3. tekst obszaru z tabeli niżej;
  4. `error`.

| Rodzaj | Tekst |
|---|---|
| S02xx | `node result` |
| S03xx | `link result` |
| S08xx | `node-specific result` |
| E11xx | `sensor not available` |
| E12xx | `sensor reading error` |
| E13xx | `sensor settings error` |
| E14xx | `user threshold` |
| E21xx | `node power error` |
| E22xx | `node memory error` |
| E23xx | `node firmware error` |
| E24xx | `node configuration error` |
| E25xx | `node system error` |
| E28xx | `node-specific error` |
| E31xx | `node not reached` |
| E32xx | `joining error` |
| E34xx | `node command error` |
| E41xx | `SD card error` |
| E42xx | `nexus memory error` |
| E43xx | `nexus time error` |
| E44xx | `nexus limit reached` |
| E45xx | `nexus system error` |
| E61xx | `Wi-Fi error` |

| Obszar | Tekst |
|---|---|
| S0xxx | `done` |
| E1xxx | `sensor error` |
| E2xxx | `node error` |
| E3xxx | `node link error` |
| E4xxx | `nexus error` |
| E5xxx | `server link error` |
| E6xxx | `local network error` |
| E9xxx | `extension error` |

Przykład: `E1250` (nieznany) to `E1250 sensor reading error`, `E2950` to `E2950 security alert`, `E7001` to
`E7001 error`.

## 7. Lista kodów

Kolumna *Gdzie* mówi, kto zgłasza kod: Imp Nexus albo węzeł (wtedy kod przychodzi w wiadomości ImpTalk). Zdarzenia na
karcie z tymi kodami: [format karty](card.md#7-zdarzenia).

### 7.1 Sukces (S)

| Kod | Waga | Tekst | Gdzie | Znaczenie |
|---|---|---|---|---|
| S0000 | info | `done` | M, W | wykonane; brak błędu |
| S0201 | info | `node started` | W | zwykły start węzła (zasilanie, przycisk, program); argument: przyczyna startu |
| S0301 | info | `node link report` | W | raport łącza węzła: RSSI w obie strony, wiadomości wysłane i bez odpowiedzi |
| S0901 | info | `PIN set` | M | PIN ustawiony albo zmieniony (nigdy cyfry) |
| S0902 | info | `PIN removed` | M | PIN usunięty |
| S0903 | info | `logged in` | M | logowanie na stronę lokalną |
| S0904 | info | `new certificate` | M | nowy klucz i certyfikat strony lokalnej (nowy odcisk) |
| S0905 | info | `node joined` | M | węzeł dołączył: nowy klucz pary |
| S0906 | info | `node removed` | M | węzeł zapomniany: jego klucz usunięty |

### 7.2 Czujnik (E1)

| Kod | Waga | Tekst | Gdzie | Znaczenie | Co zrobić |
|---|---|---|---|---|---|
| E1101 | błąd | `no sensor` | węzeł | czujnik nie uruchomił się przy starcie; trwa do restartu | sprawdź podłączenie czujnika i zrestartuj urządzenie |
| E1201 | błąd | `read error` | węzeł | czujnik przestał odpowiadać albo wysłał uszkodzone dane; ustępuje sam | gdy trwa, sprawdź przewody i zasilanie czujnika |
| E1202 | błąd | `out of range` | węzeł | wartość poza zakresem czujnika | sprawdź warunki pracy czujnika; gdy niemożliwe, wymień czujnik |
| E1401 | ostrzeżenie | `above the maximum set` | Imp Nexus | odczyt powyżej maksimum ustawionego przez użytkownika | zgodnie z celem progu |
| E1402 | ostrzeżenie | `below the minimum set` | Imp Nexus | odczyt poniżej minimum ustawionego przez użytkownika | zgodnie z celem progu |

### 7.3 Węzeł (E2)

| Kod | Waga | Tekst | Gdzie | Znaczenie | Co zrobić |
|---|---|---|---|---|---|
| E2101 | ostrzeżenie | `battery low` | węzeł | bateria węzła słaba (IL-TH1 jest zasilany z sieci i go nie wysyła); wartości są dalej ważne | wymień albo naładuj baterię |
| E2201 | błąd | `node could not save the setting` | węzeł | węzeł nie zapisał ustawienia we flash | spróbuj ponownie; gdy się powtarza, zapisz log węzła i zgłoś problem |
| E2202 | ostrzeżenie | `node memory low` | węzeł | wolna pamięć RAM węzła wyraźnie poniżej zwykłej (wyciek?); początek i koniec | zapisz log węzła i zgłoś problem; restart węzła pomaga doraźnie |
| E2501 | błąd | `node restart by the watchdog` | węzeł | węzeł zrestartował się przez watchdog: firmware się zawiesił | zapisz log węzła i zgłoś problem |
| E2502 | błąd | `node restart after a fault` | węzeł | węzeł zrestartował się po awarii firmware'u | zapisz log węzła i zgłoś problem |
| E2503 | ostrzeżenie | `node restart on low voltage` | węzeł | węzeł zrestartował się przy za niskim napięciu zasilania | sprawdź zasilacz, przewód albo baterię |
| E2504 | ostrzeżenie | `node too hot` | węzeł | układ węzła powyżej bezpiecznej temperatury; początek i koniec; argument: temperatura | przenieś węzeł w chłodniejsze miejsce |

### 7.4 Łącze węzeł ↔ Imp Nexus (E3)

| Kod | Waga | Tekst | Gdzie | Znaczenie | Co zrobić |
|---|---|---|---|---|---|
| E3101 | błąd | `node not reached, move it closer and try again` | Imp Nexus | brak połączenia z węzłem albo zerwane w trakcie (dołączanie, polecenie bez odpowiedzi po 10 próbach) | przysuń węzeł, sprawdź zasilanie, spróbuj ponownie |
| E3102 | błąd | `node silent` | Imp Nexus | brak wiadomości od węzła dłużej niż jego czas ciszy: dane nie przychodzą | sprawdź zasilanie i zasięg węzła |
| E3103 | ostrzeżenie | `node readings not acknowledged` | węzeł | 3 kolejne wiadomości węzła bez odpowiedzi Imp Nexus; kod czeka w kolejce węzła i dochodzi, gdy łącze znów działa, najwyżej raz na godzinę | sprawdź zasięg i zakłócenia; gdy się powtarza, zgłoś problem |
| E3201 | błąd | `node firmware not supported, update the node` | Imp Nexus | węzeł nie ma usługi ImpTalk tej wersji | wgraj na węzeł firmware zgodny z Imp Nexus |
| E3202 | błąd | `node sent invalid join data, update the node` | Imp Nexus | dane dołączenia niepełne, z innym `node_uuid` niż w prośbie albo z błędną listą wielkości | wgraj aktualny firmware; przy własnym węźle sprawdź listę wielkości |
| E3203 | błąd | `node did not take the nexus answer, try again` | Imp Nexus | węzeł nie przyjął odpowiedzi Imp Nexus (klucz i `node_id`) | spróbuj ponownie; jeśli węzeł jest na liście bez odczytów, zapomnij go i dołącz ponownie |
| E3401 | błąd | `command not supported by the node` | węzeł | węzeł nie zna polecenia (starszy firmware) | wgraj na węzeł firmware zgodny z Imp Nexus |
| E3402 | błąd | `invalid value for the node` | węzeł | węzeł nie przyjął wartości polecenia (np. odstęp poza zakresem) | wyślij poprawną wartość |
| E3403 | ostrzeżenie | `replaced by a newer command` | Imp Nexus | przed odpowiedzią węzła nowsze polecenie zajęło miejsce tego | nic; liczy się nowsze polecenie |
| E3901 | ostrzeżenie | `bad signature from a node` | Imp Nexus | wiadomość ze znacznikiem pary i złym podpisem: zmieniona, uszkodzona albo podrobiona | jednorazowo zwykle zakłócenie; powtarzające się: ktoś w zasięgu podszywa się pod węzeł |
| E3902 | ostrzeżenie | `replayed message from a node` | Imp Nexus | poprawnie podpisana wiadomość starsza niż ostatnia przyjęta: nagrana i odtworzona | ktoś w zasięgu odtwarza nagrane wiadomości; sprawdź otoczenie |

### 7.5 Imp Nexus (E4)

| Kod | Waga | Tekst | Gdzie | Znaczenie | Co zrobić |
|---|---|---|---|---|---|
| E4000 | błąd | `nexus error, try again` | Imp Nexus | błąd Imp Nexus bez własnego kodu (np. przy tworzeniu kluczy) | spróbuj ponownie; gdy się powtarza, zrestartuj Imp Nexus |
| E4101 | błąd | `card cannot be written` | Imp Nexus | karta jest w gnieździe, ale nie da się na niej pisać (np. zużyta karta tylko do odczytu); Imp Nexus jej nie używa do wyjęcia, odczyty czekają w RAM | wyjmij i włóż kartę; gdy się powtarza, skopiuj dane w komputerze i wymień kartę |
| E4102 | błąd | `card not readable` | Imp Nexus | karta bez systemu plików FAT32 (np. exFAT, GPT) albo nie wystartowała poprawnie | włóż kartę ponownie; sprawdź ją w komputerze (FAT32), nie formatuj karty z danymi |
| E4103 | błąd | `card of a newer format, not written` | Imp Nexus | karta w nowszym albo nieznanym formacie ([format karty](card.md#3-formattxt-i-numer-formatu)); nic nie jest zapisywane | włóż inną kartę albo wgraj nowszy firmware; dane na karcie zostają nietknięte |
| E4104 | ostrzeżenie | `data at 80 % of the limit` | Imp Nexus | dane zajmują 80% limitu | wyeksportuj dane albo przygotuj większą kartę |
| E4105 | błąd | `data at 90 % of the limit` | Imp Nexus | dane zajmują 90% limitu; wkrótce najstarsze zostaną usunięte | wyeksportuj dane |
| E4106 | ostrzeżenie | `oldest data deleted at the limit` | Imp Nexus | przy limicie albo przy braku wolnej rezerwy usunięto najstarszy plik doby (`.CSV` albo `.SUM`) | wyeksportuj dane, jeśli mają zostać |
| E4107 | błąd | `values lost without a card` | Imp Nexus | kolejka w RAM była pełna bez karty: najstarsze pomiary przepadły | włóż kartę |
| E4201 | błąd | `nexus could not save, try again` | Imp Nexus | Imp Nexus nie zapisał ustawienia albo węzła we flash (ekran pokazuje kod na dole) | spróbuj ponownie; gdy się powtarza, zapisz log Imp Nexus i zgłoś problem |
| E4202 | ostrzeżenie | `settings of a newer firmware` | Imp Nexus | ustawienia zapisał nowszy firmware (na Imp Nexus jest starszy); Imp Nexus działa dalej | wgraj nowszy firmware albo sprawdź ustawienia |
| E4401 | błąd | `no room for more nodes, forget one first` | Imp Nexus | Imp Nexus ma już najwięcej węzłów | zapomnij nieużywany węzeł |
| E4501 | błąd | `restart by the watchdog` | Imp Nexus | Imp Nexus zrestartował się przez watchdog: firmware się zawiesił | zapisz log Imp Nexus i zgłoś problem |
| E4502 | błąd | `restart after a fault` | Imp Nexus | Imp Nexus zrestartował się po awarii firmware'u | zapisz log Imp Nexus i zgłoś problem |
| E4503 | ostrzeżenie | `restart on low voltage` | Imp Nexus | Imp Nexus zrestartował się przy za niskim napięciu zasilania | sprawdź zasilacz i przewód |

### 7.6 Sieć lokalna i użytkownik (E6)

| Kod | Waga | Tekst | Gdzie | Znaczenie | Co zrobić |
|---|---|---|---|---|---|
| E6101 | błąd | `wrong Wi-Fi password` | Imp Nexus | sieć Wi-Fi odrzuciła hasło | wpisz hasło ponownie |
| E6102 | błąd | `Wi-Fi network not found` | Imp Nexus | sieci Wi-Fi nie ma w zasięgu | sprawdź nazwę sieci i odległość od routera |
| E6103 | błąd | `no IP address` | Imp Nexus | połączono, ale nie dostano adresu IP (DHCP) | sprawdź router (DHCP, limit urządzeń) |
| E6104 | błąd | `Wi-Fi connection failed` | Imp Nexus | połączenie nie udało się z innej przyczyny | spróbuj ponownie; zapisz log Imp Nexus, gdy się powtarza |
| E6105 | ostrzeżenie | `Wi-Fi connection lost` | Imp Nexus | połączenie Wi-Fi zerwane; Imp Nexus łączy się ponownie | gdy się powtarza, sprawdź zasięg |
| E6901 | ostrzeżenie | `wrong PIN` | Imp Nexus | błędny PIN na ekranie albo na stronie lokalnej (nigdy cyfry) | jednorazowo pomyłka; powtarzające się: ktoś próbuje zgadnąć PIN |
| E6902 | błąd | `PIN locked after wrong attempts, wait` | Imp Nexus | po kilku błędnych PIN-ach kolejne próby czekają | odczekaj; gdy to nie Ty, sprawdź, kto ma dostęp do Imp Nexus |
| E6903 | ostrzeżenie | `another device refused, page in use` | Imp Nexus | strona lokalna jest w użyciu, inne urządzenie dostało odmowę | wyloguj się na pierwszym urządzeniu; gdy to nie Ty, sprawdź sieć |
| E6904 | ostrzeżenie | `local page open without a PIN` | Imp Nexus | strona lokalna włączona bez PIN-u: otwarta dla całej sieci | ustaw PIN |

## 8. Kody własne i rozszerzenia

- **Własne kody typu węzła:** `S0801`–`S0899` (wyniki), `E2801`–`E2899` (błędy) i `E2950`–`E2999`
  (bezpieczeństwo). Znaczą coś tylko dla danego typu węzła ([kod typu](imptalk.md#5-dołączanie)); ten sam numer
  w innym typie może znaczyć co innego. Wspólne kody bezpieczeństwa węzła to `E2901`–`E2949`.
- **Teksty własnych kodów są poza węzłem**, jak teksty kodów projektu: autor typu węzła publikuje tabelę
  jego kodów (kod, waga, tekst, znaczenie, co zrobić, w układzie [listy](#7-lista-kodów)) w dokumentacji typu.
  Węzeł przesyła tylko numer. Najważniejszy jest kod, a tekst w tabeli łatwo poprawić bez zmiany firmware'u
  i protokołu.
- Imp Nexus pokazuje własny kod z tekstem rodzaju (`node-specific result`, `node-specific error`,
  `security alert`) i zapisuje go bez zmian. Serwer albo narzędzie może wziąć tekst z tabeli typu węzła (typ jest
  w `NODES.CSV`, [format karty](card.md)).
- **Rozszerzenia spoza projektu** (własne węzły i serwery, które nie chcą czekać na numer w projekcie) używają
  obszaru `E9xxx`. Rodzaj 9 (`E99xx`) także tam oznacza bezpieczeństwo. Imp Lab nie nadaje kodów `E9xxx`.
- Kod potrzebny w projekcie Imp Lab dostaje numer w swoim obszarze i rodzaju, wpis w
  [`errors.h`](../include/implab/errors.h) i wiersz w tej liście (w obu językach) w tym samym commicie.

## 9. Wersja i zgodność

- Kody nie mają osobnego numeru wersji: ta lista należy do ImpTalk v1 i formatu karty 1.
- **Kod raz nadany nie zmienia znaczenia** i nie jest używany ponownie dla czegoś innego, także po wycofaniu.
  Tekst i waga mogą zostać poprawione, jeśli znaczenie zostaje.
- Nowy kod to zgodne rozszerzenie (wersja **minor**, [zasady wersji](architecture.md#wersje-firmwareu-protokołu-i-wydania)):
  starsza implementacja pokazuje go z tekstem rodzaju albo obszaru ([6](#6-kod-nieznany)) i wagą błąd.
- Odbiorca nie odrzuca wiadomości ani linii z kodem, którego nie zna.
