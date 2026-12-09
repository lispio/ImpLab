# Imp Lab — przygotowanie środowiska (Linux)

*[English version](getting-started.en.md)*

Instrukcja prowadzi od czystego systemu do zbudowania i wgrania przykładowej aplikacji Zephyr na płytkę
**Seeed XIAO ESP32-C6** oraz uruchomienia jej bez płytki (`native_sim`).

## Założenia

- **System:** Ubuntu 24.04 LTS (x86_64). Na innych dystrybucjach nazwy pakietów z punktu 1 mogą się różnić.
- **Zainstalowane:** tylko VS Code. Wszystko inne instaluje ta instrukcja.
- **Wersja Zephyr:** v4.5.0 (ustawiona w [`west.yml`](../west.yml)).
- **Miejsce na dysku:** kilka GB (Zephyr, moduły, kompilator).
- **Połączenie z internetem** przez cały czas instalacji.

## Katalog roboczy

Repo Imp Lab i Zephyr leżą **obok siebie** w jednym **katalogu roboczym**. Jego nazwę i miejsce wybierasz
sam — w instrukcji nazywa się `implab-ws`, a w opisach `<katalog-roboczy>`. Nic z Zephyr nie trafia do repo Imp Lab.

```text
<katalog-roboczy>/
├── .venv/                # środowisko Pythona
├── .west/                # konfiguracja west (tworzona automatycznie)
├── ImpLab/               # repo Imp Lab — zawiera west.yml; tylko tu jest kod projektu
├── zephyr/               # Zephyr RTOS (pobierany przez west)
├── modules/              # moduły Zephyr: HAL Espressif, LVGL, mbedTLS, … (pobierane przez west)
├── bootloader/           # MCUboot (pobierany przez west, firmware go nie używa)
└── build/                # wyniki budowania
```

Jakie wersje i moduły są pobierane, określa plik `ImpLab/west.yml`. Katalogów `zephyr/`, `modules/`
i `bootloader/` nie edytuje się ręcznie — `west update` może je nadpisać.

**Wszystkie polecenia od punktu 4 wykonuje się w katalogu roboczym**, chyba że napisano inaczej.

---

## 1. Pakiety systemowe

```sh
sudo apt update
sudo apt install --no-install-recommends git cmake ninja-build gperf ccache dfu-util \
  device-tree-compiler wget python3-dev python3-venv python3-tk xz-utils file make \
  gcc gcc-multilib g++-multilib libsdl2-dev libmagic1
```

Sprawdzenie:

```sh
cmake --version    # wymagane co najmniej 3.28
python3 --version  # zalecane 3.12
dtc --version      # wymagane co najmniej 1.4.6
```

## 2. Dostęp do portu USB płytki

Płytka XIAO ESP32-C6 po podłączeniu przez USB-C jest widoczna jako `/dev/ttyACM<n>`. Numer zależy od innych
podłączonych urządzeń, dlatego pewniejsza jest stała nazwa `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_…`.

Żeby wgrywać firmware bez `sudo`, użytkownik musi należeć do grupy `dialout`:

```sh
sudo usermod -aG dialout $USER
```

**Wyloguj się i zaloguj ponownie** (albo uruchom ponownie komputer), żeby zmiana zaczęła działać. Sprawdzenie:

```sh
groups    # na liście powinno być: dialout
```

## 3. Katalog roboczy i repo Imp Lab

W wybranym miejscu (np. w katalogu domowym) utwórz katalog roboczy i pobierz do niego repo:

```sh
mkdir implab-ws
cd implab-ws
git clone https://github.com/lispio/ImpLab.git
```

## 4. Środowisko Pythona i west

```sh
python3 -m venv .venv
source .venv/bin/activate
pip install west "ninja>=1.13"
```

`ninja` z PyPI jest nowsze niż systemowe; od wersji 1.13 słucha limitu buildów Twistera (punkt 10,
„Obciążenie komputera”).

Sprawdzenie:

```sh
west --version
ninja --version    # 1.13 lub nowsze
```

