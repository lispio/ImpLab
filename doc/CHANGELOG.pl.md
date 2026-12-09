# Imp Lab — lista zmian

*[English version](../CHANGELOG.md)*

Ważniejsze zmiany Imp Lab, najnowsze na górze. Każdy nagłówek to dokładnie tag git wydania
([zasady wydań](architecture.md#wersje-firmwareu-protokołu-i-wydania)):

- `nexus/v0.1.1`, `IL-TH1/v0.1.2`: wydanie jednej części, zwykły rodzaj wydania; jego wpis ma wiersz „Działa z”;
- `v0.1.0`, `v0.2.0`, …: rzadkie wydanie całego Imp Lab, wszystkie jego części działają razem; tabela wersji podaje
  tagi części wydanych razem z nim.

Wydanie poprawkowe zaczyna się od „Wydanie poprawkowe:” i opisuje problem, który poprawia.

Imp Nexus i każdy typ węzła mają własne numery wersji i mogą się one różnić. Wspólna dla Imp Nexus i węzła jest wersja
ImpTalk: Imp Nexus działa z każdym węzłem, który mówi obsługiwaną przez niego wersją ImpTalk.

Kategorie: Dodane, Zmienione, Poprawione, Usunięte, Bezpieczeństwo, Zgodność, a przy wydaniu Imp Lab także Znane
ograniczenia. Kody wyników są podawane jako kody (np. `E3103`), jak w [liście kodów](codes.md#7-lista-kodów).

## Niewydane

## nexus/v0.1.1 — 2026-12-09

Imp Nexus bez ekranu: wszystko, co robi ekran, na stronie lokalnej. Wydany razem z ImpFamiliar
[`familiar/v0.0.1`](../familiar/doc/CHANGELOG.pl.md), pierwszą wersją narzędzia wiersza poleceń laboratorium.

| Co | Wersja |
|---|---|
| Imp Nexus | 0.1.1, ImpTalk 1 |
| Działa z | IL-TH1 ≥ 0.1.0 (ImpTalk 1) |
| Format karty SD, ustawienia we flash, format dziennika bezpieczeństwa | 1, 1, 1 (bez zmian) |
| Zephyr | v4.5.0 |
| Płytki | Seeed XIAO ESP32-C6, z ekranem i bez ekranu |
| ImpFamiliar | `familiar/v0.0.1` |

### Dodane

- ImpFamiliar, narzędzie wiersza poleceń nad narzędziami labu, w katalogu `familiar/` (Apache-2.0, własna
  [lista zmian](../familiar/doc/CHANGELOG.pl.md)); jego konfiguracja dla Imp Lab w `familiar.toml`
  ([pierwsze kroki](getting-started.md#11-impfamiliar-opcjonalnie)).
- `scripts/check-variants.py`: warianty builda zadania Build i `familiar.toml` muszą być te same.
- Imp Nexus bez ekranu, okrojona wersja tej samej aplikacji (`app/nexus/headless.conf`, `headless.overlay`): strona
  lokalna, czytnik kart SD na SPI i AHT10 na I²C; jego pozycja Build, scenariusz Twister `implab.nexus.headless`,
  wariant familiar `nexus-headless` i rola ([warianty builda](firmware.md#warianty-builda),
  [podłączenie](hardware.md#imp-nexus-bez-ekranu)). Bez ekranu strona lokalna jest zawsze włączona
  (`CONFIG_IMPLAB_WEB_ALWAYS_ON`); BOOT przytrzymany przez 5 s włącza tryb konfiguracji (`lib/setup`): otwarta sieć
  z osobną nazwą (`implab-xxxx-setup`) i ustawienia bez logowania przez 10 minut, koniec po *Finish* albo po czasie, zdarzenia `setup_started`
  i `setup_ended`; dioda stanu pokazuje stan ([pierwsza konfiguracja](devices.md#pierwsza-konfiguracja)). Odcisk
  certyfikatu jest w logu przy każdym starcie strony, do porównania z przeglądarką bez ekranu. Sterta jądra ma tu
  112 KB (z ekranem 80 KB): we własnej sieci sterownik Wi-Fi potrzebuje więcej buforów ([firmware](firmware.md)).
- Ustawienia na stronie lokalnej: tryb Wi-Fi, sieć do połączenia (wpisana ręcznie), hasło własnej sieci, PIN, data i
  czas (czas tego urządzenia albo wpisany), strefa czasowa i nazwa, w jednym
  formularzu zapisywanym naraz (`POST /local/v1/settings`: najpierw sprawdzenie wszystkich pól, Wi-Fi startuje od
  nowa raz), tymi samymi funkcjami i zdarzeniami co ekran; widoki *Home* (pliki karty) i *Settings*; hasła tylko
  zapisywane, nigdy odsyłane, przycisk *Show* pokazuje wpisany tekst; *Settings* najpierw pokazuje, co ustawione, a *Edit*
  otwiera formularz; w nim to, co zapisane, widać jako stan z przyciskami *Change …* (*Password is set.*,
  *PIN is set.*); każda zmiana wymaga nagłówka `X-Implab: 1` przeciw żądaniom z innych witryn
  ([endpointy](communication.md#endpointy)).
- Na stronie lokalnej, tylko do odczytu, jak na ekranie: *Info* (bez `hw_id`) i *Logs* (ostatnie zdarzenia i wiersze
  logu, dziennik bezpieczeństwa stronami) pod *Settings*; na *Home* kafelki węzłów w kolejności ekranu, a kafelek
  otwiera swój węzeł: to, co pokazują ekran węzła i *Node info* (`GET /local/v1/info`, `/seclog`, `/recent/events`,
  `/recent/log`, `/nodes`, `/node`; [endpointy](communication.md#endpointy)). To, co widać, jest czytane ponownie co
  2 s, tylko gdy przeglądarka pokazuje stronę. Nazwy, krótkie nazwy i jednostki wielkości oraz czas pracy `ALM` to
  jedna tabela dla ekranu i strony (`implab_quantity_*()` w `lib/value`).
- *Add node* na stronie lokalnej, w sekcji węzłów na *Home*: to samo okno dołączania i te same funkcje co na ekranie
  (`GET /local/v1/join`, `POST /local/v1/join/open`, `/join/close`, `/join/accept`), po zalogowaniu, nie w trybie
  konfiguracji; dzięki temu Imp Nexus bez ekranu może dodawać węzły ([dołączanie węzła](devices.md#dołączanie-węzła)).
- *Rename* i *Forget* w widoku węzła na stronie lokalnej, jak ✎ i 🗑 na ekranie węzła (`POST /local/v1/node/name`,
  `/node/forget`): węzeł, który nadaje, dostaje polecenie zapomnienia też tego Imp Nexus, milczący (albo taki, który nie
  odpowiada) zostaje zapomniany tylko na Imp Nexus; po zalogowaniu, nie w trybie konfiguracji. `GET /local/v1/node`
  podaje też `active`.
- *Node settings* w widoku węzła na stronie lokalnej: interwał raportów (2–3600 s) i *Ping*, jak na ekranie
  (`POST /local/v1/node/command`); pokazuje zapisany interwał, *Edit* pokazuje pole; zakres to jedna para stałych dla obu (`IMPLAB_NODES_INTERVAL_MIN`, `_MAX`).
- *Warnings* w widoku węzła na stronie lokalnej, jak *Node settings → Warnings* na ekranie: *No data after*,
  *Offline* i progi każdej wielkości, zapis naraz (`POST /local/v1/node/warnings`); pokazuje to, co zapisane, *Edit*
  pokazuje pola; najdłuższe opóźnienie to jedna stała dla obu (`IMPLAB_WARNING_DELAY_MAX`).
- *History* w widoku węzła na stronie lokalnej, jak ekran *History* węzła: te same filtry, teksty i strony po
  4 okresy, czytane z karty na żądanie (`GET /local/v1/node/history`); teksty okresu są w jednym miejscu dla obu
  (`implab_period_what()`, `implab_period_when()` w `lib/events`).
- *Chart* w widoku węzła na stronie lokalnej, jak ekran *Chart* węzła: te same wielkości, 1 h, 24 h i 7 d, min, avg
  i max (`GET /local/v1/node/chart`); Imp Nexus czyta kartę, przeglądarka rysuje punkty. Min, avg i max oraz to,
  które wielkości mają wykres, są w jednym miejscu dla obu (`implab_chart_stats()`, `implab_quantity_has_chart()`).
- Lista *Warnings* na stronie lokalnej, jak na ekranie: *⚠ n* w nagłówku (czerwone przy błędzie) ją otwiera, wiersz
  otwiera swój węzeł albo *Settings*; *⚠ Set time*, dopóki zegar nie jest ustawiony (`GET /local/v1/warnings`,
  z logowaniem, nie w trybie konfiguracji). Lista to jeden moduł dla obu (`lib/attention`, `implab_attention_*()`), więc
  ekran nie trzyma już w RAM własnej kopii całej listy.
- *◀ Earlier* i *Later ▶* w widoku węzła na stronie lokalnej: kolejność węzłów, jak w *Settings → Nodes* na ekranie
  (`POST /local/v1/node/move`; `GET /local/v1/node` podaje `place` i `of` węzła).
- Tabela wariantów Imp Nexus: jakie funkcje są z ekranem, a jakie bez niego ([warianty](devices.md#warianty));
  tabela płytek podaje warianty każdej płytki.

### Zmienione

- Każda pozycja Build i wariant familiar podaje też `EXTRA_DTC_OVERLAY_FILE` (pusty bez overlay; `overlay`
  w `familiar.toml`), a `scripts/check-variants.py` porównuje i jego.

### Poprawione

- Ekran *History* węzła pokazywał ostrzeżenie powyżej maksimum jako `< min` (`Temperature < min, value 25.31`): próg
  jest teraz czytany z `limit=` zdarzenia.

## v0.1.0 — 2026-12-06

Pierwsze wydanie open source Imp Lab: Imp Nexus i typ węzła, które działają offline, bez serwera.

| Część | Wersja | Tag |
|---|---|---|
| Imp Nexus | 0.1.0, ImpTalk 1 | `nexus/v0.1.0` |
| IL-TH1 | 0.1.0, ImpTalk 1, Imp Nexus ≥ 0.1.0 | `IL-TH1/v0.1.0` |
| ImpTalk | 1 ([specyfikacja](imptalk.md)) | |
| Format karty SD | 1 ([specyfikacja](card.md)) | |
| Ustawienia we flash (Imp Nexus, węzeł) | 1 | |
| Format dziennika bezpieczeństwa | 1 | |
| Zephyr | v4.5.0 | |
| Płytki | Seeed XIAO ESP32-C6 (Imp Nexus i IL-TH1) | |

### Dodane

- Imp Nexus ([urządzenia](devices.md#imp-nexus)):
  - ekran dotykowy 3,5", karta SD, Wi-Fi i czas z SNTP;
  - odczyty i zdarzenia zapisywane na karcie, podsumowania 15-minutowe i wykresy dnia;
  - ostrzeżenia z progów użytkownika, lista węzłów i błędy węzłów;
  - PIN i ustawienia we flash, dziennik bezpieczeństwa we flash.
- Dodatek Imp Nexus `web.conf` ([strona lokalna](devices.md#strona-lokalna)): własna sieć Imp Nexus i lokalna strona
  HTTPS z plikami karty do pobrania po zalogowaniu PIN-em.
- Typ węzła IL-TH1: temperatura i wilgotność (AHT10), temperatura układu; dołączanie przez BLE, podpisane wiadomości
  ImpTalk, zdarzenia w kolejce do Imp Nexus, raport łącza (`S0301`).
- Specyfikacje z wektorami testowymi: [ImpTalk](imptalk.md), [kody wyników](codes.md),
  [format karty SD](card.md).
- Praca nad projektem: zadania VS Code, testy Twister na `native_sim` i na płytce, analiza statyczna, pokrycie
  testami, sprawdzanie bilansu pamięci ([przygotowanie środowiska](getting-started.md)).

### Znane ograniczenia

- Aktualizacje firmware'u tylko przez USB (jeszcze bez MCUboot).
- Bez serwera (ImpSync, od 0.2.0), bez eksportu, bez API BLE dla telefonów.
- IL-TH1 nie usypia; węzły na baterii później.
- Jedna płytka: Seeed XIAO ESP32-C6.
- Strona lokalna i własna sieć są dodatkiem (`web.conf`): nie ma ich w domyślnym buildzie
  ([dodatki](firmware.md#dodatki-firmwareu)).
- Flash nie jest szyfrowana: osoba z fizycznym dostępem do płytki może odczytać hasła Wi-Fi, klucze i hash PIN-u
  ([bezpieczeństwo](security.md)).
