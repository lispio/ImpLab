# Imp Lab

*[English version](../README.md)*

Imp Lab to otwarte oprogramowanie (firmware) i projekt sprzętu małych urządzeń IoT, które **monitorują warunki**:
mierzą, zapisują odczyty i ostrzegają, gdy warunki wyjdą poza ustawione granice.

> **Status: 0.1.0, pierwsze wydanie: wczesne, ale działające.** Imp Nexus i jeden typ węzła działają na XIAO ESP32-C6,
> w pełni offline; serwera jeszcze nie ma. Sprawdzone na jednym zestawie, więc mogą zdarzyć się niedoróbki.
> Ostrzeżenia tylko informują: nie polegaj wyłącznie na Imp Lab tam, gdzie awaria może narobić szkód. Format karty,
> ImpTalk i kody wyników mają wersje, a zmiany idą według zasad zgodności.

## Cel

Imp Lab to otwarta (open source) część większego ekosystemu [Imp Cauldron](https://impcauldron.com/). Ma pomagać
monitorować warunki w domowym przetwórstwie. Mierzy m.in. temperaturę i wilgotność, pokazuje odczyty, zapisuje je
na karcie SD i ostrzega, gdy warunki wyjdą poza ustawione granice.

Imp Lab działa samodzielnie: **żaden serwer nie jest wymagany**. Imp Cauldron albo inny zgodny serwer tylko go
rozszerza.

Zasady:

- **Pełna funkcjonalność bez serwera.** Imp Nexus sam zbiera, przechowuje, pokazuje i eksportuje dane.
- **Serwer jest opcjonalnym rozszerzeniem**, głównie do długiego przechowywania i przetwarzania danych. Imp Nexus
  łączy się z dowolnym serwerem zgodnym z otwartym protokołem ImpSync: z Imp Cauldron, z własnym albo z serwerem
  osób trzecich.
- **Wszystkie kanały komunikacji są publiczne.** Łącze węzłów, lokalna strona i API, BLE i protokół serwera mają
  publiczne specyfikacje; żadna funkcja urządzenia nie jest dostępna wyłącznie przez zamknięte oprogramowanie.
- **Wiele płytek.** Firmware jest budowany na Zephyr RTOS i nie korzysta z funkcji dostępnych tylko u jednego
  producenta.
- **Decyduje użytkownik.** System pilnuje warunków i ostrzega, np. o przekroczeniu temperatury, ale niczego nie
  robi za użytkownika: to użytkownik podejmuje działania.
- **Dane należą do użytkownika.** Imp Nexus zapisuje wyłącznie surowe pomiary, zawsze najpierw na własnej karcie SD.
  Połączenia z serwerem jeszcze nie ma; założenie na później: serwer jest opcjonalny i nigdy nie jest potrzebny do
  podstawowego działania, więc dane mogą zostać wyłącznie u użytkownika. Jeśli użytkownik go podłączy, trafiają na
  niego tylko dane potrzebne do jego funkcji, bez danych identyfikujących osobę, a dokładną listę wysyłanych pól
  poda specyfikacja ImpSync.

Docelowy system:

- **Imp Nexus**: zasilany z sieci, z ekranem (dotyk albo enkoder) albo bez ekranu, wtedy obsługiwany z lokalnej strony;
  karta SD i własne czujniki.
- **Węzły**: wiele typów z różnymi czujnikami, zasilane z sieci albo z baterii (te śpią większość czasu); połączone
  z Imp Nexus przez BLE, a na dłuższy zasięg przez LoRa.
- **Dostęp lokalny**: ekran, lokalna strona i API przez Wi-Fi oraz BLE dla telefonów: historia, wykresy, eksport
  (CSV albo format surowy), ustawienia.
- **Serwer (opcjonalnie)**: surowe odczyty wysyłane przez ImpSync do długiego przechowywania, dostępu zdalnego
  i powiadomień.
- **Sprzęt**: sprawdzone płytki z opisem podłączenia i pinoutem, a później modele obudów do druku 3D.

## Co działa w 0.1.0

- Imp Nexus na XIAO ESP32-C6 z ekranem dotykowym, kartą SD i Wi-Fi: odczyty i zdarzenia zapisywane na karcie, wykresy
  i ostrzeżenia z progów na ekranie;
- typ węzła IL-TH1 (temperatura i wilgotność, AHT10), dołączany do Imp Nexus przez BLE, z podpisanymi wiadomościami
  ImpTalk;
- opcjonalna lokalna strona (dodatek buildu): pliki z karty SD do pobrania po zalogowaniu PIN-em.

Firmware jest budowany na [Zephyr RTOS](https://www.zephyrproject.org/) i ma działać na wielu płytkach.
Pierwszą płytką jest Seeed XIAO ESP32-C6.

## Część ekosystemu Imp Cauldron

Imp Lab to otwarta, **sprzętowa i firmware'owa** część większego projektu
**[Imp Cauldron](https://impcauldron.com/)**.

- **Imp Lab** (to repo, open source) to urządzenia: pomiary, przechowywanie danych lokalnie, ekran, lokalna strona
  i API.
- **Imp Cauldron** (osobny projekt o zamkniętym kodzie) to serwer z rozbudowanymi funkcjami, które korzystają
  z danych z urządzeń Imp Lab: długie przechowywanie, wykresy, przetwarzanie danych, sugestie i predykcje, dostęp
  zdalny i aplikacja mobilna. Podstawowe konto Imp Cauldron jest darmowe.

Specyfikacje gotowe dziś: [ImpTalk](imptalk.md) (węzły ↔ Imp Nexus), [kody wyników](codes.md) i
[format karty SD](card.md).

Co dodaje serwer: przechowywanie dłuższe, niż pozwala karta SD, dostęp spoza sieci lokalnej, powiadomienia zdalne
i przetwarzanie danych, np. predykcje.

**Możesz postawić własny serwer.** Protokół serwera jest otwarty, więc każdy może napisać zgodny serwer i podłączyć
do niego swoje urządzenia zamiast Imp Cauldron.

## Dokumentacja

Cała dokumentacja jest w katalogu `doc/`, po polsku (`nazwa.md`) i po angielsku (`nazwa.en.md`).

| Dokument | English | Zawartość |
|---|---|---|
| [Lista zmian](CHANGELOG.pl.md) | [Changelog](../CHANGELOG.md) | zmiany w każdym wydaniu, z wersjami części, protokołów i formatów |
| [Przygotowanie środowiska](getting-started.md) | [Getting started](getting-started.en.md) | środowisko, budowanie i wgrywanie krok po kroku (Linux) |
| [Architektura](architecture.md) | [Architecture](architecture.en.md) | system: zasady, elementy, przepływ i model danych, struktura repo, słownik |
| [Urządzenia](devices.md) | [Devices](devices.en.md) | Imp Nexus, węzły, ostrzeżenia |
| [Sprzęt](hardware.md) | [Hardware](hardware.en.md) | obsługiwany sprzęt i jego podłączenie: płytki, pinout Imp Nexus i węzła, czujnik, RTC |
| [Komunikacja](communication.md) | [Communication](communication.en.md) | lokalna strona Imp Nexus i jej endpointy |
| [Firmware](firmware.md) | [Firmware](firmware.en.md) | warstwy, struktura kodu, przenośność, testy i analiza statyczna, aktualizacje, dodawanie płytki |
| [Bezpieczeństwo](security.md) | [Security](security.en.md) | model bezpieczeństwa i zgłaszanie podatności |
| [ImpTalk](imptalk.md) | [ImpTalk](imptalk.en.md) | specyfikacja: wiadomości między węzłami a Imp Nexus, z wektorami testowymi |
| [Kody wyników](codes.md) | [Result codes](codes.en.md) | specyfikacja: kody `S` i `E`, ich wagi i teksty |
| [Format karty SD](card.md) | [SD card format](card.en.md) | specyfikacja: pliki na karcie Imp Nexus, z przykładem |

## Struktura repo

```text
west.yml        manifest west: wersja Zephyr i wybrane moduły
app/            aplikacje firmware: Imp Nexus i typy węzłów (app/nodes/<typ>/)
lib/, include/  kod wspólny i jego nagłówki
ui/             ekrany LVGL Imp Nexus
tests/          testy uruchamiane przez Twister (native_sim i płytki)
zephyr/         definicja modułu Zephyr (module.yml), nie kod źródłowy Zephyra;
                razem z CMakeLists.txt i Kconfig udostępnia lib/ aplikacjom i testom
scripts/        skrypty pomocnicze
familiar/       ImpFamiliar: narzędzie wiersza poleceń nad narzędziami labu (Apache-2.0, własna dokumentacja)
familiar.toml   konfiguracja ImpFamiliar dla Imp Lab: warianty builda, polecenia, typy płytek
doc/            dokumentacja (polska *.md i angielska *.en.md)
.vscode/        ustawienia, zalecane rozszerzenia i zadania VS Code
```

## Licencje

- Firmware i kod: [GPL-3.0](../LICENSE)
- ImpFamiliar (katalog `familiar/`): [Apache-2.0](../familiar/LICENSE), inna licencja niż reszta repo

Zephyr RTOS i jego moduły są pobierane osobno przez `west` i mają własne licencje (głównie Apache-2.0).