**Środowisko trzeba aktywować w każdym nowym terminalu** przed pracą z projektem:

```sh
cd <katalog-roboczy>
source .venv/bin/activate
```

(Terminal w VS Code robi to automatycznie — punkt 10.)

## 5. Pobranie Zephyr i modułów

```sh
west init -l ImpLab
west update
```

- `west init -l ImpLab` tworzy obszar roboczy west na podstawie manifestu z repo Imp Lab.
- `west update` pobiera Zephyr i moduły wymienione w `ImpLab/west.yml`. Może to potrwać kilka–kilkanaście minut.

## 6. Zależności Pythona i rejestracja Zephyr w CMake

```sh
west packages pip --install
west zephyr-export
```

## 7. Kompilator (Zephyr SDK)

ESP32-C6 to układ RISC-V, więc wystarczy kompilator `riscv64-zephyr-elf`:

```sh
cd zephyr
west sdk install -t riscv64-zephyr-elf
cd ..
```

SDK jest instalowane w katalogu domowym użytkownika. Inne kompilatory (dla innych płytek) można doinstalować
później — `west sdk install --help`.

Do budowania bez płytki (`native_sim`) SDK nie jest potrzebne — używany jest systemowy `gcc` z punktu 1.

## 8. Pliki binarne Espressif

Obsługa radia (Wi-Fi, BLE) w ESP32 wymaga plików binarnych producenta:

```sh
west blobs fetch hal_espressif
```

## 9. Test: przykładowa aplikacja

### 9.1 Bez płytki (`native_sim`)

```sh
west build -p -b native_sim zephyr/samples/hello_world -d build/sim
./build/sim/zephyr/zephyr.exe
```

Oczekiwany wynik — m.in. linia:

```text
Hello World! native_sim/native
```

Zatrzymanie: `Ctrl+C`.

### 9.2 Na płytce XIAO ESP32-C6

Podłącz płytkę przez USB-C.

```sh
west build -p -b xiao_esp32c6/esp32c6/hpcore zephyr/samples/hello_world -d build/xiao
west flash -d build/xiao
(cd build/xiao && west espressif monitor)
```

- `west flash` i `west espressif monitor` same wyszukują port z układem ESP32-C6. Przy szukaniu resetują płytkę.
- `west espressif monitor` nie ma opcji wyboru katalogu budowania: szuka go w `./build` albo w bieżącym
  katalogu. Dlatego monitor uruchamia się z wnętrza `build/xiao` (nawiasy sprawiają, że po zamknięciu monitora
  terminal wraca do katalogu roboczego). Plik `zephyr.elf` monitor znajduje wtedy sam.
- Port można też podać ręcznie opcją `-p`, najlepiej stałą nazwą:

  ```sh
  ls -l /dev/serial/by-id/    # płytka: usb-Espressif_USB_JTAG_serial_debug_unit_…
  (cd build/xiao && west espressif monitor -p /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_*)
  ```

Oczekiwany wynik w monitorze — m.in. linie:

```text
*** Booting Zephyr OS build v4.5.0 ***
Hello World! xiao_esp32c6/esp32c6/hpcore
```

Jeśli ich nie widać, naciśnij na płytce **RESET**: aplikacja mogła wypisać tekst, zanim monitor się podłączył.

Wcześniej pojawia się komunikat `SHA-256 comparison failed … Attempting to boot anyway...`. Jest spodziewany
przy każdym starcie: płytka startuje bez bootloadera MCUboot („ESP Simple boot”), obraz jest budowany bez sumy
SHA-256, a ROM układu i tak ją porównuje i uruchamia obraz.

Zamknięcie monitora: `Ctrl+]`.

### 9.3 Kilka płytek podłączonych naraz

Każda płytka ma w `/dev/serial/by-id/` stałą, unikalną nazwę z adresem MAC układu:

```sh
ls -l /dev/serial/by-id/
```

```text
usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00 -> ../../ttyACM1
usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:02-if00 -> ../../ttyACM2
```

