# Imp Lab — urządzenia

*[English version](devices.en.md)*

> Część [architektury](architecture.md).

## Imp Nexus

Imp Nexus to urządzenie z kartą SD, zasilane z sieci, z ekranem albo bez ([warianty](#warianty)). Zbiera dane z
[węzłów](#węzły) i z własnego czujnika `sys` (stan układu), przechowuje je i pokazuje.

### Warianty

Funkcje zależą od wariantu, nie od płytki. Które warianty da się zbudować na której płytce, mówi tabela
[płytek](hardware.md#płytki); build: [firmware](firmware.md#dodatki-firmwareu).

| Funkcja | Z ekranem | Bez ekranu |
|---|---|---|
| Ekran dotykowy | ✓ | — |
| Strona lokalna i własna sieć Wi-Fi | dodatek `web.conf`; strona włączana na ekranie ([strona lokalna](#strona-lokalna)) | ✓, strona zawsze włączona |
| Ustawienia na stronie: Wi-Fi, PIN, data, czas, strefa, nazwa | z `web.conf` | ✓ |
| *Info* i *Logs* na stronie ([logi](#logi)) | z `web.conf` | ✓ |
| Węzły na stronie: kafelki *Home* oraz ekran i *Node info* każdego węzła, tylko do odczytu ([strona lokalna](#strona-lokalna)) | z `web.conf` | ✓ |
| Dodawanie węzła na stronie (*Add node*, [dołączanie węzła](#dołączanie-węzła)) | z `web.conf` (i na ekranie) | ✓ |
| Zmiana nazwy i zapominanie węzła na stronie (*Rename*, *Forget* w widoku węzła) | z `web.conf` (i na ekranie) | ✓ |
| Interwał raportów i ping węzła na stronie (*Node settings* w widoku węzła) | z `web.conf` (i na ekranie) | ✓ |
| Ostrzeżenia węzła na stronie (*Warnings* w widoku węzła) | z `web.conf` (i na ekranie) | ✓ |
| Kolejność węzłów na stronie (*◀ Earlier*, *Later ▶* w widoku węzła) | z `web.conf` (i na ekranie) | ✓ |
| Lista *Warnings* na stronie (*⚠ n* w nagłówku) i *⚠ Set time* | z `web.conf` (i na ekranie) | ✓ |
| Historia węzła na stronie (*History* w widoku węzła, [historia węzła](#historia-węzła)) | z `web.conf` (i na ekranie) | ✓ |
| Wykresy węzła na stronie (*Chart* w widoku węzła, [wykresy](#wykresy)) | z `web.conf` (i na ekranie) | ✓ |
| Na razie tylko na ekranie: sieć wybrana ze skanu, *New certificate* | na ekranie | jeszcze nie: tylko na ekranie, którego tu nie ma |
| Pierwsza konfiguracja | na ekranie | tryb konfiguracji: BOOT 5 s ([pierwsza konfiguracja](#pierwsza-konfiguracja)) |
| Zapomniany PIN | tylko `west flash --erase` (usuwa wszystkie ustawienia) | tryb konfiguracji |
| Odcisk certyfikatu strony | na ekranie i w logu | w logu |
| Karta SD (wymagana) | czytnik na module ekranu | osobny moduł czytnika na SPI |
| Dioda stanu | miga w pracy | miga w pracy; świeci przy wciśniętym BOOT; wzór trybu konfiguracji |
| Zegar RTC | opcjonalny moduł, jeszcze niesprawdzony na sprzęcie ([RTC](hardware.md#zegar-rtc)) | tak samo |

Co da się ustawić na ekranie, ma być też na stronie, tymi samymi funkcjami i z tymi samymi zdarzeniami. Tabela mówi,
co z tego już jest.

### Sprzęt

Pierwsza płytka (XIAO ESP32-C6) sama nie ma ekranu ani karty SD — dołącza się je zewnętrznie.

#### Wymagane i opcjonalne elementy

| Element | Status | Uwagi |
|---|---|---|
| Zasilanie | **z sieci** | |
| Ekran | **wymagany** | główny interfejs użytkownika ([interfejs](#interfejs-użytkownika)) |
| Sterowanie ekranem | **wymagane**: dotyk (enkoder obrotowy z przyciskiem przez grupy fokusu LVGL, niesprawdzony na sprzęcie) | |
| Karta SD | **wymagana** | surowe dane są zawsze zapisywane na karcie ([przechowywanie](#przechowywanie-danych-na-karcie-sd)) |
| BLE | **wymagany** | łącze z węzłami ([ImpTalk](imptalk.md)) |
| RTC | opcjonalny | bez RTC czas z SNTP albo ustawiony ręcznie; odczyty przed ustawieniem czasu oznaczone jako „czas niepewny” |

Moduł ekranu, jego podłączenie i przydział pinów: [sprzęt, Imp Nexus](hardware.md#imp-nexus).

#### Weryfikacja na sprzęcie

Pomiary i testy na kilku egzemplarzach XIAO ESP32-C6:
- jednoczesna praca Wi-Fi i BLE (jedno radio): ✓ (BLE Imp Nexus–węzeł niżej),
- LVGL + TLS + BLE w 512 KB RAM bez PSRAM — z samym ekranem (etap 1): RAM statycznie ok. 25% (124 KB), pamięć LVGL
  max ok. 10 KB z 16 KB, CPU w spoczynku ok. 5%. **Pełny Imp Nexus na sucho (etap 2, tylko kompilacja: ekran, karta SD,
  Wi-Fi, TLS, BLE, mDNS): RAM statycznie 410 KB z 497 KB (82,5%)** po dopasowaniu pul (LVGL 16 KB, bufor rysowania 5%
  ekranu, kod biblioteki Wi-Fi we flash, mniej buforów sieci). Rezerwy sterowników: BLE 50 KB, Wi-Fi 51 KB (od etapu
  węzłów zamiast nich sterta jądra 80 KB z pomiaru, niżej).
  Pomiar TLS w trakcie pracy (etap 7, `https://impcauldron.com/` za Cloudflare, TLS 1.3, łańcuch ECDSA
  P-256/P-384): nawiązanie połączenia 2,6 s, najwyższe zajęcie sterty mbedTLS 35,7 KB, przy otwartym połączeniu
  31,1 KB; serwer wysyła rekordy 16 KB i nie zgadza się na mniejsze. Bilans pełnego Imp Nexus po dopasowaniu (sterta TLS
  44 KB, bufor odbioru 16 KB): **RAM statyczny 85,0%, obraz 84% slotu**,
- rozmiar obrazu wobec dwóch slotów aktualizacji w 4 MB flash — **pełny Imp Nexus na sucho: 1427 KB przy slocie 1792 KB
  (79%)**,
- ekran i karta SD na wspólnej magistrali SPI — ✓ działa. Rysowanie jest wstrzymywane tylko na czas startu karty,
  a odczyty i zapisy idą równolegle z ekranem (0–57 ms),
- przydział pinów (wyżej): ✓,
- BLE Imp Nexus–węzeł (etap węzłów, dwa XIAO ESP32-C6 obok siebie, extended advertising 1M): ✓ RSSI −62…−70 dBm,
  0 zgubionych wiadomości przez ponad 10 min, z Wi-Fi włączonym i wyłączonym, dwa węzły naraz. Przełącznik anteny
  XIAO trzeba ustawić samemu ([wnioski](firmware.md#wnioski-z-testów-na-sprzęcie)). Test 15 h (Imp Nexus, dwa węzły, Wi-Fi, SNTP,
  polecenia do węzłów): bez przerw w łączności i bez utraconych wartości; sterta ogólna stała (brak wycieku); sterta
  jądra (sterowniki Wi-Fi i BLE) zajęta najwyżej 61–66 KB, także przy dołączaniu węzła i ponownym łączeniu Wi-Fi.
  Sterta jądra ustawiona na 80 KB zamiast sumy rezerw sterowników 105,7 KB. Pełny budżet Imp Nexus z BLE:
  **RAM statyczny 83,6%, obraz 86% slotu**. Po funkcjach etapu 8 (wykresy, historia, kolejność węzłów) i optymalizacji
  (stosy z pomiaru, wspólne bufory, mniej LVGL): **RAM statyczny 84,0%, obraz 82% slotu** (firmware 1373 KB). Po kroku
  W3 (własna sieć, strona jako dodatek): **bez strony RAM statyczny 72,8%; ze stroną i własną siecią 87,6%, obraz 82%
  slotu**.

### Interfejs użytkownika

#### Kanały dostępu

| Kanał | Rola | Specyfikacja |
|---|---|---|
| **Ekran** Imp Nexus | główny interfejs: wszystkie informacje, ustawienia i operacje, w tym wrażliwe | — |
| **Lokalna strona WWW** (Wi-Fi) | dodatek: lista plików karty i ich pobieranie po zalogowaniu PIN-em ([strona lokalna](#strona-lokalna)) | [endpointy](communication.md#endpointy), publiczne |

#### Dotyk i enkoder

- Rodzaj sterowania wynika z devicetree, a nie z kodu:
  - dotyk — węzeł `zephyr,lvgl-pointer-input` wskazujący kontroler dotyku,
  - enkoder — węzeł `zephyr,lvgl-encoder-input` wskazujący enkoder (np. `gpio-qdec`) i przycisk.
- Elementy ekranów są w domyślnej grupie fokusu LVGL, więc interfejs działa też z enkoderem; enkoder nie jest
  sprawdzony na sprzęcie.
- Wpisywanie tekstu przy dotyku: własna klawiatura ekranowa ze stronami `abc` / `ABC` / `1#`. Każdy klawisz
  wpisuje jeden znak, także gdy jest przytrzymany. Klawisze mają ok. 48 px wysokości, bo pełny alfabet w 56 px nie
  mieści się na ekranie 320 px.
  - Nazwy: tylko znaki dozwolone w nazwie (litery, cyfry, spacja, `_ - .`).
  - Hasła: wszystkie drukowalne znaki ASCII na dwóch stronach symboli (`1#`, `#+=`). Tekst jest zakryty, a przycisk
    oka go pokazuje.

  Cyfry (data i czas, PIN) wpisuje się na klawiaturze numerycznej.

#### Ekran główny

- Ekran główny to **pulpit kafelków** 3 × 2 (149 × 120 px): kafelek Imp Nexus, kafelki wszystkich węzłów
  (węzły offline ustawione przez użytkownika bez kafelka), a przy większej liczbie węzłów
  kafelek **All nodes**. Ekran *All nodes* pokazuje wszystkie węzły po 5 na stronie, a szósty kafelek przełącza
  strony. Pamięć ekranu nie rośnie z liczbą węzłów.
- Kafelek węzła: nazwa, wiek danych i odstęp nadawania węzła (`7/10 s`); pierwsza wielkość dużą czcionką, druga mniejszą; pod nimi **LMT**
  (*last message time*), czyli godzina ostatniej wiadomości (`LMT 16:05:12`, z innego dnia `LMT 11-22 16:05`),
  i dopóki węzeł nie milczy, czas nieprzerwanego kontaktu z Imp Nexus, liczony co sekundę (`up 3d 04:12:09`). Licznik
  zaczyna od zera po ciszy węzła, restarcie węzła albo restarcie Imp Nexus, więc od razu widać przerwy w łączności.
  Na ekranie węzła ta sama wartość to *Connected for*, a wiersz *Uptime* to czas pracy węzła od jego startu
  z dopiskiem **ALM** (*at last message*: wartość z ostatniej wiadomości, nie doliczana przez Imp Nexus; jej spadek
  oznacza restart węzła). Węzeł jest **spóźniony** (milczy) po N brakujących wiadomościach (domyślnie 2),
  czyli po N × odstęp + 1 s (dopóki Imp Nexus nie zna odstępu: `CONFIG_IMPLAB_NODES_ACTIVE_S`, domyślnie 60 s): kafelek
  jest wtedy szary z ostrzeżeniem i czasem ciszy (`⚠ 25 s`), a w zdarzeniach są `node_silent` i `node_back`. Węzeł
  z błędem czujnika jest **czerwony** i pokazuje kod oraz opis (`E1201`, `read error`); węzeł z ostrzeżeniem
  ([ostrzeżenia](#ostrzeżenia)) jest **pomarańczowy** z krótkim opisem (`⚠ Temp >`). Kolejność ważności: błąd,
  ostrzeżenie, cisza, OK. Na pasku stanu ikona `⚠ n` z liczbą ostrzeżeń, błędów i węzłów bez danych otwiera ekran
  *Warnings* ze wszystkimi aktywnymi ostrzeżeniami wszystkich węzłów (po 7 na stronę).
- Dotknięcie kafelka otwiera **szczegóły węzła**: nazwa w pasku górnym; odczyty w tabeli z czytelnymi nazwami
  i jednostkami; bieżący błąd na czerwono i bieżące ostrzeżenia na pomarańczowo w pełnym brzmieniu
  (`Temperature > max 25.0 °C, now 25.31 °C, since 12:30:01`); ostatnie zakończone ostrzeżenie i ostatni błąd od startu
  Imp Nexus (*Last warning*, *Last error*; w RAM tylko ostatnie, pełna historia na karcie); czas ostatnich danych i RSSI; ikony **i** (*Node info*), wykres (*Chart*,
  [wykresy](#wykresy)), lista (*History*, [historia węzła](#historia-węzła)), ⚙ (*Node settings*: odstęp nadawania,
  ping, ostrzeżenia), ✎ (zmiana nazwy) i 🗑 (zapomnienie, dwa dotknięcia). Oglądanie nie
  wymaga PIN-u, zmiany tak. *Node info*: nazwa, **kod typu z opisem** i **firmware (z buildem, gdy węzeł go
  wysyła, np. `0.0.1 (0123456789ab-dirty)`), płytka, łącze i zasilanie** (z informacji o węźle; do pierwszego startu
  węzła po tej zmianie „not known yet”), `node_id`, pełny `node_uuid`, czujniki z typem (np. `AHT10 (i2c0-38)`)
  i wielkościami z miejscami po przecinku, RSSI i liczba wiadomości od startu Imp Nexus, status z ostatniej odpowiedzi
  węzła (wersja firmware, czas pracy, odstęp, zasilanie), odstęp i wszystkie ustawione ostrzeżenia z wartościami.
- **Kolejność kafelków jest stała i ustawiana przez użytkownika**, a nie zależna od świeżości odczytów, więc
  każda informacja jest zawsze w tym samym miejscu. Kolejność ustawia się w *Settings → Nodes*
  ([ustawienia](#ustawienia-i-pin)), a obowiązuje na Home, w *All nodes*, w *Warnings* i w *Settings → Nodes*. Nowy
  węzeł trafia na koniec. Kolejność jest zapisana we flash (`implab/nodes/order`). Kafelek z ostrzeżeniem wyróżnia
  ikona, tekst i kolor.
- Węzły **offline** nie mają kafelka; lista „All nodes” pokazuje wszystkie węzły z ostatnim odczytem i jego
  czasem.
- Pasek stanu na górze każdego ekranu: godzina z sekundami i data (`HH:MM:SS  YYYY-MM-DD`), karta SD (sama
  ikona, gdy karta działa; przy zajętości limitu od 80% dochodzi procent na pomarańczowo, od 90% na czerwono; tekst
  przy problemie: *No SD*, *Reinsert SD*, *SD error*), na lewo od niej Wi-Fi (brak ikony, gdy Wi-Fi jest wyłączone;
  szara, gdy Imp Nexus się łączy; normalna po połączeniu; przekreślona na czerwono przy problemie);
  ikona Bluetooth z liczbą aktywnych węzłów (ukryta bez węzłów; „aktywne/wszystkie” na pomarańczowo, gdy część
  milczy; na czerwono, gdy żaden nie nadaje albo któryś ma błąd); przycisk ustawień zawsze w tym samym miejscu. Na
  ekranach, z których *Back* nie prowadzi na ekran główny, obok *Back* jest przycisk ⌂. **Ostrzeżenia ogólne** (np. *Set time*, gdy czas nie jest ustawiony) są w pasku stanu, a nie
  nad kafelkami — siatka kafelków nigdy się nie przesuwa.
- Zasady czytelności: wartości odczytów w kafelkach 36 px (w szczegółach większe), przyciski co najmniej ok. 56 px wysokości, godzina 24h, data
  ISO, jednostka zawsze przy wartości, ostrzeżenia ikoną + tekstem + kolorem.
- Układ ekranu jest oddzielony od logiki: dane (stan węzłów, ostrzeżenia, odczyty) dostarczają moduły w `lib/`,
  a `ui/` tylko je pokazuje. Inny ekran (np. e-ink 8") dostaje własny układ bez zmian w logice.

#### Wykresy

- Ikona wykresu na ekranie węzła otwiera wykres **jednej wielkości naraz**: `[Temp | Hum | MCU]  [1 h | 24 h |
  7 d]`. Przy więcej niż 3 wielkościach przyciski są w dwóch wierszach. Wybór wielkości i zakresu zostaje zapamiętany,
  dopóki oglądany jest ten sam węzeł. Czas pracy (*uptime*) nie ma wykresu, bo to licznik, a nie pomiar.
- Na wykresie:
  - linia średniej w kolorze rodzaju pomiaru;
  - jaśniejsze linie minimum i maksimum;
  - pomarańczowe linie progów ostrzeżenia, gdy są ustawione;
  - skala w rogach;
  - pod wykresem przedział czasu oraz minimum, średnia i maksimum z całego przedziału.

  Kolory ustawia się w Kconfig jako `0xRRGGBB` (`CONFIG_IMPLAB_UI_CHART_COLOR_TEMPERATURE`, `_HUMIDITY`, `_MCU`,
  `_PRESSURE`, `_OTHER`, `_THRESHOLD`).
- Punkty wykresu:
  - **1 h**: 60 punktów po 1 min, z pliku danych (każda wartość); odczytywany ponownie co minutę;
  - **24 h**: 96 punktów po 15 min, z [podsumowań](#pliki-na-karcie) `.SUM`;
  - **7 d**: 168 punktów po 1 h, z podsumowań `.SUM`.

  Przy 24 h i 7 d trwające 15 min pochodzą z pliku danych, a dzień bez pliku `.SUM` (np. usuniętego) z jego
  pliku danych, co trwa dłużej.
- **Przerwy w danych są widoczne**: punkt bez wartości przerywa linię, bez łączenia przez przerwę. Przerwa
  krótsza niż jeden punkt nie przerywa linii (punkt ma wtedy mniej wartości). Punkt bez sąsiadów jest pokazany jako
  kropka.
- To **przegląd**. Dokładne wykresy i wykresy kilku wielkości naraz powstają z plików danych na komputerze.
- Karta jest czytana w wątku karty, a ekran w tym czasie działa (*Reading the card...*). Bez karty ekran
  pokazuje *No card*, a bez ustawionego czasu *Set the time first*.
- Na stronie lokalnej *Chart* w widoku węzła pokazuje ten sam wykres: te same wielkości, zakresy, punkty, min, avg
  i max (`GET /local/v1/node/chart`). Imp Nexus czyta kartę jak dla ekranu i wysyła punkty, a rysuje je przeglądarka
  (domyślne kolory ekranu), więc Imp Nexus nie potrzebuje bufora obrazu. 1 h jest czytany ponownie co minutę,
  24 h i 7 d na żądanie.

#### Historia węzła

- Ikona listy na ekranie węzła otwiera jego historię z karty (`EVENTS.CSV`), od najnowszych wpisów: błędy
  czujnika, ostrzeżenia, brak danych i offline jako okresy z początkiem, końcem i czasem trwania.

  ```text
  [<] [ All | Warnings | Errors ] [>]
  Temperature > max, value 25.31
    11-25 10:05:00 - 10:12:30 (7 min 30 s)
  ```

- Filtr *All* (domyślny), *Warnings* (ostrzeżenia i brak danych), *Errors* (błędy czujnika). Na stronie są
  4 okresy; `<` pokazuje starsze, `>` wraca do najnowszych.
- Dopiski przy okresie:
  - *still on*: okres trwa;
  - *Imp Nexus restarted*: okres przerwał restart Imp Nexus;
  - *another error*: inny błąd zastąpił poprzedni.
- Bez karty ekran mówi, że historia jest na karcie. W RAM jest tylko ostatnie ostrzeżenie i ostatni błąd
  węzła.
- Na stronie lokalnej *History* w widoku węzła pokazuje to samo: te same filtry, teksty i 4 okresy na stronie,
  *◀ Older* i *Newest ▶* (`GET /local/v1/node/history`). Jest czytana na żądanie, nie co 2 s, bo karta jest wolna.

#### Data i czas

- Zegar liczy czas w **UTC**. Ekran i pliki na karcie pokazują **czas lokalny z przesunięciem od UTC**
  (ISO 8601), np. `2026-11-23T16:00:00+01:00`. W pliku jest więc ta sama godzina co na ekranie, a przesunięcie czyni
  zapis jednoznacznym także w godzinie, która powtarza się przy zmianie na czas zimowy:
  `2026-10-25T02:30:00+02:00`, a godzinę później `2026-10-25T02:30:00+01:00`.
- Strefa czasowa: *Settings → Time zone*.
  - Przesunięcie od UTC zmienia się przyciskami − / + o godzinę, do tego minuty :00 / :30 / :45 (np. Indie +05:30,
    Nepal +05:45, Nowa Fundlandia −03:30). Zakres od −12:00 do +14:00.
  - Reguła czasu letniego:
    - *None*,
    - *EU*: +1 h od 01:00 UTC w ostatnią niedzielę marca do ostatniej niedzieli października,
    - *US*: +1 h od 02:00 czasu lokalnego w drugą niedzielę marca do pierwszej niedzieli listopada.

    Zmiana czasu następuje automatycznie.
  - Wartość domyślna pochodzi z Kconfig (`CONFIG_IMPLAB_CLOCK_UTC_OFFSET`, `CONFIG_IMPLAB_CLOCK_DST`), domyślnie
    UTC+0, *None*.
- Ręcznie: *Settings → Date & time* albo *Set time* w pasku stanu. Czas lokalny wpisuje się **co do minuty**
  na klawiaturze numerycznej, jak w drukarce: cyfry wypełniają kolejno `YYYY-MM-DD HH:MM`, a separatory wstawiają się
  same. `⌫` kasuje ostatnią cyfrę, `C` czyści całość. *Save* jest aktywny tylko przy pełnej i poprawnej dacie; przy
  niepoprawnej (np. 2025-02-29) widać *Invalid date*. Ekran pokazuje strefę, np. *Local time, UTC+01:00 EU*.
- Po *Save* sekundy startują od 00. Naciśnięcie *Save* w pełnej minucie zegara wzorcowego (np. telefonu) daje
  dokładność ok. 1 s. Z dwóch możliwych chwil w godzinie, która się powtarza, wybierana jest pierwsza (czas letni).
- Na stronie lokalnej: *Settings → Edit → Time* ([strona lokalna](#strona-lokalna)):
  - *Use this device's time* bierze czas telefonu albo PC co do sekundy, w chwili *Save*;
  - *Type the time* to czas lokalny Imp Nexus co do minuty (sekundy od 00), w strefie zapisanej razem z nim;
  - strefa (od UTC−12:00 do UTC+14:00, minuty :00, :30, :45) i reguła czasu letniego, jak na ekranie;
  - zdarzenie `time_set by=web ip=… uptime=N`.
- Automatycznie (SNTP): przy połączeniu z Wi-Fi Imp Nexus ustawia zegar z `pool.ntp.org`
  (`CONFIG_IMPLAB_WIFI_SNTP_SERVER`). Synchronizacja następuje po połączeniu, a potem co 6 h. Po nieudanej próbie
  następna jest po 30 s, potem coraz rzadziej, maksymalnie co 5 min. Zdarzenia:
  - `time_set by=sntp uptime=N`, gdy zegar nie był ustawiony; czas od startu pozwala później przypisać odczyty z
    flagą `U`,
  - `time_set by=sntp diff_s=N`, gdy zegar przesunął się o co najmniej 2 s.
- Bez RTC i bez Wi-Fi czas ginie po utracie zasilania. Pasek stanu pokazuje wtedy *Set time*, a odczyty mają
  flagę `U` i czas od `2000-01-01` bez przesunięcia. Z modułem RTC czas jest odtwarzany przy starcie.

#### Logi

- *Settings → Device → Logs*: `[<] [Events | Log | Security] [>]`.
  - Z kartą każda strona *Events* i *Log* jest czytana z karty ([pliki](#pliki-na-karcie)): *Events* po 10 zdarzeń
    z datą, *Log* po 6 wierszy (`LOG0.LOG`, potem starsze `LOG1.LOG`…).
  - `<` pokazuje starsze wpisy, `>` wraca do najnowszych.
  - Najnowsza strona jest czytana ponownie co 5 s.
  - Bez karty *Events* i *Log* pokazują ostatnie wpisy z RAM.
  - *Security*: dziennik bezpieczeństwa z flasha Imp Nexus ([bezpieczeństwo](security.md#mechanizmy-na-urządzeniu)),
    czyli zdarzenia audytowe i kody bezpieczeństwa, które są też w *Events*, ale zostają, gdy ktoś zabierze kartę:
    `Kept #116-#243 (128 newest)`, a pod spodem po 10 wpisów od najnowszego, z numerem, datą, nazwą zdarzenia
    i szczegółami, np. `#243  12-01 14:05:12  pin_wrong E6901 attempt=1 by=web ip=192.168.0.23`. Brakujący
    numer oznacza wpis, który nie powstał albo został usunięty (np. po wymazaniu flasha).
  - *Logs* jest tylko do odczytu i nie wymaga PIN-u.
- *Settings → Info* pokazuje stan karty: pojemność, wolne miejsce, dane wobec limitu, następny `seq` oraz
  wartości czekające w kolejce i utracone.
- Na stronie lokalnej (*Settings*, pod podsumowaniem; z PIN-em po zalogowaniu, w trybie konfiguracji nie ma):
  - *Info* jak na ekranie: nazwa, firmware, czas pracy, karta (pojemność, wolne miejsce, dane wobec limitu, następny
    `seq`), kolejka i utracone wartości; **bez `hw_id`**: to identyfikator płytki z jej adresu MAC, a strona bez
    PIN-u pokazuje wszystko każdemu w sieci;
  - *Logs*: *Events* i *Log* to ostatnie wpisy z RAM, od najnowszych, z linkiem do całego pliku na karcie
    (`EVENTS.CSV`, `LOG/LOG0.LOG`); *Security* to dziennik bezpieczeństwa z flasha po 5 wpisów, *Older* i *Newest*
    jak `<` i `>` na ekranie;
  - czytane ponownie co 2 s, tylko gdy przeglądarka pokazuje stronę (w ukrytej karcie nie ma żadnych żądań, więc sesja
    strony w tle kończy się sama), i przyciskiem *Refresh*.

#### Ustawienia i PIN

- *Settings*: grupy jako kafelki po 3 w rzędzie (6 mieści się bez przewijania): *Time*, *Nodes*,
  *Network*, *Device* i *Security*. Każdy kafelek ma krótkie podsumowanie, np. `3, 2 active` albo `PIN set`, i jest
  **pomarańczowy**, gdy coś wymaga uwagi: czas nieustawiony, ostrzeżenie albo błąd węzła, problem z Wi-Fi, brak
  PIN-u. Grupy mają takie same kafelki, każdy z bieżącą wartością:
  - *Time*: *Date & time*, *Time zone*;
  - *Network*: *Wi-Fi*, *Web page* (pomarańczowy, gdy strona jest włączona bez PIN-u);
  - *Device*: *Name* (nazwa Imp Nexus, wpisywana do kolumny `node_name`), *Logs*, *Info*;
  - *Security*: *PIN*. Historia zabezpieczeń jest w *Logs → Security*.

  Nowa grupa albo pozycja to kolejny kafelek. Ustawienia są zapisywane we flash (podsystem `settings`, ZMS
  w partycji `storage`) tylko przy zmianie. Każda zmiana daje zdarzenie `setting_changed setting=…` z samą nazwą
  ustawienia, bez wartości. Gdy zapis we flash się nie uda, ekran pokazuje na dole
  `⚠ E4201 nexus could not save, try again`.
- Ustawienia mają numer formatu (`implab/format`), zapisywany przy pierwszym starcie, z tą samą zasadą zmiany
  numeru co karta. Po powrocie do starszego firmware'u, gdy ustawienia zapisał nowszy, Imp Nexus działa dalej: zna i używa
  większości ustawień, a nieznane pomija. Lista *Warnings* pokazuje wtedy *Settings from a newer firmware* (dotknięcie
  otwiera *Info* z wersją firmware'u), a przy starcie pojawia się zdarzenie `settings_newer format=N`.
- PIN jest opcjonalny i domyślnie nie jest ustawiony; wtedy kafelek *Security* na *Settings* jest pomarańczowy z *⚠ PIN not set*. Ma 4–8 cyfr.
  - Chroni zmiany: daty i czasu, strefy, Wi-Fi, nazwy, węzłów (dodawanie, nazwa, ostrzeżenia, kolejność, zapomnienie)
    i samego PIN-u. *Logs* i *Info* działają bez PIN-u.
  - Po podaniu PIN-u ustawienia są odblokowane do powrotu na ekran główny albo przez 2 min bez dotyku.
  - Po każdych 3 błędach następna próba czeka 30 s, potem dwa razy dłużej, maksymalnie 1 h. Reset tego nie kasuje.
  - Każdy błędny PIN to zdarzenie `pin_wrong E6901 attempt=N`, a blokada `pin_locked E6902 wait=S`
    (S w sekundach); przez stronę lokalną z `by=web ip=…`. Oba mają kody bezpieczeństwa i trafiają też do
    dziennika bezpieczeństwa we flashu ([bezpieczeństwo](security.md#mechanizmy-na-urządzeniu)).

    | Kod | Waga | Tekst | Kiedy |
    |---|---|---|---|
    | E6901 | ostrzeżenie | wrong PIN | błędny PIN na ekranie albo na stronie lokalnej |
    | E6902 | błąd | PIN locked after wrong attempts, wait | po 3 błędach kolejne próby czekają (30 s, potem dwa razy dłużej, do 1 h) |
  - Zapomniany PIN: z ekranem tylko skasowanie flash przez USB (`west flash --erase`), co usuwa wszystkie
    ustawienia; bez ekranu tryb konfiguracji ([pierwsza konfiguracja](#pierwsza-konfiguracja)).
- *Settings → Nodes*: węzły jako kafelki na tych samych miejscach co w *All nodes*, po 5 na stronie.
  - Górny wiersz `[<] Page 1/2 [+] [>]`: strony, a `+` dodaje węzeł.
  - **Dotknięcie** kafelka otwiera ekran węzła.
  - **Przytrzymanie** (ok. 0,4 s) włącza przesuwanie: kafelek dostaje niebieskie tło, a kafelek za ostatnim węzłem
    strony pokazuje *Move <nazwa>* i `◀ ▶ ✓`.
    - `◀ ▶` przesuwają węzeł o jedno miejsce; przy przejściu na inną stronę ekran przechodzi za węzłem.
    - Dotknięcie innego kafelka przesuwa ten kafelek.
    - `✓` albo wyjście z ekranu kończy przesuwanie.
  - Zmiana kolejności wymaga PIN-u, gdy jest ustawiony.

#### Wi-Fi

- *Settings → Network → Wi-Fi* (chronione PIN-em): tryb *Off | Client | Own network* (*Own network* tylko
  w firmware z dodatkiem `web.conf`, bez niego *Off | Client*; [strona lokalna](#strona-lokalna)), a pod nim to, co do
  niego należy. Stany: *Connecting…*, *Connected, 192.168.x.x*, *Own network, 192.168.4.1, 1 joined*, *⚠ Wrong password*,
  *⚠ Network not found*, *⚠ No IP address*, *⚠ Connection lost*. W trybie własnej sieci pasek stanu pokazuje ikonę Wi-Fi
  z napisem *AP*.
- *Off*: brak połączenia, prób łączenia i skanowania, więc przez Wi-Fi nic nie jest wysyłane. BLE działa
  dalej. Sterownik ESP32 uruchamia jednak Wi-Fi przy starcie płytki, bo jest to potrzebne do współpracy z BLE, i nie da
  się go zatrzymać. Firmware całkowicie bez Wi-Fi to build z `CONFIG_WIFI=n`. Domyślnie Wi-Fi jest wyłączone.
- Sieć wybiera się z listy po skanowaniu, które działa tylko przy włączonym Wi-Fi.
  - Lista: do 8 sieci, najsilniejsze na górze, każda nazwa raz.
  - Obsługiwane: sieci otwarte, WPA2-Personal i tryb mieszany WPA2/WPA3 (Imp Nexus łączy się wtedy przez WPA2), tylko
    2,4 GHz, jedna zapamiętana sieć.
  - Sieci **tylko WPA3** są na liście wyszarzone z *WPA3 only: not supported* i nie da się ich wybrać: sterownik ESP32
    łączy się z nimi tylko z `CONFIG_ESP32_WIFI_ENABLE_WPA3_SAE`, a ta opcja jest wyłączona
    (`CONFIG_IMPLAB_WIFI_WPA3_ONLY`). Sieć zapisana przez inny firmware daje problem *Wi-Fi failed* (`E6104`) bez próby
    połączenia.
  - Hasło: 8–63 znaki.
  - Adres IP pochodzi z DHCP.
- Po błędzie albo utracie połączenia ponowna próba następuje po 15 s, potem co dwa razy dłużej, maksymalnie
  co 5 min. Zdarzenia: `wifi_connected ip=…`, `wifi_lost`, `wifi_failed` z kodem `E6101`–`E6104` (przyczyna).
  Nigdy nie zawierają hasła ani nazwy sieci.
- *Forget network* (dwa dotknięcia) usuwa zapamiętaną sieć i hasło i rozłącza; zdarzenie
  `setting_changed setting=wifi_network`, bez nazwy sieci.
- *Own network*, czyli własna sieć Imp Nexus do użytku bez routera (dodatek, patrz [strona lokalna](#strona-lokalna)):
  - przełączenie wymaga drugiego dotknięcia, bo Imp Nexus opuszcza sieć, do której był podłączony;
  - nazwa sieci jak nazwa Imp Nexus (`implab-xxxx`), WPA2-Personal, kanał 6 (`CONFIG_IMPLAB_WIFI_AP_CHANNEL`), tylko
    2,4 GHz;
  - hasło: 12 losowych znaków bez łatwych do pomylenia (`0 O o 1 l I`), tworzone przy pierwszym włączeniu i zapamiętywane
    we flashu. Ekran Wi-Fi je pokazuje, bo jest za PIN-em. Nigdy nie trafia do logów ani zdarzeń;
  - *New password* (dwa dotknięcia): nowe hasło, a dołączone urządzenia muszą dołączyć ponownie;
  - adres Imp Nexus `192.168.4.1`, urządzenia dostają adresy od `192.168.4.10` (DHCP), najwyżej 5 naraz (limit
    sterownika);
  - strona lokalna pod `https://192.168.4.1/`; telefon może pokazać „brak internetu”, wtedy trzeba wybrać „pozostań
    połączony”;
  - sieć jest **zamknięta**: Imp Nexus nie ma w niej internetu, niczego nie przekazuje dalej i nie ogłasza bramy (DHCP bez
    opcji router). Komputer z internetem z kabla zostaje więc przy nim, a do Imp Nexus idzie tylko ruch do
    `192.168.4.x`. Wyjątki: sieć z kabla w tej samej podsieci `192.168.4.x` i VPN kierujący cały ruch przez tunel
    (blokuje sieć lokalną);
  - jeśli strona ładuje się bez końca, a telefon ma włączone dane komórkowe, trzeba je **wyłączyć** na czas
    korzystania ze strony. Sieć Imp Nexus nie ma internetu, więc telefon wysyła ruch przez sieć komórkową, gdzie adresu
    `192.168.4.1` nie ma. Połączenie nie dochodzi wtedy do Imp Nexus, choć telefon jest w jego sieci (test na płytce
    2026-12-02, Android). Dla Imp Nexus w pełni offline to też dobra praktyka
    ([bezpieczeństwo](security.md#dobre-praktyki));
  - sprawdzone (2026-12-02): Android z danymi komórkowymi (trzeba je wyłączyć), komputer z internetem z kabla
    (działa bez zmian, internet zostaje). Inne systemy telefonów (inne wersje Androida, iOS) jeszcze niesprawdzone;
  - w tym czasie Imp Nexus nie jest klientem innej sieci i nie skanuje: radio ma jeden interfejs, przełączany między
    trybami;
  - zdarzenia: `wifi_ap_started`, `wifi_ap_joined devices=N`, `wifi_ap_left devices=N`, zawsze tylko liczba urządzeń, nigdy
    ich adres MAC;
  - `wifi_ap_joined` (zdarzenie audytowe) najwyżej raz na godzinę na urządzenie, jak `node_refused` na węzeł.
    Urządzenie, które wraca w ciągu godziny, jest liczone, ale jego dołączenie i odejście nie są zapisywane. Następny
    wpis po godzinie ma `repeats=K`, czyli liczbę pominiętych dołączeń, np. `wifi_ap_joined devices=2 repeats=74`. Bez
    tego urządzenie dołączające w kółko (test na płytce 2026-12-02: co 48 s, bez adresu) wypychałoby inne wpisy z
    dziennika bezpieczeństwa. `devices=N` zawsze podaje aktualną liczbę urządzeń ([szczegóły zdarzeń](architecture.md#szczegóły-zdarzeń)). Adresy MAC służą do tego tylko w RAM
    i znikają po wyłączeniu sieci.
- Firmware bez własnej sieci ma tylko *Off | Client*. Tryb *Own network* zapamiętany przez inny firmware oznacza
  *Off* (w logu `own network not in this firmware`).

#### Strona lokalna

- Strona i własna sieć to **dodatek firmware'u** (`app/nexus/web.conf`), domyślnie poza buildem na XIAO
  ESP32-C6. Kosztują około 30 KB RAM-u statycznego i 210 KB flasha (TLS, serwer HTTPS, serwer DHCP, mDNS, bufory
  sieci), a w pracy mbedTLS bierze do ok. 36 KB ze sterty libc, a pliki z
  karty szybciej skopiować czytnikiem. Bez dodatku nie ma kafelka *Web page* ani trybu *Own network*. Budowanie:
  w VS Code zadanie **Build**, pozycja *Imp Nexus + web page and own network (web.conf)*; polecenie:
  [firmware: dodatki](firmware.md#dodatki-firmwareu).
- *Settings → Network → Web page* (chronione PIN-em):
  - przełącznik;
  - adresy strony: `https://192.168.x.x/` i `https://implab-xxxx.local/`, we własnej sieci `https://192.168.4.1/`,
    albo stan *Off*, *On, waiting for Wi-Fi*, *⚠ Not started*;
  - kto używa strony: *In use from 192.168.x.x for 3 min* albo *Not in use*;
  - odcisk SHA-256 certyfikatu w 2 liniach;
  - przyciski *End session* (wylogowuje urządzenie, które używa strony) i *New certificate* (dwa dotknięcia).
- Strona jest domyślnie wyłączona; w Imp Nexus bez ekranu zawsze włączona
  ([firmware](firmware.md#dodatki-firmwareu)). Gdy Wi-Fi jest wyłączone, nie da się jej otworzyć.
- Na stronie widoki ekranu; przycisk w nagłówku (*Settings* / *Home*) przełącza między *Home* a *Settings*. Po
  zalogowaniu (albo bez PIN-u) otwiera się *Home*, w trybie konfiguracji jest tylko *Settings*. *Home*, węzeł i to, co
  pokazuje *Settings*, oraz *Add node* są czytane ponownie co 2 s, tylko gdy przeglądarka pokazuje stronę (połączenie
  zostaje otwarte między żądaniami, więc uzgadnianie TLS się nie powtarza). Imp Nexus obsługuje jedno połączenie
  naraz (`CONFIG_HTTP_SERVER_MAX_CLIENTS=1`). Po odświeżeniu strony w przeglądarce (F5) stare połączenie może je
  zajmować, aż Imp Nexus je zamknie (po 10 s bez żądań), więc kafelki węzłów i lista plików mogą przez kilka sekund
  być puste i wracają same. Tak to wygląda na XIAO ESP32-C6 (2026-12-08); na innej płytce może być inaczej albo wcale:
  - **Home**: kafelki węzłów jak na ekranie ([ekran główny](#ekran-główny)), w kolejności ekranu, każdy węzeł (wyłączony
    szary z *offline*): nazwa i jak dawno przyszły dane, dwie pierwsze wielkości, *LMT* oraz *up* albo krótkie
    ostrzeżenie; czerwony z błędem, pomarańczowy z ostrzeżeniem progowym, szary, gdy milczy. Kafelek otwiera swój węzeł:
    to, co pokazuje ekran węzła (odczyty z nazwami i jednostkami, błąd, aktywne ostrzeżenia, ostatnie zakończone
    ostrzeżenie i błąd, ostatnie dane z RSSI, kontakt bez przerwy) i jego *Node info* (typ, firmware, `node_id`,
    `node_uuid`, czujniki, ustawione ostrzeżenia, łącze, status, interwał). Tytuł podaje miejsce węzła w kolejności (*Cellar (2 of 3)*). W prawym górnym rogu widoku węzła przyciski
    *◀ Earlier* i *Later ▶* (o jedno miejsce w kolejności *Home* i *Settings → Nodes*), *Rename* (nazwa według zasad
    ekranu) i *Forget* ([dołączanie węzła](#dołączanie-węzła)), jak ✎ i 🗑 na ekranie. W prawym górnym rogu sekcji przycisk *Add node* ([dołączanie węzła](#dołączanie-węzła)). Pod kafelkami lista plików karty z rozmiarami (`EVENTS.CSV`, `NODES.CSV`, `FORMAT.TXT`, `LOG/`, a w `DATA/<rok>/` pliki
    `.CSV` i `.SUM`) i pobieranie każdego pliku; dzisiejszy plik kończy się na ostatniej pełnej linii z chwili
    rozpoczęcia pobierania;
  - **Settings**: najpierw tylko to, co ustawione (*Wi-Fi*: tryb i sieć, *PIN*: *Set* albo *None* z ostrzeżeniem,
    *Time*: zegar Imp Nexus ze strefą albo *⚠ Not set*, *Name*), i przycisk *Edit*; pod tym *Info* i *Logs*, tylko do
    odczytu ([logi](#logi)). *Edit* otwiera jeden formularz z sekcjami *Wi-Fi*, *PIN*, *Device* (nazwa) i *Time* i
    przyciskami *Save* i *Cancel* na dole;
    *Save* zapisuje wszystko naraz, jedno niepoprawne pole i nic nie jest zapisane (komunikat mówi które). Po *Save*
    albo *Cancel* strona wraca do tego, co ustawione. W trybie konfiguracji formularz jest od razu, zamiast *Cancel*
    jest *Finish*;
    - to, co już zapisane, strona pokazuje jako stan z przyciskami, a pola do wpisania dopiero po *Change …*; *Cancel*
      wraca do zapisanego i czyści wpisane pola. Gdy nic nie jest zapisane, pola są widoczne od razu (bez *Cancel*);
    - *Wi-Fi*: tryb (*Off*, *Joins a network*, *Own network*), a pod nim część wybranego trybu, widoczna od razu po
      wyborze:
      - *Joins a network*: *Network: …* z przyciskami *Change network* (nazwa i hasło sieci wpisane ręcznie) i
        *Forget the network* (sieć znika przy zapisie);
      - *Own network*: nazwa własnej sieci i *Password is set.* z przyciskiem *Change password* (hasło wpisane przez
        użytkownika, 8–63 znaki). *Own network* wymaga ustawionego hasła;
    - *PIN*: *PIN is set.* z przyciskami *Change PIN* (nowy PIN dwa razy) i *Remove PIN* (pole *Remove the PIN* przy
      opisie skutków, które trzeba zaznaczyć). Bez PIN-u sekcja ostrzega i pokazuje *No PIN.* z przyciskiem *Set PIN*;
      w trybie konfiguracji zamiast tego od razu pola nowego PIN-u i pole *I keep Imp Nexus without a PIN on purpose*
      (niczego nie zapisuje, to decyzja wymagana przed *Finish*). Po zmianie PIN-u loguje się nowym PIN-em;
    - przed zapisem jedno pytanie ze wszystkimi skutkami: strona może stracić połączenie (zmiana trybu Wi-Fi albo sieci),
      bez Wi-Fi strony nie da się otworzyć (bez ekranu: otworzy ją tylko tryb konfiguracji,
      [pierwsza konfiguracja](#pierwsza-konfiguracja)), po zmianie PIN-u trzeba się zalogować;
    - przy każdym polu hasła i PIN-u przycisk *Show* pokazuje wpisany tekst (*Hide* chowa). Imp Nexus nigdy nie odsyła
      haseł: hasło własnej sieci trzeba zapisać;
  - wersja firmware pod tytułem, widoczna dopiero po zalogowaniu.
- Logowanie PIN-em Imp Nexus, z tą samą blokadą po błędnych próbach co na ekranie.
- Jedna sesja naraz:
  - inne urządzenie dostaje *The page is in use by another device*;
  - urządzenie z tym samym adresem IP (np. po zamknięciu przeglądarki) może zalogować się ponownie i przejmuje sesję;
  - sesja kończy się po *Log out*, po *End session* na Imp Nexus, po 10 min bez zapytań
    (`CONFIG_IMPLAB_WEB_SESSION_IDLE_S`) albo po zmianie PIN-u.
- Bez PIN-u strona jest otwarta dla każdego w tej sieci:
  - włączenie wymaga drugiego dotknięcia po ostrzeżeniu;
  - lista Warnings pokazuje wtedy *Web page without PIN* (dotknięcie otwiera ekran *Web page*);
  - strona ma ostrzegający baner.
- Tylko HTTPS na porcie 443 (`CONFIG_IMPLAB_WEB_PORT`), z HTTP/1.1, jedno połączenie naraz. Nazwa
  `implab-xxxx.local` działa przez mDNS. Na Androidzie przeglądarki często jej nie rozpoznają, wtedy zostaje adres IP.
- Certyfikat:
  - Imp Nexus tworzy klucz ECDSA P-256 i certyfikat self-signed przy pierwszym włączeniu strony; na XIAO ESP32-C6
    trwa to ok. 0,4 s, a ekran pokazuje wtedy *Making the certificate…*;
  - `CN=implab-xxxx` (ta sama nazwa co w sieci), ważny w latach 2026–2099.
- Przy pierwszym wejściu przeglądarka ostrzega o certyfikacie. Porównaj odcisk w szczegółach certyfikatu z
  odciskiem na ekranie Imp Nexus, a dopiero potem dodaj wyjątek. *New certificate* daje nowy odcisk i przeglądarka
  ostrzega od nowa (zdarzenie `web_certificate`).
- Odcisk jest też w logu przy każdym starcie strony (nie jest tajny: przeglądarka pokazuje go każdemu), zaraz po
  `local page on, port 443`: `certificate SHA-256 AB:CD:… (compare it with the one the browser shows)`. Bez ekranu
  to jedyne miejsce, gdzie go widać: płytka przez USB i `familiar board monitor`. Bez komputera z kablem zostaje
  ostrzeżenie przeglądarki i decyzja użytkownika.

#### Pierwsza konfiguracja

Na ekranie: strefa czasowa i czas (albo Wi-Fi z SNTP), PIN, nazwa Imp Nexus. Do lokalnej strony (dodatek) loguje
się PIN-em Imp Nexus.

Bez ekranu ([wersja bez ekranu](firmware.md#dodatki-firmwareu)) służy do tego **tryb konfiguracji**:

- Przytrzymaj BOOT przez 5 s w dowolnej chwili po starcie. Nie podczas resetu: wtedy ESP32 przechodzi w tryb
  wgrywania firmware'u. Póki BOOT jest wciśnięty, dioda świeci; w logu `BOOT pressed: hold it 5 s for the setup
  mode`, a po puszczeniu przed czasem `BOOT released, nothing changed`.
- Imp Nexus uruchamia otwartą sieć `implab-xxxx-setup` (bez hasła) i stronę `https://192.168.4.1/` na 10 minut
  (`CONFIG_IMPLAB_SETUP_MINUTES`). Zapisane ustawienia Wi-Fi zostają, dopóki czegoś nie zapiszesz. Nazwa jest inna niż
  własnej sieci (`implab-xxxx`, z hasłem), więc PC i telefon zapamiętują je osobno i nie mylą sieci otwartej z
  siecią z hasłem.
- Strona działa bez logowania i pokazuje tylko ustawienia: tryb Wi-Fi, sieć do połączenia, hasło własnej sieci,
  PIN (ustawienie albo usunięcie) oraz czas i strefę (bez internetu płytka nie ma skąd wziąć czasu). Tak wraca się też do Imp Nexus po zapomnianym PIN-ie. Plików karty w tym trybie
  nie ma.
- Zapisy nie przerywają otwartej sieci, więc strona nie traci połączenia. Po *Save* strona przypomina o *Finish*
  (pod *Save*). *Finish* kończy tryb: otwarta sieć
  znika, Wi-Fi startuje według ustawień (strona podaje, gdzie jej teraz szukać), a do własnej sieci trzeba dołączyć
  na nowo, z hasłem; wymaga decyzji o PIN-ie: ustawionego PIN-u albo zaznaczonego *I keep Imp Nexus without a PIN on
  purpose*. Po 10 minutach tryb kończy się sam; restart też go kończy (tryb nie jest zapisywany).
- Dioda: w trybie konfiguracji dwa krótkie błyski i przerwa co sekundę; w zwykłej pracy 1 s świeci, 1 s nie.
- Gdy przy starcie Wi-Fi jest wyłączone, log podpowiada `Wi-Fi off: hold BOOT 5 s for the setup mode`.
- Zdarzenia `setup_started by=boot` i `setup_ended reason=saved` albo `reason=timeout`, także w dzienniku
  bezpieczeństwa ([bezpieczeństwo](security.md)).

### Przechowywanie danych na karcie SD

#### Zapis

- Surowe dane są **zawsze** zapisywane na karcie SD.
- Jeden wiersz CSV to jedna wartość. Wszystkie wartości jednego pomiaru mają ten sam `seq`. Do pliku trafiają
  odczyty z wielu czujników i węzłów, a każdy czujnik może mieć inną liczbę wartości:

  ```text
  seq,time,flags,node,node_name,sensor,quantity,value,crc
  1042,2026-11-23T16:00:00+01:00,,0,Imp Nexus,sys,mcu_temperature,41.3,8f18e623
  1042,2026-11-23T16:00:00+01:00,,0,Imp Nexus,sys,uptime,3600,0592d641
  1043,2000-01-01T00:00:10,U,0,Imp Nexus,sys,uptime,10,876edd0c
  ```

  - `time`: czas lokalny pomiaru co do sekundy, z przesunięciem od UTC ([data i czas](#data-i-czas)). Przesunięcia
    nie ma przy czasie niepewnym (`U`). Pliki dzienne nazywane są według daty lokalnej.
  - `flags`: `U` oznacza czas niepewny (zegar jeszcze nie ustawiony, odliczany od 2000-01-01).
  - `node`: `node_id`, gdzie 0 to Imp Nexus.
  - `node_name`: nazwa węzła w chwili zapisu. Nazwy mają do 20 znaków: litery i cyfry ASCII, spacja, `_ - .`.
    Nazwa nie może zaczynać się od `= + - @`, żeby arkusz nie potraktował jej jak formuły.
  - `quantity`: nazwa wielkości.
  - `value`: liczba w jednostkach metrycznych/SI ([format karty](card.md)).
  - `crc`: CRC-32 wiersza do przecinka przed nią, zgodne z zlib, więc można je sprawdzić w każdym języku.
- Pliki CSV są zgodne ze standardem CSV (RFC 4180), więc otwierają się tak samo w Windows, Linuksie i macOS:
  - przecinek jako separator i linia nagłówka;
  - tylko znaki ASCII, bez cudzysłowów, bo nazwy i szczegóły zdarzeń nie mogą zawierać przecinków;
  - kropka dziesiętna i czas w ISO 8601;
  - linie kończą się CRLF (`\r\n`). Linie z samym LF (plik zmieniony w edytorze) są czytane tak samo.

  Excel z polskimi ustawieniami otwiera plik CSV podwójnym kliknięciem ze średnikiem jako separatorem, więc wszystko
  ląduje w jednej kolumnie. Plik trzeba wtedy zaimportować przez *Dane → Z pliku tekstowego/CSV*, z separatorem
  przecinek. LibreOffice pyta o separator przy otwieraniu.
- Odczyty z czasem niepewnym trafiają do pliku swojej daty, czyli do folderu `2000`. Każdy start (zdarzenie
  `boot` z przyczyną resetu) i każde ustawienie czasu (`time_set` z czasem od startu) są zapisywane, więc takie dane da
  się później ręcznie przypisać do właściwej daty.
- Zapis i synchronizacja z kartą odbywają się co 5 s (`CONFIG_IMPLAB_STORAGE_SYNC_INTERVAL_S`). Pomiary czekają
  w kolejce RAM o pojemności 64 wartości (`CONFIG_IMPLAB_STORAGE_QUEUE_VALUES`). Bez karty kolejka się zapełnia, a potem
  znikają najstarsze całe pomiary: licznik utraconych wartości rośnie i pojawia się zdarzenie `values_lost`.
- Każdy odczyt zapisany na karcie ma **czas pomiaru z dokładnością do 1 s** (`ts`); niektóre
  węzły mogą przez pewien czas przesyłać dane co kilka sekund. Odczyty z tej samej sekundy rozróżnia `seq`. Format
  rekordu pozwala później dodać milisekundy.
- Odporność na utratę zasilania (system plików FAT jej nie zapewnia):
  - przy otwarciu pliku obcinane jest wszystko po ostatnim pełnym wierszu (ucięty wiersz albo zera),
  - następny `seq` jest wyliczany z ostatniego poprawnego wiersza,
  - `CURRENT.TXT` (z własną sumą CRC) wskazuje bieżący plik i jest zapisywany przed pierwszym wierszem nowego pliku.
    Bez poprawnego wskaźnika przeglądane są wszystkie pliki.

  Ten sam `seq` nigdy nie trafia do dwóch pomiarów.
- Imp Nexus zapisuje co 10 min (`CONFIG_IMPLAB_SYSMON_INTERVAL_S`) własny stan jako odczyty czujnika `sys`:
  - `mcu_temperature`: temperatura układu,
  - `uptime`,
  - `heap_free`: wolna sterta; spadek przez dni oznacza wyciek,
  - `heap_peak`: najwięcej zajętej sterty od startu,
  - `kheap_free`, `kheap_peak`: to samo dla sterty jądra (sterowniki Wi-Fi i Bluetooth),
  - `lvgl_peak`: najwięcej zajętej pamięci ekranu (pula LVGL) od startu,
  - `sd_free_mb`.
- Format plików na karcie jest udokumentowany, żeby dane dało się odczytać po wyjęciu karty w komputerze.
- Dane (historia odczytów, dzienniki) są na karcie od początku i wczytywane **partiami, tylko gdy są
  potrzebne**; w RAM nie ma pełnej historii. Elementy niezbędne do działania (podstawowe ekrany, czcionki) i pliki
  lokalnej strony zostają we flash: karta może być wyjęta, a jej zawartość może podmienić każdy z fizycznym dostępem.
- Karta **nigdy nie jest formatowana automatycznie.** Zephyr domyślnie formatuje kartę, gdy nie uda się jej
  zamontować (`CONFIG_FS_FATFS_MOUNT_MKFS`); ta opcja jest zawsze wyłączona.
- Obsługiwana karta: **FAT32 z tablicą partycji MBR** albo FAT32 bez tablicy partycji. GPT i exFAT nie są
  obsługiwane (−19 przy montowaniu).
- Wyjęcie i włożenie karty w czasie pracy jest wykrywane. Moduł nie ma pinu wykrywania karty, więc obecność jest
  sprawdzana co 5 s: odczyt sektora przy zamontowanej karcie, a bez karty krótka sonda (CMD0 + CMD8, ok. 20 ms). Karta
  startuje dopiero po dwóch udanych sondach z rzędu, a więc nie w trakcie wkładania. Jeśli karta nie ma FAT albo
  zgłasza złą pojemność, ekran pokazuje *Reinsert SD*. Karta nie jest formatowana.
- Karta, która jest w gnieździe, ale nie da się na niej pisać (np. zużyta karta przechodzi w tryb tylko do odczytu):
  pasek stanu pokazuje *⚠ SD error* na czerwono, lista *Warnings* `E4101 card cannot be written`, a *Info* stan
  karty. Zdarzenie `card_failed E4101` pojawia się raz; Imp Nexus nie używa tej karty, dopóki nie zostanie wyjęta, a
  odczyty czekają w kolejce RAM jak bez karty.

Szacunek: wiersz zajmuje ok. 80 bajtów. 10 wartości co minutę to 14 400 wierszy i ok. 1,2 MB na dobę, więc karta 1 GB
mieści dane z ponad 2 lat. Plik dzienny ma tyle wierszy, ile wartości przyszło w ciągu doby:

| Przykład | Wierszy na dobę |
|---|---|
| 1 węzeł IL-TH1, 4 wartości co 10 s (domyślnie) | 34 560 |
| 8 węzłów IL-TH1, 4 wartości co 10 s | 276 480 |
| 8 węzłów, 5 wartości co 10 s | 345 600 |
| 8 węzłów, 5 wartości co 2 s (najkrótszy interwał) | 1 728 000 |

Arkusz Excela mieści najwyżej 1 048 576 wierszy. Większe pliki można otworzyć w LibreOffice Calc (od wersji 7.4:
16 mln wierszy) albo przez Power Query w Excelu. Do arkusza wystarczą zwykle podsumowania `.SUM`: najwyżej 96 wierszy na
wielkość na dobę.

#### Pliki na karcie

Pełny opis plików, pól i zasad zgodności: [format karty SD](card.md).

```text
IMPLAB/
├── FORMAT.TXT               format plików na karcie: implab card format 1
├── DATA/CURRENT.TXT         bieżący plik danych
├── EVENTS.CSV               zdarzenia: time,flags,event,code,detail,crc
├── NODES.CSV                historia węzłów: time,flags,event,node,node_uuid,node_type,node_name,quantities,crc
├── DATA/2026/20261123.CSV   dane: plik na dobę, folder na rok
├── DATA/2026/20261123.SUM   podsumowania 15 min dla wykresów
├── DATA/2000/20000101.CSV   dane z czasem niepewnym (flaga U)
└── LOG/LOG0.LOG … LOG3.LOG  log tekstowy, LOG0 najnowszy
```

- `FORMAT.TXT` mówi, w jakim formacie są pliki na karcie. Numer rośnie tylko wtedy, gdy starszy firmware
  odczytałby pliki źle; dodanie czegoś, co starszy firmware pominie, numeru nie zmienia.
  - Format 1 to układ wydania 0.1.0. Nowa karta dostaje `FORMAT.TXT` z formatem 1.
  - Karta bez `FORMAT.TXT`, ale z `EVENTS.CSV` (zapisana przez coś innego, np. firmware sprzed wydania), ma układ
    nieznany i jest traktowana jak karta w nowszym formacie: nic na niej nie jest zapisywane ani zmieniane.
  - Karta w nowszym formacie albo z nieczytelnym `FORMAT.TXT` **nie jest zapisywana**: jej dane zostają nietknięte, bo
    starszy firmware nie zna ich układu. Pasek stanu pokazuje *⚠ SD format*, lista *Warnings* pokazuje *SD card from a
    newer firmware: not written*, a *Info* stan karty. Odczyty czekają w kolejce RAM jak bez karty. Zdarzenie
    `card_newer` trafia na następną kartę, na którą Imp Nexus może pisać.
  - Po przywróceniu właściwego pliku i ponownym włożeniu karty zapis wraca.
  - `check-card.py` pokazuje format karty (brak `FORMAT.TXT` to problem) i sprawdza `EVENTS.CSV`.
- Zdarzenia (`EVENTS.CSV`) to krótkie informacje dla użytkownika, każde z kodem w osobnej kolumnie: `S0000`
  bez błędu, kod `E` przy błędzie albo ostrzeżeniu, rodzaj 9 przy bezpieczeństwie. Lista wszystkich zdarzeń z kodami
  i polami `detail`: [format karty, zdarzenia](card.md#7-zdarzenia). Każde zdarzenie trafia też do logu, więc widać,
  co działo się przed nim i po nim. Ekrany i log pokazują kod tuż po nazwie zdarzenia, np.
  `pin_wrong E6901 attempt=1 by=web ip=…`.
- Log ma poziom INF i 2 KB bufora w RAM. Pliki rotują: domyślnie 4 × 1 MB
  (`CONFIG_IMPLAB_STORAGE_LOG_FILES`, `CONFIG_IMPLAB_STORAGE_LOG_FILE_KB`), poza limitem danych. Tekst, który nie
  zmieścił się w buforze bez karty, zostaje oznaczony w pliku wpisem `[N B of log lost]`. Wiersz zaczyna się od czasu od
  startu `[hh:mm:ss.mmm]`, a po ustawieniu zegara od daty z przesunięciem `[2026-11-23T16:00:07.123+01:00]`.
- `NODES.CSV` łączy `node_id` z danych z węzłem: jedna linia na dołączenie (`joined`, z listą wielkości),
  zmianę nazwy (`renamed`) i zapomnienie (`forgotten`). Jeśli część linii przepadła (długo bez karty) albo plik jest
  nowy, dochodzą linie `known` ze stanem wszystkich węzłów. Plik jest tylko dopisywany; obowiązuje ostatnia linia
  danego węzła.
  - Każda linia ma **kod typu węzła** (`node_type`, np. `IL-TH1`, [typy węzłów](#typy-węzłów-i-ich-nazwy)). W linii
    `joined` jest kod z prośby o dołączenie (niepodpisanej); gdy podpisane informacje o węźle podają inny, dochodzi
    linia `known` z tym kodem, więc ostatnia linia węzła ma zawsze kod obowiązujący. Puste pole: Imp Nexus nie zna kodu.
- `YYYYMMDD.SUM` obok pliku dnia: dla każdej wielkości każdego węzła (i Imp Nexus) liczba wartości, minimum,
  maksimum i średnia z każdych 15 min, do [wykresów](#wykresy) 24 h i 7 d:

  ```text
  time,node,sensor,quantity,count,min,max,avg,crc
  2026-11-25T10:00:00+01:00,1,i2c0-38,temperature,90,24.81,25.31,25.02,<crc>
  ```

  - Wartości z czasem niepewnym są pominięte.
  - Trwające 15 min są zapisywane częściami co 5 min (`CONFIG_IMPLAB_STORAGE_SUMMARY_WRITE_S`) i przy wyjęciu karty,
    więc okno może mieć kilka linii; odczyt je sumuje. Po utracie zasilania brakuje najwyżej 5 min podsumowań, a plik
    danych i tak ma każdą wartość.
  - Pliki `.SUM` liczą się do limitu danych i są usuwane razem ze swoim dniem.
  - `check-card.py` sprawdza ich sumy CRC.
- Kartę lub jej kopię sprawdza na komputerze [`scripts/check-card.py`](../scripts/check-card.py): sumy CRC, ciągłość
  `seq`, liczbę odczytów `U` i kody typu węzłów w `NODES.CSV`. Skrypt niczego nie zmienia na karcie. Historię węzłów pokazuje
  `scripts/check-card.py <karta> --node-history`: dla każdego węzła, w kolejności czasu, błędy czujnika, ostrzeżenia,
  okresy braku danych i offline, z początkiem, końcem i czasem trwania (trwające w chwili restartu Imp Nexus kończą się
  wpisem „Imp Nexus restarted”).

#### Limit i kończące się miejsce

- Dane są przechowywane tylko do określonego rozmiaru. Domyślny limit to cała karta minus 64 MB rezerwy
  (`CONFIG_IMPLAB_STORAGE_LIMIT_MB=0`, `CONFIG_IMPLAB_STORAGE_RESERVE_MB`).
- Gdy miejsce się kończy, pasek stanu pokazuje zajętość na kolorowo. Progi: od 80% limitu ostrzeżenie (pomarańczowy,
  zdarzenie `data_warning`), od 90% stan krytyczny (czerwony, `data_critical`).
- Po zapełnieniu limitu **nadpisywane są najstarsze dane** — bieżące pomiary trwają. Usuwane są najstarsze
  pliki dobowe (zdarzenie `data_deleted`). Folder `2000` jest usuwany na końcu, a bieżący plik nigdy. Po zapełnieniu
  limitu stan krytyczny trwa cały czas.
- Pliki są usuwane także wtedy, gdy wolnego miejsca na karcie jest mniej niż rezerwa (np. zajmują je inne pliki).

#### Kopiowanie danych

- Pliki kopiuje się z karty w komputerze albo pobiera ze [strony lokalnej](#strona-lokalna); Imp Nexus niczego przy tym
  nie usuwa.
- Bezpieczne wyjęcie karty: odczyty są buforowane w pamięci do czasu włożenia karty, ekran ostrzega o braku karty.

## Węzły

Węzeł to urządzenie z samymi czujnikami (bez ekranu), które raportuje do [Imp Nexus](#imp-nexus) przez BLE. Nie potrzebuje
sieci IP.

### Typy węzłów i ich nazwy

Każdy typ węzła ma **kod typu**: krótką, stałą nazwę jak model urządzenia, np. `IL-TH1`. Ten sam zapis
jest w kodzie, w dokumentacji, w logu, na ekranie Imp Nexus i w plikach na karcie. Z kodu od razu widać,
czy węzeł przygotował Imp Lab, czy ktoś inny.

**Zasady obowiązkowe dla wszystkich typów węzłów** (także własnych węzłów użytkowników):

1. **Format:** `AUTOR-FUNKCJAnumer[_Vn]`, np. `IL-TH1`, `IL-TH1_V2`, `JKOWAL-WS1`.
   - Znaki: **wielkie litery `A–Z`**, cyfry `0–9`, `-` i `_`; najwyżej **16 znaków**.
   - Tylko wielkie litery: jeden typ ma jeden zapis.
   - Kod sprawdza build węzła (zły kod nie przejdzie kompilacji) i Imp Nexus (kod spoza formatu jest odrzucany,
     bo Imp Nexus pokazuje go na ekranie i zapisuje w plikach).
2. **Autor:** 2–6 wielkich liter. **`IL` jest zarezerwowane dla oryginalnych typów Imp Lab**: węzeł innego autora
   nie może podawać się za węzeł Imp Lab. Własny węzeł użytkownika dostaje własny przedrostek, np. inicjały;
   kolizje między dwoma użytkownikami nie mają znaczenia, bo każdy ma swoją instalację.
3. **Czego kod nigdy nie zawiera:** rodzaju komunikacji (BLE, LoRa), zasilania, miejsca instalacji, właściciela,
   numeru seryjnego ani niczego, co opisuje konkretną instalację. Kod widać w logach, zdarzeniach i plikach na
   karcie. Transport i zasilanie są osobnymi polami w informacjach o węźle
   ([ImpTalk w Imp Lab](#imptalk-w-imp-lab)), a dane instalacji nie są wysyłane wcale.
4. **Stałość:** wydany kod nigdy nie zmienia znaczenia; kod wycofanego typu nie jest używany ponownie (jak
   `node_id`).

**Zasady obowiązkowe dla typów Imp Lab (`IL-…`), zalecane dla innych:**

5. **Funkcja:** 2–3 litery głównej funkcji węzła, z tabeli skrótów niżej. Nowy skrót trafia do tabeli, zanim
   powstanie pierwszy węzeł z nim, żeby jeden skrót nie dostał dwóch znaczeń.
6. **Numer projektu:** inny projekt to nowy numer (`TH1` → `TH2`). Nowy numer jest potrzebny, gdy węzeł **działa
   inaczej**: inne czujniki, inna lista wielkości, inne zdarzenia albo wiadomości. Imp Nexus traktuje go jak inny
   typ.
7. **Wersja sprzętu `_Vn`:** ten sam projekt, który **działa tak samo** (te same wielkości i wiadomości), ale ma
   **własny build**: inną płytkę, inne piny, inny moduł radiowy, inną płytkę drukowaną. Przykład: `IL-TH1_V2` to
   ten sam czujnik na innej płytce.
   - **Rodzina** to wszystko przed `_`: `IL-TH1` i `IL-TH1_V2` to jedna rodzina.
   - Zmiana, której firmware nie widzi (np. sama obudowa), nie dostaje nowego kodu: opisuje się ją w tabeli typów.
8. **Opis:** do każdego kodu należy opis dla człowieka (co to jest, czujniki, co robi). Źródłem prawdy jest
   **tabela typów** niżej; węzeł może dodatkowo wysłać krótki opis (do 64 znaków) w informacjach o węźle, np. dla
   typów, których Imp Nexus nie zna z dokumentacji.

**Gdzie kod jest używany** (zawsze w tym samym zapisie): konfiguracja buildu węzła
(`CONFIG_IMPLAB_NODE_TYPE` w `prj.conf`, sprawdzana przy kompilacji), prośba o dołączenie i lista *Add node* na
Imp Nexus, opis `CONFIG_IMPLAB_NODE_DESCRIPTION` (do 64 znaków, sprawdzany przy kompilacji), informacje o węźle,
*Node info*, `NODES.CSV` (i `check-card.py`), ta dokumentacja oraz **foldery z kodem**.
Foldery z kodem: jeden folder na rodzinę, nazwany jej
kodem, np. `app/nodes/IL-TH1/`. Wersje `_Vn` to warianty buildu w tym folderze (np. `v2.conf` ustawia `IL-TH1_V2`),
każdy z pozycją na liście **Build**, scenariuszem Twister i opisem w dokumentacji. Kod obecnego węzła jest w
`app/nodes/IL-TH1/`.

**Skróty funkcji:**

| Skrót | Funkcja |
|---|---|
| `TH` | temperatura i wilgotność |
| `WS` | stacja pogodowa |
| `PC` | licznik impulsów albo zamknięć obwodu |
| `DC` | czujnik otwarcia (drzwi, okno) |
| `SM` | wilgotność gleby |
| `AQ` | jakość powietrza |
| `WL` | wykrywanie zalania |
| `RL` | przekaźnik (sterowanie) |
| `EM` | licznik energii |

**Typy węzłów Imp Lab:**

| Kod | Opis | Czujniki | Płytka | Wersje |
|---|---|---|---|---|
| `IL-TH1` | węzeł temperatury i wilgotności, zasilany z USB, odczyt co 10 s ([pierwszy węzeł](#pierwszy-węzeł)) | AHT10 (I2C), temperatura układu | XIAO ESP32-C6 | BLE |

### Praca węzła

- Węzeł ma tylko czujniki — bez ekranu i karty SD.
- `IL-TH1` jest zasilany z USB i nie usypia: pracuje stale i wysyła każdy odczyt zaraz po pomiarze, co
  `CONFIG_IMPLAB_NODE_SEND_S`.
- Czujniki i wielkości węzeł podaje w liście wielkości przy dołączaniu ([dołączanie](#dołączanie-węzła)).
- Węzeł ma diodę i przycisk BOOT ([dołączanie](#dołączanie-węzła)): węzeł bez klucza sam prosi o dołączenie
  (dioda miga), a przytrzymanie BOOT przez 5 s zapomina Imp Nexus i zaczyna dołączanie od nowa (dioda świeci, dopóki
  BOOT jest wciśnięty).
- Te same [zasady przenośności](firmware.md#przenośność-między-płytkami) co dla Imp Nexus.

### Stan węzła

| Stan | Kiedy | Ekran główny |
|---|---|---|
| **aktualny** | ostatni odczyt przyszedł w oczekiwanym czasie (węzeł może spać między odczytami) | kafelek z wartościami |
| **spóźniony** | brak wiadomości przez N × odstęp + 1 s (*No data after*, domyślnie 2; [ostrzeżenia](#ostrzeżenia)) | kafelek szary z ostrzeżeniem |
| **offline** | ustawiony przez użytkownika (*Warnings* → *Offline*): węzeł celowo wyłączony, także na dłużej | brak kafelka; w *All nodes* szary z napisem `offline` |

- Węzeł offline **zostaje sparowany** (rejestr węzłów, klucz, `node_id`) — po włączeniu nie trzeba go parować
  ponownie. Offline wyłącza tylko ostrzeżenia i kafelek.
- Gdy węzeł offline zacznie nadawać, **automatycznie wraca do stanu aktualnego**, a użytkownik dostaje
  jednorazową informację („Cellar is back online”). Węzeł offline nie ma ostrzeżeń i nie wywołuje `node_silent`;
  zdarzenia `node_offline`, `node_online by=user` (ustawiony ręcznie) i `node_online by=messages` (zaczął nadawać).

### UUID węzła

- Każdy węzeł ma własny UUID (`node_uuid`), używany w komunikacji z Imp Nexus.
- Węzeł generuje UUID (wersja 4, losowy) przy pierwszym uruchomieniu. Przetrwa wgranie nowego firmware; nowy
  powstaje tylko po pełnym wymazaniu flash.
- Przy dołączaniu węzła do Imp Nexus ([dołączanie węzła](#dołączanie-węzła)):
  - węzeł podaje `node_uuid`, obie strony ustalają klucz do podpisywania wiadomości węzła,
  - Imp Nexus nadaje węzłowi krótki `node_id` (2 bajty).
- W zwykłej komunikacji węzeł używa krótkiego `node_id` zamiast 16-bajtowego UUID — przy łączach o małych
  ramkach (np. reklamy BLE: 31 bajtów) i zasilaniu bateryjnym każdy bajt to dłuższa praca radia.

### Ustawienia węzła

- Węzeł trzyma we flash (podsystem `settings`, klucze `implab/node/...`): `format` (wersja układu
  ustawień, dziś 1), `uuid`, `join` (`node_id`, klucz i CRC-32 listy wielkości), `counter` (licznik wiadomości
  zapisywany z wyprzedzeniem co 32), `cmd` (licznik ostatniego przyjętego polecenia) i `interval` (odstęp
  ustawiony przez Imp Nexus). Klucz nigdy nie trafia do logów.
- Ustawienia nowszego formatu (np. po powrocie do starszego firmware) są odnotowane w logu, a znane
  ustawienia są dalej używane.
- Firmware z inną listą wielkości: węzeł sam zapomina Imp Nexus i prosi o ponowne dołączenie, zamiast
  wysyłać wartości, które Imp Nexus opisałby złymi nazwami (w logu `the list of quantities changed since joining`).
  Zapomnienie Imp Nexus (BOOT przez 5 s albo polecenie `forget`) usuwa `join` i `cmd`, nigdy `uuid`.

### Łącze z Imp Nexus (`ImpTalk`)

- Bez ESP-NOW ani innych protokołów dostępnych tylko u jednego producenta.
- ImpTalk ma jedno łącze: **BLE**. Odczyty idą przez extended advertising (wpis Service Data z UUID ImpTalk
  i wiadomością), dołączanie przez krótkie połączenie GATT ([BLE w skrócie](#ble-w-skrócie)).
- Format wiadomości węzła niezależny od transportu, każda wiadomość **najwyżej 51 B** (ramka LoRa SF12),
  podpisana HMAC-SHA256 obciętym do 8 B. Układ każdej wiadomości bajt po bajcie, kryptografia, dołączanie i wektory
  testowe: **[specyfikacja ImpTalk](imptalk.md)**. Tu jest opis działania w Imp Lab
  ([polecenia do węzła](#polecenia-do-węzła), [ImpTalk w Imp Lab](#imptalk-w-imp-lab)).
- Każda podpisana wiadomość ma tuż przed podpisem **znacznik pary** (2 B): początek HMAC klucza ustalonego
  przy dołączaniu, więc każda para węzeł–Imp Nexus ma swój. Znacznik jest jawny i **nie jest zabezpieczeniem**
  (chroni podpis), mówi tylko, czyja to wiadomość. Imp Nexus po cichu pomija wiadomości z cudzym znacznikiem (np.
  węzłów drugiego Imp Nexus w zasięgu z tym samym `node_id`), a zgłasza tylko podejrzane wiadomości ze swoim
  znacznikiem. Węzeł tak samo pomija polecenia cudzego Imp Nexus. Wiadomości innej wersji, nieznanego typu albo o złej
  długości Imp Nexus pomija po cichu (nie wie jeszcze, czyje są), a znanego typu ze złymi polami (np. starszy albo nowszy
  firmware węzła) z jednym wpisem w logu na węzeł od startu ([ImpTalk](imptalk.md#7-zachowanie-stron)).
- Wiadomości węzła są podpisane kluczem ustalonym przy dołączaniu, niezależnie od zabezpieczeń samego łącza.
  Bez tego każde urządzenie w zasięgu mogłoby podsyłać odczyty.
- Imp Nexus przyjmuje wiadomość tylko z poprawnym podpisem i licznikiem większym niż ostatni (bez powtórek
  nagranych wiadomości). Węzeł zapisuje licznik z wyprzedzeniem co 32 wiadomości, więc po restarcie nie powtarza
  numerów.
- Wiadomości odrzucone przez Imp Nexus:

  | Kod | Waga | Tekst | Kiedy | Co zrobić |
  |---|---|---|---|---|
  | E3901 | ostrzeżenie | bad signature from a node | wiadomość z naszym znacznikiem i złym podpisem: zmieniona, uszkodzona albo podrobiona | jednorazowo zwykle zakłócenie; powtarzające się: ktoś w zasięgu podszywa się pod węzeł, sprawdź otoczenie |
  | E3902 | ostrzeżenie | replayed message from a node | poprawnie podpisana wiadomość starsza niż ostatnia przyjęta: nagrana i odtworzona | ktoś w zasięgu odtwarza nagrane wiadomości; dane nie są przyjmowane |

  Zdarzenie `node_refused E3901 node=3` (też w dzienniku bezpieczeństwa) pojawia się najwyżej raz na godzinę na
  węzeł i kod; następne ma `repeats=K`, czyli odrzucenia niezapisane od poprzedniego (np. `repeats=56`), więc obcy nadajnik nie zapełni karty ani dziennika. Ta
  sama wiadomość powtórzona przez węzeł (BLE powtarza ją do następnej) jest zwykłym zjawiskiem i nie jest zgłaszana.

#### BLE w skrócie

Wprowadzenie dla osób, które nie pracowały wcześniej z BLE: co dzieje się w eterze między węzłem a Imp Nexus.

**Dwa sposoby rozmowy.** Urządzenie BLE (Bluetooth Low Energy, radio 2,4 GHz o małym poborze prądu) może:

- **rozgłaszać** (*advertising*): nadawać krótkie paczki danych do wszystkich w zasięgu, bez połączenia i bez
  wiedzy, kto słucha. Inne urządzenia **skanują**, czyli słuchają tych paczek. Tak przesyłane są wszystkie
  wiadomości ImpTalk: węzeł nadaje swoją wiadomość, powtarzając ją, aż Imp Nexus potwierdzi, a Imp Nexus nadaje odpowiedzi
  (potwierdzenia i polecenia) dla wielu węzłów naraz. BLE 5 ma **extended advertising**: większe paczki niż 31 B
  ze starszego BLE, więc wiadomość ImpTalk mieści się w jednej.
- **połączyć się**: dwa urządzenia rozmawiają tylko ze sobą; jedno jest stroną centralną (*central*, u nas Imp Nexus),
  drugie peryferyjną (*peripheral*, węzeł). Połączenie jest używane tylko przy dołączaniu, przez kilka sekund.

**Paczka rozgłaszania** to lista wpisów (*AD structures*): każdy ma długość, typ i dane. Typów jest wiele, np. nazwa
urządzenia albo *Manufacturer Data* (dane producenta z numerem firmy nadawanym przez Bluetooth SIG). ImpTalk używa
**Service Data**: wpis zaczyna się od UUID usługi (patrz niżej), a resztę danych określa ta usługa. Wpis ImpTalk:

```text
UUID ImpTalk (16 B) | długość (1 B) | wiadomość | długość (1 B) | wiadomość ...
```

Węzeł nadaje zawsze jedną wiadomość. Imp Nexus w jednym wpisie nadaje odpowiedzi dla kilku węzłów; każdy węzeł bierze
tylko wiadomość ze swoim `node_id`. Cały wpis Imp Nexus ma najwyżej 227 B danych, żeby paczka zmieściła się w 229 B,
które węzeł domyślnie odbiera (`CONFIG_BT_EXT_SCAN_BUF_SIZE`): to 8 poleceń albo 10 potwierdzeń naraz; odpowiedź,
która się nie mieści, czeka, a węzeł powtarza wiadomość.

**GATT** to sposób rozmowy po połączeniu: urządzenie peryferyjne ma **usługi** (*services*), a w nich
**charakterystyki** (*characteristics*), czyli pojedyncze wartości do odczytu albo zapisu. Węzeł przy dołączaniu ma
usługę ImpTalk z dwiema charakterystykami: Imp Nexus odczytuje `JOIN_INFO` (dane dołączenia) i zapisuje `JOIN_SET`
(klucz publiczny Imp Nexus i `node_id`), po czym się rozłącza.

**UUID** to 128-bitowy identyfikator. W BLE każda usługa i charakterystyka ma swój UUID, a urządzenia rozpoznają się
po nim, nie po nazwie: obie strony znają go z góry ze specyfikacji.

- **Krótkie UUID (16 bitów)**, np. `0x180F` (bateria), nadaje Bluetooth SIG w rejestrze dla swoich członków.
- **Własne usługi** dostają **pełne 128-bitowe UUID wylosowane raz** (UUID w wersji 4, np. `uuidgen -r`), bez
  rejestru: liczba możliwych wartości (2¹²²) jest tak duża, że nikt inny przypadkiem nie wylosuje tej samej.
  Wylosowana wartość jest wpisana na stałe do kodu i specyfikacji i **nie zmienia się przy buildzie** ani później;
  zmiana byłaby zmianą protokołu (nowa wersja ImpTalk).
- Charakterystyki tej samej usługi mają ten sam UUID z inną drugą grupą (tak robi wiele usług, np. Nordic UART), więc
  widać, że należą do niej.
- UUID nie jest tajny i niczego nie chroni: mówi tylko „to jest ImpTalk”. Chroni podpis wiadomości.

| | UUID |
|---|---|
| usługa ImpTalk (też w Service Data każdej wiadomości) | `9d2c641c-0000-447b-a1c1-5e9bc690641c` |
| `JOIN_INFO` (odczyt) | `9d2c641c-0001-447b-a1c1-5e9bc690641c` |
| `JOIN_SET` (zapis) | `9d2c641c-0002-447b-a1c1-5e9bc690641c` |

W eterze bajty UUID idą w odwrotnej kolejności (*little endian*): `1c 64 90 c6 9b 5e c1 a1 7b 44 00 00 1c 64 2c 9d`.

**Co widzi każdy w zasięgu.** Rozgłaszanie jest jawne: każdy telefon może je odebrać. Dlatego każda wiadomość ImpTalk
jest **podpisana** kluczem pary węzeł–Imp Nexus, a Imp Nexus przyjmuje tylko wiadomości z poprawnym podpisem i nowym
licznikiem. Odczyty nie są szyfrowane (są widoczne, ale nie da się ich podrobić ani powtórzyć). Do podglądu, co nadają
węzeł i Imp Nexus, wystarczy aplikacja skanera BLE na telefon (np. nRF Connect): wiadomości ImpTalk widać jako Service
Data z UUID usługi ImpTalk.

#### ImpTalk w Imp Lab

Imp Lab realizuje ImpTalk w wersji 1 ([specyfikacja](imptalk.md)); niżej jest działanie po stronie Imp Lab.

1. **Wersja i możliwości ustalane przy dołączaniu.**
   - Węzeł przedstawia się Imp Nexus i w danych dołączenia podaje wersję ImpTalk oraz **listę typów wiadomości,
     które może wysyłać** (np. 1 odczyty, 5 zdarzenia, własne typy).
   - Imp Nexus zapisuje te dane w rejestrze węzła i przyjmuje od niego **tylko zadeklarowane typy**; inny typ jest
     pomijany z jednym wpisem w logu na węzeł (`message type … it did not name when joining`).
   - Układ danych dołączenia: [specyfikacja, dołączanie](imptalk.md#5-dołączanie); kodowanie w `lib/imptalk`.
   - Teksty własnych kodów typu węzła (`E28xx`, `S08xx`, `E2950`–`E2999`) nie są przesyłane: są w tabeli typu
     węzła ([kody](codes.md#8-kody-własne-i-rozszerzenia)).
2. **Potwierdzenie (typ 6, Imp Nexus → węzeł, 19 B)** po każdej wiadomości z odczytami, zdarzeniami i częścią
   informacji o węźle, w oknie odbioru węzła.
   - Zawiera licznik potwierdzanej wiadomości, **RSSI węzła słyszane przez Imp Nexus** (1 B), znacznik pary i podpis.
   - Jest **podpisane** jak polecenie: inaczej ktoś w zasięgu mógłby fałszywym potwierdzeniem zatrzymać ponawianie.
   - Nie ma własnego licznika: pasuje tylko do bieżącej wiadomości węzła, której licznik nigdy się nie powtarza, więc
     nagrane potwierdzenie nie pasuje do żadnej późniejszej, a węzeł nie zapisuje nic do flasha.
   - Polecenie wysłane w tym oknie też oznacza odebranie ostatniej wiadomości; Imp Nexus wysyła wtedy samo polecenie.
   - Odpowiedzi Imp Nexus (potwierdzenia i polecenia) dla wielu węzłów idą w **jednym** rozgłaszaniu BLE, w jednym
     wpisie ImpTalk, po jednej wiadomości na węzeł ([BLE w skrócie](#ble-w-skrócie)); każdy węzeł bierze swoją.
3. **Ponawianie w węźle.**
   - Węzeł po potwierdzeniu **przestaje nadawać** wiadomość; bez potwierdzenia nadaje ją dalej aż do następnej (BLE).
   - Bez odpowiedzi węzeł słucha ponownie: najwyżej **3 okna odbioru** z losową przerwą 0,5–2 s. Imp Nexus odpowiada
     ponownie na powtórzenie, które słyszy, gdy jego odpowiedź już zeszła z eteru: najwyżej **3 razy** na wiadomość
     (`IMPLAB_NODES_ACKS_MAX`), niczego nie zapisując drugi raz. Bez odpowiedzi po 3 oknach węzeł zapisuje w logu
     jedno ostrzeżenie (`no answer of the nexus`) i jeden wpis, gdy Imp Nexus znów odpowiada.
   - Zdarzenia czekają w kolejce węzła do potwierdzenia (punkt 4).
4. **Wiadomość zdarzeń (typ 5, węzeł → Imp Nexus).** Zdarzenia czekają w kolejce węzła i wychodzą przed
   najbliższymi odczytami, zdarzenie krytyczne od razu; każda wiadomość jest potwierdzana.
   - Do **4 wpisów** (kod, **flagi**, argument) z **priorytetem** wiadomości, **najwyżej 50 B**; układ:
     [specyfikacja, zdarzenia](imptalk.md#65-zdarzenia-typ-5).
   - **Kod** to zwykły kod wyniku ([kody](architecture.md#kody-błędów-i-poleceń)), także własny kod typu węzła;
     **argument** ma znaczenie zależne od kodu (np. przyczyna, `repeats`, temperatura).
   - **Stan z początkiem i końcem** (np. za gorąco) to dwa wpisy z tym samym kodem; koniec ma flagę „stan się
     skończył”, tak jak na Imp Nexus `node_error` i `node_error_cleared`.
   - Imp Nexus zapisuje każdy wpis jako zdarzenie `node_event` (koniec stanu: `node_event_cleared`) z kodem w kolumnie
     `code` i czytelnymi polami dla znanych kodów, np. `node_event E2501 node=3 reason=watchdog`; kod, którego Imp Nexus
     nie zna (np. własny kod typu węzła), ma `arg=N`. Nowe zdarzenia węzłów nie wymagają więc zmian w Imp Nexus.
     Wpis sprzed chwili ma też `age_s=N`.
   - **Złota zasada:** każde zdarzenie z kodem rodzaju 9 (`node_event E2950 …` od węzła, ale też każde inne
     zdarzenie Imp Nexus) trafia do dziennika bezpieczeństwa, niezależnie od tabeli zdarzeń audytowych.
   - **Zasada:** zdarzenie właściwe dla typu węzła to **własny kod** w typie 5, a nie nowy typ wiadomości.
   - Węzeł trzyma zdarzenia w kolejce (RAM, 8 miejsc, `lib/node_events`) do potwierdzenia: najwyższy priorytet
     najpierw, najwyżej 4 wpisy jednego priorytetu w wiadomości, najstarsze najpierw. Przy pełnej kolejce miejsce
     robi najstarsze zdarzenie o najniższym priorytecie, jeśli nie jest wyższe od nowego; krytyczne nie są
     wypychane. Kolejka jest wysyłana przed każdymi odczytami (po informacjach o węźle) do opróżnienia albo do
     pierwszej wiadomości bez potwierdzenia; zdarzenie krytyczne z aplikacji typu węzła
     (`implab_node_event()`) wychodzi od razu.
5. **Informacje o węźle (typ 7, węzeł → Imp Nexus).** Po sparowaniu, gdy obie strony mają wspólny klucz, węzeł
   wysyła szczegóły o sobie jako zwykłą, **podpisaną i potwierdzaną** wiadomość: zaraz po dołączeniu i **przy każdym
   starcie**, więc Imp Nexus zna bieżącą wersję firmware także po aktualizacji węzła. Dane dołączenia zostają małe
   (wersja, typy, klucz, `node_uuid`, lista wielkości), a szczegóły są podpisane, czego dane dołączenia nie są.
   - Pola typu klucz–wartość, więc dochodzą nowe bez zmiany układu: wersja firmware (4 B), **kod typu węzła**
     ([typy węzłów](#typy-węzłów-i-ich-nazwy)), płytka, transport, zasilanie (rodzaj i napięcie baterii przy
     starcie), **odstęp odczytów**, opcjonalny opis (do 64 znaków), opcjonalny build (identyfikator z gita, do 40
     znaków).
   - Wszystko o węźle jest w jednym miejscu, więc Imp Nexus po dołączeniu nie musi już pytać `ping` o odstęp. `ping`
     zostaje do bieżącego stanu (np. napięcie baterii teraz, RSSI, bieżący błąd).
   - W częściach po najwyżej 31 B danych (każda wiadomość najwyżej 51 B, także przez BLE, żeby układ był ten sam dla
     każdego łącza): wszystkie pola tworzą jeden ciąg, który węzeł tnie na części z numerem części i ich liczbą
     (najwyżej 6), a Imp Nexus skleja w kolejności. Każda część jest potwierdzana; bez potwierdzenia całość jest
     wysyłana ponownie przed następnymi odczytami. Część poza kolejnością Imp Nexus odrzuca i czeka na część 0. Węzeł
     `IL-TH1` wysyła 3 części (ok. 80 B).
   - Teksty: litery, cyfry, spacja i `_ . - / + ( ) %` (bez przecinka i cudzysłowu, bo trafiają do plików CSV);
     kod typu według [zasad](#typy-węzłów-i-ich-nazwy). Imp Nexus odrzuca informacje, które nie spełniają tych zasad.
   - Imp Nexus zapisuje je w rejestrze węzła (flash, `implab/nodes/<id>i`), pokazuje w *Node info* i bierze z nich
     odstęp odczytów. Inna wersja firmware niż poprzednio daje zdarzenie audytowe
     `node_firmware node=17 from=0.0.1 to=0.0.2`. Kod typu inny niż w prośbie o dołączenie (niepodpisanej) albo inny
     niż poprzednio Imp Nexus zapisuje w logu jako ostrzeżenie; obowiązuje kod z informacji (podpisany).
6. **Priorytety.** Trzy poziomy: **zwykły** (odczyty, raport łącza), **wysoki** (zdarzenia, domyślnie) i
   **krytyczny**. Węzeł wysyła z kolejki w kolejności krytyczne → wysokie → zwykłe.
7. **Jakość łącza w obie strony.**
   - Węzeł wysyła **raport łącza** (`S0301`, priorytet zwykły): RSSI Imp Nexus u węzła, RSSI węzła u Imp Nexus
     (z potwierdzeń), wiadomości wysłane i bez odpowiedzi od poprzedniego raportu (argument: 4 bajty po kolei,
     liczby najwyżej 255). Imp Nexus zapisuje `node_event S0301 node=3 up=-63 down=-60 sent=240 unacked=2` (`up`: RSSI
     węzła u Imp Nexus, `down`: RSSI Imp Nexus u węzła) i pokazuje ostatni raport w *Node info*.
   - Pierwszy raport po pierwszej odpowiedzi Imp Nexus, potem co `CONFIG_IMPLAB_NODE_LINK_REPORT_S`
     (domyślnie 3600 s) i od razu przy zmianie RSSI Imp Nexus o ponad 10 dB.
   - Raport wychodzi też po **240 wiadomościach** od poprzedniego, żeby liczby były prawdziwe: `sent`
     i `unacked` mają po 1 bajcie (najwyżej 255), a jedna runda wysyłania przed odczytami dodaje najwyżej 15
     wiadomości (6 części informacji, 8 wiadomości zdarzeń, odczyty). Przy odczytach co 10 s raport wychodzi więc co
     ok. 40 min zamiast co godzinę. Liczone są tylko wiadomości czekające na odpowiedź (odczyty, zdarzenia, części
     informacji; status nie). RSSI to wartości z ostatniej odpowiedzi, nie średnie. Kilka zdarzeń krytycznych
     między odczytami może w wyjątkowym przypadku przekroczyć 255; wtedy liczba jest obcięta do 255.
   - Build pomiarowy węzła
     `app/nodes/IL-TH1/link.conf` (lista **Build**: *node IL-TH1, measurement: link every minute*, scenariusz Twister
     `implab.node.IL-TH1.link`) wysyła go co 60 s, do sprawdzenia łącza w danym miejscu.
8. **Zdarzenia węzła** (kody wysyła `lib/node`; `S02xx` i `S03xx`: pierwsza cyfra rodzaju to obszar, jak w
   błędach):

   | Kod | Waga | Tekst | Kiedy | Argument (pole w zdarzeniu Imp Nexus) |
   |---|---|---|---|---|
   | S0201 | info | node started | zwykły start (zasilanie, przycisk, program), przy każdym starcie | przyczyna (`reason=power_on`, `reset_pin`, `software`, `unknown`, `other`) |
   | E2501 | błąd | node restart by the watchdog | firmware węzła się zawiesił | przyczyna (`reason=watchdog`) |
   | E2502 | błąd | node restart after a fault | awaria firmware'u węzła | przyczyna (`reason=fault`) |
   | E2503 | ostrzeżenie | node restart on low voltage | zasilanie węzła za słabe | przyczyna (`reason=brownout`) |
   | E2504 | ostrzeżenie | node too hot | układ węzła powyżej `CONFIG_IMPLAB_NODE_TEMP_MAX_C` (domyślnie 75 °C, na płytkę); koniec 5 °C niżej | temperatura w dziesiątych częściach stopnia (`temp=76.2`) |
   | E2202 | ostrzeżenie | node memory low | wolna pamięć RAM (sterta libc i sterta jądra razem) poniżej 3/4 tej po pierwszym kontakcie z Imp Nexus (wyciek?); koniec powyżej 7/8; sprawdzane co minutę | wolne bajty (`free=…`) |
   | E3103 | ostrzeżenie | node readings not acknowledged | 3 kolejne wiadomości bez odpowiedzi Imp Nexus; zdarzenie czeka w kolejce i dochodzi, gdy łącze znów działa; najwyżej raz na godzinę | pominięte przypadki (`repeats=K`) |
   | S0301 | info | node link report | raport łącza (punkt 7) | 4 bajty (`up`, `down`, `sent`, `unacked`) |

   Rodzaj **25 (sprzęt i system)** w obszarze węzła odpowiada rodzajowi 45 Imp Nexus: restarty Imp Nexus i węzłów mają
   tę samą końcówkę kodu. Przyczynę restartu odczytuje dla obu wspólna `lib/reset`. Na ESP32 start po wgraniu albo
   z monitora (reset przez USB) daje `unknown`, bo `hwinfo` nie ma dla niego przyczyny.

9. **Własne typy wiadomości typu węzła (128–254) są zarezerwowane** na dane w formacie właściwym tylko dla danego
   typu węzła (np. ślad GPS, seria pomiarów).
10. **Wersja i zgodność:** [specyfikacja, wersja i zgodność](imptalk.md#10-wersja-i-zgodność).

### Dołączanie węzła

- Węzeł bez klucza nadaje prośbę o dołączenie ze swoim `node_uuid` i **kodem typu** (np. `IL-TH1`; dioda
  miga). Użytkownik otwiera na Imp Nexus *Settings → Nodes → Add node* albo *Add node* w sekcji węzłów na *Home* strony
  lokalnej (to samo okno i te same funkcje; na stronie po zalogowaniu, nie w trybie konfiguracji), okno 2 min, i
  wybiera węzeł z listy: każda
  pozycja ma kod typu dużą czcionką, a pod nim `node_uuid` (jak w logu węzła przy starcie) i siłę sygnału. Kod typu
  w prośbie nie jest podpisany (nie ma jeszcze klucza), więc jest tylko etykietą; który to węzeł, pokazuje
  `node_uuid`. Prośba bez poprawnego kodu typu (inny firmware na węźle) nie trafia na listę. Imp Nexus łączy się z nim na
  chwilę przez BLE (GATT): odczytuje dane dołączenia (wersja, typy wiadomości, klucz publiczny węzła, `node_uuid` i
  listę wielkości), a zapisuje swój klucz publiczny i `node_id`. Obie strony wyliczają ten sam klucz (X25519 + HKDF-SHA256), a klucze prywatne nie są zachowywane.
- Lista wielkości, np. `i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0`
  (czujnik/wielkość/miejsca po przecinku), określa znaczenie numerów w wiadomościach. Przy pierwszej wielkości
  czujnika węzeł podaje jego typ (`:AHT10`). Typ pochodzi z konfiguracji węzła, bo większość czujników (np. AHT10) nie
  potrafi go podać sama. Imp Nexus pokazuje go w *Node info* i w ostrzeżeniach i zapisuje w `NODES.CSV`; w plikach danych
  zostaje tylko `i2c0-38`. Węzeł zapamiętuje jej CRC-32.
  Gdy nowy firmware ma inną listę, węzeł **sam prosi o ponowne dołączenie**, zamiast wysyłać wartości, które Imp Nexus
  opisałby złymi nazwami.
- Ponowne dołączenie z tym samym `node_uuid` zachowuje `node_id` i nazwę. Zapomniany węzeł po ponownym
  dołączeniu dostaje nowy `node_id` (numery nie są używane ponownie, więc dane na karcie zostają jednoznaczne).
  Zapomnieć węzeł można na dwa sposoby:
  - **na Imp Nexus** (ekran węzła, 🗑, dwa dotknięcia, PIN; albo *Forget* w widoku węzła na stronie lokalnej, z pytaniem
    zamiast drugiego dotknięcia i logowaniem zamiast PIN-u): węzeł, który nadaje, dostaje polecenie `forget`, sam
    zapomina Imp Nexus i prosi o ponowne dołączenie; Imp Nexus usuwa go po potwierdzeniu. Węzeł, który milczy albo nie
    odpowie po 10 próbach, zostaje zapomniany tylko na Imp Nexus (wtedy na węźle trzeba jeszcze przytrzymać BOOT; na
    stronie: *Forget only on Imp Nexus*),
  - **na węźle**: przytrzymanie BOOT przez 5 s (w dowolnej chwili pracy, nie w trakcie resetu, bo wtedy ESP32
    wchodzi w tryb wgrywania), także bez Imp Nexus, np. przed przeniesieniem węzła do innego Imp Nexus.

  Dioda węzła miga, gdy czeka na dołączenie, świeci, gdy BOOT jest wciśnięty, i nie świeci, gdy węzeł jest dołączony.
- Imp Nexus przyjmuje `CONFIG_IMPLAB_NODES_MAX` węzłów (domyślnie 8). Rejestr jest we flash, a w RAM są tylko
  ostatnie dane i stan błędu każdego węzła.

### Błędy dołączania

Gdy dołączanie się nie uda, *Add node* (na ekranie i na stronie) pokazuje kod i krótki tekst, np.
`⚠ E3201 node firmware not supported, update the node`, a log Imp Nexus to samo z kodem błędu systemu, np.
`joining failed: E3201 node firmware not supported, update the node (-2)`. Dane węzła (klucze, `node_uuid`)
nigdy nie trafiają do tego komunikatu.

| Kod | Waga | Tekst | Przyczyna | Co zrobić |
|---|---|---|---|---|
| E3101 | błąd | node not reached, move it closer and try again | Imp Nexus nie połączył się z węzłem albo połączenie zerwało się w trakcie (zasięg, zakłócenia, węzeł wyłączony lub zrestartowany w tej chwili) | przysuń węzeł do Imp Nexus, sprawdź zasilanie i spróbuj ponownie, póki okno jest otwarte; gdy powtarza się z bliska, zrestartuj węzeł |
| E3201 | błąd | node firmware not supported, update the node | połączenie jest, ale węzeł nie ma usługi ImpTalk tej wersji: firmware starszy niż Imp Nexus albo inne urządzenie z tym samym rodzajem ogłoszeń | wgraj na węzeł firmware z tej samej wersji Imp Lab co Imp Nexus |
| E3202 | błąd | node sent invalid join data, update the node | węzeł przysłał niepoprawne dane dołączenia: niepełne, z innym `node_uuid` niż w prośbie albo z błędną listą wielkości | wgraj aktualny firmware; przy własnym węźle sprawdź jego listę wielkości (format wyżej) |
| E3203 | błąd | node did not take the nexus answer, try again | węzeł nie przyjął odpowiedzi Imp Nexus (klucz i `node_id`) | spróbuj ponownie; Imp Nexus mógł już dodać węzeł: jeśli jest na liście bez odczytów, zapomnij go i dołącz ponownie |
| E4000 | błąd | nexus error, try again | błąd Imp Nexus przy tworzeniu kluczy | spróbuj ponownie; gdy się powtarza, zrestartuj Imp Nexus |
| E4201 | błąd | nexus could not save, try again | Imp Nexus nie zapisał węzła we flash | spróbuj ponownie; gdy się powtarza, zapisz log Imp Nexus i zgłoś problem |
| E4401 | błąd | no room for more nodes, forget one first | Imp Nexus ma już `CONFIG_IMPLAB_NODES_MAX` węzłów (domyślnie 8) | zapomnij nieużywany węzeł (ekran węzła, 🗑) albo zbuduj Imp Nexus z większym limitem |

- Węzeł po nieudanym dołączeniu dalej prosi o dołączenie, więc wystarczy dotknąć go na liście jeszcze raz.

### Błędy węzła

| Kod | Waga | Tekst | Kiedy |
|---|---|---|---|
| E1101 | błąd | no sensor | czujnik nie uruchomił się przy starcie węzła; trwa do restartu węzła |
| E1201 | błąd | read error | czujnik przestał odpowiadać albo wysłał uszkodzone dane; ustępuje sam |
| E1202 | błąd | out of range | wartość poza zakresem czujnika (AHT10: −40…85 °C, 0…100 %RH) |
| E2101 | ostrzeżenie | battery low | węzły na baterii (IL-TH1 jest zasilany z sieci i go nie wysyła); wartości są dalej ważne |

- Błąd jest dodatkową pozycją w zwykłej wiadomości z odczytami, powtarzaną w każdej wiadomości, dopóki trwa.
  Jest podpisany razem z odczytami; brak pozycji oznacza brak błędu
  ([kody błędów](architecture.md#kody-błędów-i-poleceń)).
- Imp Nexus zapisuje zdarzenia `node_error E1201 node=1 sensor=i2c0-38` i `node_error_cleared E1201 node=1`
  tylko przy zmianie. W RAM trzyma bieżący błąd i ostatni zakończony (pełna historia na karcie).

### Polecenia do węzła

- Po każdej wiadomości węzeł przez chwilę nasłuchuje (*okno odbioru*, `CONFIG_IMPLAB_NODE_RX_WINDOW_MS`,
  domyślnie 1 s). Jeśli Imp Nexus ma dla niego polecenie, nadaje je w tym czasie we własnym extended advertising
  (`CONFIG_IMPLAB_NODES_BLE_COMMAND_MS`, ten sam czas). Polecenie dociera więc najpóźniej po jednym odstępie nadawania;
  do tego czasu ekran pokazuje „waiting for the next contact”.
- Polecenia: `ping` (odpowiedź statusem), `set_interval` (2–3600 s, węzeł zapisuje we flash), `forget`.
  Węzeł odpowiada na każde polecenie od razu wiadomością *status*: wynik (kod: `S0000` albo błąd), wersja firmware, czas pracy, odstęp,
  zasilanie, napięcie baterii, RSSI Imp Nexus, bieżący błąd.
- Polecenie jest podpisane kluczem węzła i ma licznik Imp Nexus zapisany we flash. Węzeł przyjmuje je tylko
  z wyższym licznikiem; to samo polecenie ponownie (zgubiona odpowiedź) dostaje odpowiedź bez ponownego wykonania.
  Imp Nexus trzyma jedno oczekujące polecenie na węzeł i ponawia je przy kolejnych wiadomościach, najwyżej 10 razy.
- **Każde polecenie zostawia ślad:** zdarzenie `node_cmd` przy wysłaniu i zawsze jedno zdarzenie
  `node_cmd_result` z kodem wyniku, także przy sukcesie ([kody](architecture.md#kody-błędów-i-poleceń)). Kod stoi
  w zdarzeniu przed resztą. *Node settings* i *Node info* pokazują, jak skończyło się ostatnie polecenie, np.
  `✓ set_interval done` albo `⚠ set_interval E3402 invalid value for the node`; log węzła i log Imp Nexus mają ten
  sam kod.

  | Kod | Waga | Zdarzenie | Przyczyna | Co zrobić |
  |---|---|---|---|---|
  | S0000 | info | `node_cmd_result S0000 node=1 cmd=set_interval arg=60` | węzeł wykonał polecenie (odstęp zapisał we flash) | nic |
  | E3101 | błąd | `E3101 ...` | węzeł nie odpowiedział po 10 próbach (zasięg, wyłączony, rozładowany) | sprawdź węzeł i zasięg, wyślij polecenie ponownie |
  | E3401 | błąd | `E3401 ...` | węzeł nie zna tego polecenia (starszy firmware) | wgraj na węzeł firmware z tej samej wersji co Imp Nexus |
  | E3402 | błąd | `E3402 ...` | węzeł nie przyjął wartości (np. odstęp poza 2–3600 s) | wyślij poprawną wartość |
  | E3403 | ostrzeżenie | `E3403 ...` | przed odpowiedzią węzła wysłano nowsze polecenie, które zajęło jego miejsce | nic; liczy się nowsze polecenie |
  | E2201 | błąd | `E2201 ...` | węzeł nie zapisał ustawienia we flash | spróbuj ponownie; gdy się powtarza, zapisz log węzła i zgłoś problem |

  W zdarzeniach jest tylko liczbowy argument polecenia; przyszłe polecenia z wartościami wrażliwymi nie zapisują
  ich nigdzie.
- Imp Nexus poznaje odstęp węzła z odpowiedzi; jeśli go nie zna, raz po starcie sam wysyła ping. Ekran:
  *Node info* (tylko informacje, wynik ostatniego polecenia), *Node settings*: kafelki *Report interval* (odstęp na
  klawiaturze numerycznej z PIN-em), *Ping* i *Warnings* (liczba progów; pomarańczowy, gdy węzeł jest offline), a pod
  nimi wynik ostatniego polecenia. Na stronie lokalnej widok węzła ma sekcję *Node settings*: zapisany *Report interval*,
  *Ping* i *Edit*, które pokazuje pole (2–3600 s, *Set*, *Cancel*); pod nimi polecenie czekające albo wynik
  ostatniego. Pod tym sekcja *Warnings* ([ostrzeżenia](#ostrzeżenia)), tak samo: to, co zapisane, i *Edit* do pól.
- Format wiadomości: polecenie 23 B, status 40 B ([ImpTalk](#łącze-z-imp-nexus-imptalk)), oba mieszczą się w ramce
  LoRa.

### Pierwszy węzeł

- XIAO ESP32-C6, czujnik **AHT10** na I2C (adres 0x38, [podłączenie](hardware.md#węzeł-il-th1)) ze sterownikiem Zephyra
  `aosong,dht20` (AHT10 nie wysyła CRC). Odczyty co `CONFIG_IMPLAB_NODE_SEND_S` (domyślnie 10 s): temperatura,
  wilgotność względna, temperatura układu i czas pracy.
- Inny czujnik to zmiana w devicetree (alias `implab-node-sensor`) i w tabeli czujników w
  [`app/nodes/IL-TH1/src/main.c`](../app/nodes/IL-TH1/src/main.c) ([nowy typ węzła](firmware.md#nowy-typ-węzła)).
- Log węzła przy starcie i w pracy:

  ```text
  <inf> implab_node: Imp Lab node 0.0.1 (build 0123456789ab-dirty)
  <inf> implab_node: node_uuid 41e0e09e-1c2d-4e5f-8a9b-0c1d2e3f4a5b
  <inf> implab_node: quantities: i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0
  <inf> implab_node: started: power_on (S0201)
  <inf> implab_node: node 3 (IL-TH1), listening 1000 ms after each message
  <inf> implab_sensors: sensor i2c0-38 (AHT10): temperature 21.37, relative_humidity 48.2
  <inf> implab_node: message 5281 sent (45 B); RSSI at the nexus -60, of the nexus here -63
  <inf> implab_node: command set_interval 30 from the nexus, RSSI -58: S0000 done
  ```

  Stan czujnika jest w logu przy pierwszym odczycie i przy każdej zmianie (działa ↔ błąd, np.
  `sensor i2c0-38 (AHT10): error E1201`), a nie przy każdym pomiarze.

## Ostrzeżenia

- Ostrzeżenia ustawia użytkownik **osobno dla każdego węzła**: ekran węzła → ⚙ *Node settings* → *Warnings* albo
  sekcja *Warnings* w widoku węzła na stronie lokalnej. Strona najpierw pokazuje to, co zapisane (*No data after*,
  *Offline*, zakres każdej wielkości albo *off*); *Edit* pokazuje pola: *No data after*, *Offline* i wiersz na każdą
  wielkość z *min*, *max*, *+/-* i *delay s* (te same zasady i sprawdzenia; zapis naraz przyciskiem *Save warnings*,
  niepoprawna wartość nie zapisuje niczego, a komunikat ją wskazuje; *Cancel* zostawia to, co zapisane).
  Lista powstaje z czujników i wielkości węzła, więc każdy węzeł ma ostrzeżenia tego, co mierzy. Ustawienia są we flash
  Imp Nexus.
- Rodzaje:
  - **brak danych**: po N brakujących wiadomościach (*No data after*, 1–10, domyślnie 2), czyli po N × odstęp + 1 s,
  - **zakres wielkości** (*min* i *max*): tylko min, gdy wartość spadnie poniżej; tylko max, gdy przekroczy; oba, gdy
    wyjdzie poza zakres; żadne, brak ostrzeżenia,
  - **histereza** (*+/-*): ostrzeżenie „powyżej 25,0” kończy się dopiero poniżej 24,5 (histereza 0,5), więc wartość
    wahająca się wokół progu nie włącza go i nie wyłącza,
  - **opóźnienie** (*delay*, 0–3600 s): warunek musi trwać tak długo, więc krótki skok nie alarmuje.
- Ekran ostrzeżeń czujnika najpierw tylko pokazuje ustawienia (bez PIN-u). Dotknięcie wielkości otwiera edycję
  jej czterech pól z klawiaturą numeryczną z boku (z PIN-em); ✓ zapisuje zaznaczone pole. Pusta wartość min lub max
  wyłącza ten próg; min musi być mniejsze niż max.
- Ostrzeżenia są sprawdzane **lokalnie na Imp Nexus** przy każdym odczycie węzła.
  Pokazują je:
  - **kafelek**: pomarańczowy z krótkim opisem (`⚠ Temp >`, `⚠ Temp >, Hum <`),
  - **pasek stanu**: ikona `⚠ n` z liczbą ostrzeżeń, błędów i węzłów bez danych (pomarańczowa, czerwona przy błędzie
    czujnika); dotknięcie otwiera ekran *Warnings* ze wszystkimi aktywnymi ostrzeżeniami wszystkich węzłów, po 7 na
    stronę,
  - **nagłówek strony lokalnej**: to samo `⚠ n` (pomarańczowe, czerwone przy błędzie) otwiera listę *Warnings*, te
    same wpisy w tej samej kolejności; wiersz węzła otwiera węzeł, wpis samego Imp Nexus *Settings*. Obok *⚠ Set time*,
    dopóki zegar nie jest ustawiony, jak na pasku ekranu: otwiera formularz ustawień. Oba są czytane co 2 s,
  - **ekran węzła**: bieżące ostrzeżenia w pełnym brzmieniu (`Temperature > max 25.0 °C, now 25.31 °C, since 12:30:01`)
    i ostatnie zakończone (*Last warning*),
  - **Node info**: wszystkie ustawione ostrzeżenia z wartościami.
- Początek i koniec ostrzeżenia trafiają do `EVENTS.CSV` (`warning E1401 node=1 q=temperature limit=max value=25.31`,
  `warning_cleared …`). W RAM Imp Nexus trzyma tylko ostatnie zakończone ostrzeżenie i ostatni błąd każdego węzła; pełną
  historię pokazuje `scripts/check-card.py <karta> --node-history`.
- Historię ostrzeżeń i błędów węzła pokazuje [historia węzła](#historia-węzła) na ekranie i na stronie lokalnej, a na komputerze
  `scripts/check-card.py <karta> --node-history`.
- Ostrzeżenia **tylko informują**: niczego nie uruchamiają i kończą się same, gdy warunek ustąpi (bez
  potwierdzania).

