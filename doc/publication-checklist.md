# Imp Lab — lista przed upublicznieniem repo

Notatka robocza. Do usunięcia, gdy wszystkie punkty będą zrobione.

- [x] Specyfikacje 0.1.0 z wektorami testowymi: ImpTalk (ma wystarczyć do napisania węzła od zera, bez czytania
  kodu), kody, format karty. Lokalne API (`/local/v1/…`) jest opisane tabelą w [communication.md](communication.md),
  bez osobnej specyfikacji: korzysta z niego tylko strona Imp Nexus. Specyfikacje ImpSync i API BLE dla telefonów
  powstaną razem z tymi funkcjami (od 0.2.0).
  - [x] ImpTalk: [imptalk.md](imptalk.md), wektory z niezależnej implementacji (`scripts/imptalk-vectors.py`)
    sprawdzane w `tests/lib/imptalk` (`test_vectors`).
  - [x] Kody: [codes.md](codes.md), tabele porównywane z `errors.h` przez `scripts/check-codes.py` (zadanie Test).
  - [x] Format karty: [card.md](card.md), przykładowa karta `doc/card-example/` sprawdzana przez `check-card.py`,
    te same linie w `test_card_vectors` (`tests/lib/storage`, `events`, `nodes`).
- [x] Numery wersji protokołów i formatów od 1: format karty i format dziennika bezpieczeństwa mają 1, ImpTalk,
  ustawienia Imp Nexus i węzła już miały 1; ścieżki dla układów sprzed wydania (`EVENTS1.CSV`, stary układ
  `EVENTS.CSV`, wpisy dziennika formatu 1) usunięte. Od wydania każda zmiana podbija numer i ma zasady zgodności.
- [ ] Na Imp Nexus testowym przed testem stabilności czysta karta i czysty flash (pełne wymazanie przy wgrywaniu).
- [ ] Testy stabilności 12/24 h jeszcze raz, na buildzie ze zmianami po przeglądzie card.md i codes.md (odzysk
  końcówki plików na karcie, `E4101` / `card_failed`, `E4201` na ekranie) i ze zmianą nazwy master → Imp Nexus
  (domyślna nazwa `Imp Nexus` w danych na karcie, identyfikator buildu z tagów części). Imp Nexus i węzeł z tego
  samego commitu.
- [ ] Test na płytce: raport łącza po 240 wiadomościach, czyli po ok. 40 min w logu `node_event S0301 … sent=240`
  (liczniki raportu mają jeden bajt; na PC tego nie da się sprawdzić, `lib/node` to BLE).
- [ ] Test na płytce: karta, na której nie da się pisać. Na zapasowej karcie w komputerze zamiast katalogu `IMPLAB`
  utworzyć pusty plik `IMPLAB` i włożyć ją do Imp Nexus. Oczekiwane: pasek stanu *⚠ SD error*, *Warnings*
  `E4101 card cannot be written`, w logu `card_failed E4101` raz (bez powtórzeń co kilka sekund), po wyjęciu
  `card_removed`, a po włożeniu zwykłej karty odczyty z RAM trafiają na nią.
- [ ] Pierwsze wydanie: trzy tagi adnotowane na commicie wydania (`git tag -a v0.1.0`, `nexus/v0.1.0`,
  `IL-TH1/v0.1.0`), pliki `VERSION` Imp Nexus i węzła ustawione na wydane numery (0.1.0, ustawione), wpis `v0.1.0`
  w liście zmian z tabelą wersji (ImpTalk przy Imp Nexus i przy typie węzła, kolumna z tagami części). Po tagach
  build z czystego drzewa pokazuje identyfikator `v0.1.0` na Imp Nexus i w *Node info*.
- [ ] Lista zmian `v0.1.0` (`CHANGELOG.md`, `doc/CHANGELOG.pl.md`) uzupełniona przy wydaniu: data zamiast „w
  przygotowaniu”, tabela wersji zgodna z plikami `VERSION` i numerami formatów, lista funkcji zgodna z wydaniem.
  Od 0.1.0 każda zmiana trafia do sekcji „Unreleased” w tym samym commicie co kod.
- [x] `doc/getting-started.md` (PL i EN).
- [ ] Przejść `doc/getting-started.md` ponownie krok po kroku na czystym Ubuntu 24.04 z XIAO ESP32-C6. Zdanie, że
  instrukcja jest sprawdzona, zostało usunięte; po przejściu można je przywrócić (PL i EN).