Numer `ttyACM` może się zmieniać po każdym podłączeniu, nazwa z MAC — nie. Dzięki niej konkretną płytkę
rozpoznasz zawsze (np. po naklejce z końcówką MAC).

Automatyczne wykrywanie w `west flash` i `west espressif monitor` wybiera **pierwszą** znalezioną płytkę
z ESP32-C6. Przy kilku płytkach trzeba wskazać port:

```sh
west flash -d build/xiao --esp-device /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00
(cd build/xiao && west espressif monitor -p /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00)
```

Przy dłuższej pracy z jedną płytką port można ustawić raz dla całego terminala. `west flash` czyta zmienną
`ESPTOOL_PORT`, monitor jej nie czyta, więc dostaje ją przez `-p`:

```sh
export ESPTOOL_PORT=/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00
west flash -d build/xiao
(cd build/xiao && west espressif monitor -p $ESPTOOL_PORT)
```

W VS Code wybór płytki z listy zapewniają zadania z punktu 10.6.

## 10. VS Code

1. **Otwórz folder** `<katalog-roboczy>/ImpLab` (File → Open Folder).
2. **Zainstaluj zalecane rozszerzenia** (lista w [`.vscode/extensions.json`](../.vscode/extensions.json)):

   | Nazwa | Wydawca | Identyfikator |
   |---|---|---|
   | C/C++ | Microsoft | `ms-vscode.cpptools` |
   | Python | Microsoft | `ms-python.python` |
   | YAML | Red Hat | `redhat.vscode-yaml` |
   | CMake | twxs | `twxs.cmake` |
   | nRF DeviceTree | Nordic Semiconductor | `nordic-semiconductor.nrf-devicetree` |
   | nRF Kconfig | Nordic Semiconductor | `nordic-semiconductor.nrf-kconfig` |
   | Serial Monitor | Microsoft | `ms-vscode.vscode-serial-monitor` |
   | Tasks | actboy168 | `actboy168.tasks` |

   Jeden z czterech sposobów:
   - kliknij **Install** w powiadomieniu, które VS Code pokazuje po otwarciu folderu;
   - `Ctrl+Shift+X` → wpisz `@recommended` → ikona chmurki przy *Workspace Recommendations*
     (*Install Workspace Recommended Extensions*);
   - pojedynczo: `Ctrl+Shift+X` → wpisz `@id:` i identyfikator, np. `@id:ms-vscode.cpptools`;
   - z terminala, w katalogu `ImpLab`:

     ```sh
     python3 -c 'import json; print("\n".join(json.load(open(".vscode/extensions.json"))["recommendations"]))' \
       | xargs -L1 code --install-extension
     ```
3. **Wyłącz w tym projekcie PlatformIO i ESP-IDF**, jeśli są zainstalowane: prawy przycisk na rozszerzeniu →
   *Disable (Workspace)*. Oba przejmują podpowiedzi C/C++ i port szeregowy, co koliduje z Zephyr.
4. **Wybierz interpreter Pythona**: `Ctrl+Shift+P` → *Python: Select Interpreter* → `../.venv/bin/python`.
   Od tej chwili terminal w VS Code automatycznie aktywuje środowisko z punktu 4.
5. Podpowiedzi i nawigacja po kodzie C korzystają z pliku `compile_commands.json`, który powstaje przy każdym
   budowaniu. Ustawienia projektu ([`.vscode/settings.json`](../.vscode/settings.json)) wskazują na build
   z punktu 9.2 (`../build/xiao`, ścieżka względna od `ImpLab`).
6. **Zadania (tasks).** Plik [`.vscode/tasks.json`](../.vscode/tasks.json) jest w repo, więc VS Code wczytuje
   go sam po otwarciu folderu — nic nie trzeba dodawać. Z rozszerzeniem *Tasks* zadania są przyciskami
   na dolnym pasku stanu:

   | Przycisk | Zadanie | Co robi |
   |---|---|---|
   | **Imp Lab** | — | otwiera listę wszystkich zadań projektu |
   | **Boards** | `Imp Lab: list boards` | pokazuje podłączone płytki Espressif i ich porty |
   | **Build** | `Imp Lab: build (XIAO ESP32-C6)` | pokazuje listę aplikacji: *Imp Nexus*, *Imp Nexus + web page and own network (web.conf)* (z dodatkiem), *Imp Nexus without a screen: web page, card reader and AHT10 (web.conf, headless.conf, headless.overlay)* (wersja bez ekranu), *Imp Nexus + web.conf, measurement: memory and stacks in the log (stacks.conf, web_probe.conf)* (build pomiarowy), *Imp Nexus, measurement: stacks in the log (stacks.conf)*, *Imp Nexus, measurement: TLS client memory (tls_probe.conf)*, typy węzłów (np. *node IL-TH1 (temperature and humidity, AHT10)*) i ich warianty pomiarowe (*node IL-TH1, measurement: link every minute (link.conf)*: raport łącza co minutę, *node IL-TH1, measurement: stacks in the log (stacks.conf)*); co włącza każda pozycja: [warianty builda](firmware.md#warianty-builda); buduje wybraną do `build/xiao`. Nowy typ węzła dopisuje się do listy `app` w `tasks.json` |
   | **UI on PC** | `Imp Lab: UI on PC` | buduje Imp Nexus dla `native_sim/native/64` i otwiera jego ekran (480×320) w oknie; mysz działa jak dotyk; zamknięcie: zamknij okno albo `Ctrl+C` w terminalu zadania |
   | **Test** | `Imp Lab: test (native_sim)` | uruchamia Twistera: testy na `native_sim` i budowanie aplikacji na wszystkie płytki (wyniki w `build/twister`), potem sprawdza bilans pamięci (RAM ≤ 90%, sterta libc dla mbedTLS co najmniej 72 KB, obraz mieści się w slocie aktualizacji) i porównuje [kody](codes.md) z `errors.h` |
   | **Analyze** | `Imp Lab: analyze` | analiza statyczna kodu Imp Lab analizatorem GCC (wyniki w `build/analyze`); zgłasza tylko uwagi w kodzie Imp Lab |
   | **Coverage** | `Imp Lab: coverage` | testy na `native_sim` z pomiarem pokrycia i raport HTML kodu Imp Lab (`build/coverage/report/index.html`); osobno od **Test**, bo trwa dłużej. `gcovr` przychodzi z wymaganiami Zephyra ([pokrycie](firmware.md#pokrycie-testami)) |
   | **Test on board** | `Imp Lab: test on board` | wgrywa testy na wybraną płytkę i odczytuje wyniki (w `build/twister-board`); potem trzeba ponownie wgrać aplikację (**Flash**) |
   | **Flash** | `Imp Lab: flash` | wgrywa `build/xiao` na wybraną płytkę |
   | **Monitor** | `Imp Lab: monitor` | otwiera monitor wybranej płytki |
   | **Flash + Monitor** | `Imp Lab: flash + monitor` | wgrywa i od razu otwiera monitor tej samej płytki |

   Bez rozszerzenia te same zadania uruchamia się przez `Ctrl+Shift+P` → *Tasks: Run Task*
   (budowanie także skrótem `Ctrl+Shift+B`). Nazwy i ikony przycisków ustawia `options.statusbar`
   w `tasks.json`, a nazwę przycisku z listą — `tasks.statusbar.select.label` w `settings.json`.

   - Zadania działają w katalogu roboczym i same używają środowiska Pythona z `.venv` — nie trzeba go aktywować.
   - Płytkę wybiera skrypt [`scripts/select-board.sh`](../scripts/select-board.sh). Przy jednej płytce
     wybiera ją sam. Przy kilku wyświetla w terminalu zadania listę:

     ```text
     1) usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00
     2) usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:02-if00
     Select a board (number):
     ```

     Wpisz numer i naciśnij `Enter` (najpierw kliknij w terminal zadania, jeśli nie jest aktywny).
   - Monitor zamyka się jak zwykle: `Ctrl+]`.
   - **Obciążenie komputera.** Zadania **Test**, **Analyze**, **Coverage** i **Test on board** działają z niskim
     priorytetem (`nice -n 19`). Gdy w tym czasie pracujesz w innych programach, zadania im ustępują i trwają dłużej.
     Gdy komputer nic innego nie robi, działają pełną szybkością. Do tego budują najwyżej `IMPLAB_JOBS` rzeczy naraz,
     domyślnie połowę rdzeni procesora zaokrągloną w górę (`(nproc + 1) / 2`, np. 3 przy 5 rdzeniach,
     [`scripts/jobs.sh`](../scripts/jobs.sh)). Inną liczbę ustawia się na danym komputerze, w pliku startowym powłoki
     (`~/.profile` dla bash, `~/.zshrc` dla zsh):

     ```sh
     export IMPLAB_JOBS=8
     ```

     VS Code wczytuje ją przy starcie, więc po zmianie trzeba go zamknąć i otworzyć ponownie. Mniejsza
     liczba mniej obciąża procesor i zajmuje mniej pamięci RAM, ale testy trwają dłużej. Większa (najwyżej
     liczba rdzeni) przyspiesza testy, ale komputer może w tym czasie zwalniać. Przy małej ilości RAM
     wybierz mniejszą liczbę. Ta sama zmienna działa przy uruchamianiu z terminala, np.
     `IMPLAB_JOBS=4 ImpLab/scripts/analyze.sh`. Limit obejmuje wszystkie buildy Twistera razem tylko
     z `ninja` 1.13 lub nowszym (punkt 4); ze starszym każdy build używa wszystkich rdzeni.
   - Skrót klawiszowy do zadania można dodać w *File → Preferences → Keyboard Shortcuts* →
     ikona *Open Keyboard Shortcuts (JSON)*, np.:

     ```json
     { "key": "ctrl+alt+f", "command": "workbench.action.tasks.runTask", "args": "Imp Lab: flash + monitor" }
     ```

### Wyniki zadań Test i Analyze

Na końcu terminala zadania jest jego wynik. `terminated with exit code: 1` oznacza, że coś trzeba
poprawić. Przyczyna jest **wyżej** w wyniku, nie w ostatnich liniach: tam jest tylko ostatni projekt.
Bez tej linii (albo z `exit code: 0`) wszystko przeszło.

#### Analyze

Każdy projekt (aplikacja albo test) ma swój blok, np.:

```text
== app/nodes/IL-TH1
   not analyzed (build stopped in Zephyr or a module, not ours): src/bignum_core.c adv.c
   /home/.../ImpLab/lib/node/node.c:229:85: warning: stack-based buffer over-read [CWE-126] [-Wanalyzer-out-of-bounds]
   (findings in Zephyr and modules, not ours: 4)
```

| Linia | Znaczenie | Co zrobić |
|---|---|---|
| `no findings in Imp Lab code` | w kodzie Imp Lab nie ma uwag | nic |
| `.../ImpLab/<plik>:<linia>:<kolumna>: warning: ...` | uwaga analizatora w kodzie Imp Lab; analiza nie przechodzi | poprawić, kroki poniżej |
| `build failed, see <log>` | projekt nie zbudował się z analizatorem (błąd kompilacji, a nie uwaga analizatora) | otworzyć podany log i szukać pierwszego `error:`; ten sam błąd zwykle pokaże też **Test** |
| `not analyzed (build stopped in Zephyr or a module, not ours): ...` | plik Zephyr albo modułu nie zbudował się z analizatorem: analizator sam się wysypał (np. `adv.c`, Bluetooth w Zephyr) albo moduł zamienia uwagi analizatora na błędy (mbedTLS buduje z `-Werror`, np. `bignum_core.c`, `asn1write.c`); pliki Imp Lab są sprawdzone, a zwykłe buildy tego nie dotyczą | nic; po aktualizacji Zephyr lub SDK sprawdź, czy lista plików się nie zmieniła |
| `(findings in Zephyr and modules, not ours: N)` | uwagi w kodzie Zephyr i modułów, tylko liczone | nic |

Uwaga w kodzie Imp Lab:

1. Otwórz log projektu `build/analyze/<projekt>.log`; w nazwie `/` zmienia się w `_`, np. `app/nodes/IL-TH1`
   → `build/analyze/app_nodes_IL-TH1.log` (w VS Code: `Ctrl+P` i nazwa pliku).
2. Wyszukaj (`Ctrl+F`) miejsce z linii uwagi, np. `node.c:229`. Pod nią analizator pokazuje **ścieżkę
   zdarzeń** `(1)`, `(2)`, …: którymi gałęziami `if` i ile razy przez pętlę przeszedł, zanim doszedł do
   problemu. Na końcu są linie `note:` z opisem, np. jaki rozmiar ma tablica i który bajt jest czytany.
3. Przejdź tę ścieżkę w kodzie i oceń, czy taki przebieg jest możliwy:
   - **możliwy**: to prawdziwy błąd. Popraw go, a jeśli się da, dodaj test, który by go wykrył;
   - **niemożliwy**, bo pilnuje tego kod w innym pliku albo pętla nigdy nie robi tylu obrotów:
     analizator widzi naraz tylko jeden plik i gubi się w pętlach o zmiennej liczbie obrotów. Najpierw
     pokaż mu warunek w tym miejscu w prosty sposób (np. stała granica w warunku pętli, sprawdzenie
     przed użyciem) i dopisz komentarz dlaczego. Gdy to nie pomaga, wyłącz **tylko to jedno**
     ostrzeżenie i **tylko w tym miejscu** (`#pragma GCC diagnostic push` / `ignored "-W..."` / `pop`,
     nazwa ostrzeżenia jest w nawiasie kwadratowym w linii uwagi), z komentarzem, dlaczego to fałszywy
     alarm. Przykład: `implab_node_measure()` w [`lib/node/node.c`](../lib/node/node.c). Nie wyłączaj
     ostrzeżeń dla całego pliku ani projektu.
4. Uruchom **Analyze** ponownie. W bloku projektu powinno być `no findings in Imp Lab code`.

Numer linii dotyczy pliku z chwili analizy; po zmianach w pliku może się przesunąć.

#### Test

Na końcu jest podsumowanie Twistera, np.:

```text
INFO    - 17 of 30 executed test configurations passed (56.67%), 5 built (not run), 0 failed, 8 errored, ...
INFO    - The following issues were found (showing the top 10 items):
INFO    - 1) implab.nexus on xiao_esp32c6/esp32c6/hpcore (zephyr/gnu) error (Build failure - error: ...)
```

- `failed`: test się zbudował i uruchomił, ale któryś przypadek testowy nie przeszedł;
- `errored`: nie udało się zbudować (błąd kompilacji, Kconfig albo CMake);
- `built (not run)`: buildy dla płytki, normalne (na płytce testy uruchamia **Test on board**);
- `filtered`: scenariusz nie dotyczy tej platformy, normalne.

Przy błędzie:

1. Lista `The following issues were found` podaje scenariusz, platformę i krótki powód. Pełne logi
   są w katalogu scenariusza w `build/twister/<platforma>/.../<scenariusz>/`. Ścieżkę do niego
   Twister wypisuje wyżej, w linii `INFO - .../build.log` przy danym scenariuszu.
2. `build.log` (błąd budowania): szukaj **pierwszego** `error:`, bo kolejne są często tylko jego
   skutkiem. Przy `CMake Error ... kconfig.cmake` przyczyna jest wyżej, w liniach od `kconfig.py`
   (np. `Dependency loop`, nieznana opcja).
3. `handler.log` (test nie przeszedł): szukaj `FAIL`; obok jest nazwa przypadku testowego, plik
   i linia asercji, która nie przeszła.
4. Jeden scenariusz można powtórzyć osobno, szybciej niż całość. Komendę podaje koniec wyniku,
   np. `west twister -p native_sim/native -s implab.lib.sensors`.

Po Twisterze `check-budget.sh` sprawdza bilans pamięci: przy każdej pozycji `OK`, a gdy się nie mieści, `OVER LIMIT`
(RAM), `TOO SMALL` (sterta libc poniżej 72 KB, za mało dla mbedTLS) albo `DOES NOT FIT` (obraz w slocie aktualizacji).
Wtedy trzeba zmniejszyć zużycie pamięci (stosy, bufory, wyłączone opcje); opis bilansu: [firmware](firmware.md).

Na końcu `check-codes.py` porównuje listę kodów w [kodach](codes.md) z `include/implab/errors.h` i kończy się
`OK` albo listą różnic (brakujący kod, inny tekst, waga). Wtedy trzeba poprawić tabelę w `doc/codes.md` i
`doc/codes.en.md` albo tekst w `errors.h`.

---

## 11. ImpFamiliar (opcjonalnie)

ImpFamiliar (`familiar`) to narzędzie wiersza poleceń w katalogu [`familiar/`](../familiar/) tego repo: ta sama
praca co zadania VS Code (build, wgrywanie, monitor, testy, sprawdzenia) z dowolnego terminala, z własną kolekcją
płytek i ich rolami. Ma własną licencję (Apache-2.0) i własną dokumentację:
[pierwsze kroki](../familiar/doc/getting-started.pl.md). Zadania VS Code zostają bez zmian; familiar je uzupełnia.

Zainstaluj go w środowisku Pythona katalogu roboczego (krok 4), w katalogu roboczym:

```sh
source .venv/bin/activate
pip install -e ImpLab/familiar
cd ImpLab
familiar doctor               # czy wszystko jest: programy, ścieżki, dostęp do portów
familiar run                  # polecenia Imp Lab z ImpLab/familiar.toml
familiar run build --list     # warianty builda, te same co na liście zadania Build
```

[`familiar.toml`](../familiar.toml) to konfiguracja familiar dla Imp Lab: warianty builda, polecenia i typ płytki
XIAO ESP32-C6. Warianty builda są wymienione w nim i w zadaniu Build; `familiar run check` porównuje obie listy
(`scripts/check-variants.py`) razem z pozostałymi sprawdzeniami repo.

## Pierwsze uruchomienie

Od gotowego środowiska (punkty 1–10) do pierwszych odczytów na karcie. Potrzebne są: XIAO ESP32-C6 z modułem ekranu
(Imp Nexus), druga XIAO ESP32-C6 z czujnikiem AHT10 (węzeł) i karta SD.

1. **Karta SD:** sformatuj ją na komputerze jako FAT32 (MBR albo bez tablicy partycji). Imp Nexus nigdy sam nie formatuje
   karty ([karta](devices.md#zapis)).
2. **Imp Nexus, sprzęt:** podłącz moduł ekranu według przydziału pinów i włóż kartę
   ([sprzęt, Imp Nexus](hardware.md#imp-nexus)).
3. **Imp Nexus, firmware:** zadanie **Build**, pozycja *Imp Nexus*, potem **Flash + Monitor**
   ([punkt 10](#10-vs-code)). Wersja ze stroną lokalną: krok 9.
4. **Imp Nexus, pierwsza konfiguracja:** na ekranie strefa czasowa i czas (albo Wi-Fi, wtedy czas z SNTP), PIN i nazwa
   Imp Nexus ([pierwsza konfiguracja](devices.md#pierwsza-konfiguracja)).
5. **Węzeł, sprzęt:** AHT10 do 3V3, GND, SDA (D4) i SCL (D5) ([sprzęt, węzeł](hardware.md#węzeł-il-th1)).
6. **Węzeł, firmware:** zadanie **Build**, pozycja *node IL-TH1 (temperature and humidity, AHT10)*, potem
   **Flash + Monitor**. Z logu przy starcie zapisz `node_uuid`; dioda miga, bo węzeł czeka na dołączenie.
7. **Dołączenie:** na Imp Nexus *Settings → Nodes → Add node* (okno 2 min) i wybór węzła z tym samym `node_uuid`
   co w logu ([dołączanie](devices.md#dołączanie-węzła)). Dioda gaśnie.
8. **Odczyty:** kafelek węzła na ekranie głównym ([ekran główny](devices.md#ekran-główny)); dane na karcie
   w `IMPLAB/DATA/<rok>/<data>.CSV`, zdarzenia w `IMPLAB/EVENTS.CSV` ([format karty](card.md#2-karta-i-pliki)).
9. **Opcjonalnie strona lokalna:** zbuduj pozycję *Imp Nexus + web page and own network (web.conf)* i włącz
   *Settings → Network → Web page*. Przeglądarka ostrzeże o certyfikacie self-signed; jego odcisk porównasz z ekranem
   ([strona lokalna](devices.md#strona-lokalna)).

Gdy coś nie działa: [problemy ze środowiskiem](#problemy), [błędy dołączania](devices.md#błędy-dołączania),
[kody](codes.md).

## Codzienna praca

```sh
cd <katalog-roboczy>
source .venv/bin/activate    # w zwykłym terminalu (w VS Code automatycznie)
west update                  # po każdej zmianie west.yml
```

## Problemy

| Objaw | Rozwiązanie |
|---|---|
| `west: command not found` | nieaktywne środowisko Pythona — w katalogu roboczym `source .venv/bin/activate` |
| `Permission denied: /dev/ttyACM…` | brak grupy `dialout` albo brak ponownego zalogowania (punkt 2) |
| brak płytki w `ls -l /dev/serial/by-id/` po podłączeniu | inny kabel USB-C (niektóre kable tylko ładują) albo inny port USB |
| wgrano nie na tę płytkę (kilka podłączonych) | wskaż port — punkt 9.3 — albo użyj zadań z punktu 10.6 |
| `Port … is in use by another program` | port płytki ma otwarty inny program, zwykle monitor — zamknij go (`Ctrl+]`); naraz z portu może korzystać tylko jeden program |
| zadanie: `Permission denied` przy `select-board.sh` | brak prawa wykonania: `chmod +x ImpLab/scripts/select-board.sh` |
| monitor pokazuje logi, które nie pochodzą z płytki | podany port należy do innego urządzenia — sprawdź `ls -l /dev/serial/by-id/` albo pomiń `-p` |
| po wgraniu płytka nie uruchamia aplikacji (zostaje w trybie wgrywania) | `west flash -d build/xiao --reset-type watchdog-reset` |
| wgrywanie się nie udaje | przytrzymaj przycisk **BOOT**, naciśnij i puść **RESET**, puść **BOOT**, ponów `west flash` |
| `could not find build configuration` przy `west espressif monitor` | monitor uruchomiony spoza katalogu budowania — `(cd build/xiao && west espressif monitor)` |
| nowy plik w `boards/` (np. `<płytka>.conf`) nie działa | build przyrostowy nie wykrywa nowych plików konfiguracji — zbuduj od nowa: `west build -p …` (albo usuń katalog buildu) |
| błąd o brakujących plikach binarnych przy budowaniu dla ESP32 | punkt 8 — `west blobs fetch hal_espressif` |

## Zmiana wersji Zephyr

1. Zmień `revision` w `ImpLab/west.yml`.
2. Wykonaj:

   ```sh
   west update
   west packages pip --install
   west blobs fetch hal_espressif
   ```

3. Jeśli nowa wersja wymaga innego SDK (plik `zephyr/SDK_VERSION`), zainstaluj je jak w punkcie 7.
4. Zbuduj i sprawdź na płytce przykład z punktu 9.
5. Sprawdź, czy wyłączone ostrzeżenia analizatora są jeszcze potrzebne (nowsze GCC lepiej analizuje kod):

   ```sh
   grep -rn "pragma GCC diagnostic ignored" ImpLab/lib ImpLab/app
   ```

   Usuń pragmę i uruchom **Analyze**; jeśli uwaga nie wraca, zostaw ją usuniętą.