- [x] Dokumenty sprawdzone z kodem (opisy = stan zaimplementowany, plany jako **[P]**): security, imptalk, devices,
  architecture, firmware, getting-started, communication, hardware, README (PL i EN).
- [x] Dokumenty bez znaczników **[D]**/**[P]**/**[?]**: tylko stan zaimplementowany (uzasadnienia i zasady zgodności
  zostają), plany i otwarte pytania dosłownie w [`notes/plans.md`](../notes/plans.md) według tematów. README zachowuje
  „Cel” (do rozbudowania: Imp Lab jako część ekosystemu Imp Cauldron).
  - [x] imptalk, codes, card, firmware, security (przy okazji getting-started: dwa zdania o MCUboot), architecture,
    communication, devices (przy okazji linki w security i architecture), hardware (pinout Imp Nexus przeniesiony z
    devices, dopisany pinout węzła), README (nowy status, opisy dokumentów)
- [ ] `notes/` nie trafia do publicznego repo (prywatne plany i pytania).
- [x] Ręcznie przejrzeć jeszcze raz [codes.md](codes.md) i [card.md](card.md) z kodem.
  - [x] card.md (przy okazji: odzysk uciętej końcówki we wszystkich dopisywanych plikach, `file=` zawsze względem
    `IMPLAB/`).
  - [x] codes.md (przy okazji: nowy kod `E4101` i zdarzenie `card_failed` dla karty, na której nie da się pisać;
    `E4201` na ekranie przy każdym nieudanym zapisie ustawień).
- [x] dodawanie płytki w `doc/firmware.md` (lista kroków; do uzupełnienia przy drugiej płytce).
- [x] Zasady zgłaszania podatności: `doc/security.md` (sekcja „Zgłaszanie podatności”) (zgłoszenia przez GitHub).
- [ ] W otwartym repo włączyć *Private vulnerability reporting* (Settings → Code security).
- [x] `.github/SECURITY.md`: krótki odnośnik do `doc/security.en.md#vulnerability-reporting` (GitHub szuka zasad
  bezpieczeństwa tylko w głównym katalogu, `docs/` i `.github/`).
- [ ] `hardware/` to placeholder i nie wchodzi do 0.1.0: nie przenosić go do publicznego repo. Wzmianki usunięte
  (README, architecture; wpisy w `notes/plans.md`, sekcja 10). Plik licencji obudów (CC BY-SA 4.0) dopiero razem
  z modelami.
- [x] `THIRD_PARTY.md` (tylko EN, jak `LICENSE`).
- [x] Licencja bez zmian: GPL-3.0 bez dodatkowych wyjątków. Imp Lab wydaje tylko kod (bez paczek binarnych), każdy
  buduje firmware sam; wydanie to tag git z tym samym numerem co wpis w liście zmian.
- [ ] Zasady publicznego repo (ustawienia GitHuba, przy zakładaniu repo):
  - [ ] Ruleset na `main`: zmiany tylko przez pull request, merge tylko właściciel (lista *bypass* pusta albo tylko
    właściciel), blokada force push i usuwania gałęzi, wymagane rozwiązanie komentarzy przed merge.
  - [ ] Ruleset na tagi: tworzyć, zmieniać i usuwać tagi może tylko właściciel (tagi są wydaniami).
  - [ ] Współpracownicy: nikt z prawem zapisu; inni przez pull requesty z forków. Ktoś z prawem zapisu w przyszłości:
    tylko rola bez prawa do merge.
  - [ ] GitHub Actions wyłączone, dopóki nie ma CI; po włączeniu token tylko do odczytu i zgoda na workflow z forków.
  - [ ] 2FA na koncie; *Secret scanning* i *Push protection* włączone.
  - [ ] Wiki i Projects wyłączone, jeśli nie są używane.
  - [ ] Krótki akapit w README: zgłoszenia i pull requesty mile widziane, o tym, co wchodzi do projektu, decyduje
    autor.
- [ ] Publiczne repo to nowe repo z jednym pierwszym commitem (0.1.0), bez historii; to repo zostaje prywatne. Przed
  przeniesieniem sprawdzić bieżące pliki: bez haseł Wi-Fi, kluczy testowych, adresów wewnętrznych, osobistych ścieżek
  i odwołań do zamkniętego kodu.
- [ ] Brak sekretów w kodzie i konfiguracji domyślnej.
- [x] README: opis ekosystemu, ograniczenia bez serwera, możliwość własnego serwera.
- [x] README: link do strony Imp Cauldron.
