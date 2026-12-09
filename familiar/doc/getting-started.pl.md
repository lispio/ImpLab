# ImpFamiliar — pierwsze kroki

*[English version](getting-started.md)*

Ten przewodnik opisuje ImpFamiliar 0.0.1 w obecnym stanie: profile, pliki konfiguracji, polecenia i skrypty
projektu, płytki i log każdego profilu. Rośnie z każdym nowym poleceniem.

## Spis treści

1. [Szybki start](#1-szybki-start)
2. [Instalacja](#2-instalacja)
3. [Jak działa jedno uruchomienie](#3-jak-działa-jedno-uruchomienie)
4. [Opcje globalne](#4-opcje-globalne)
5. [Polecenia](#5-polecenia)
6. [Profile](#6-profile)
7. [Pliki konfiguracji](#7-pliki-konfiguracji)
8. [Uruchamianie poleceń](#8-uruchamianie-poleceń)
9. [Płytki](#9-płytki)
10. [Log profilu](#10-log-profilu)
11. [Kody wyjścia i wynik w JSON](#11-kody-wyjścia-i-wynik-w-json)
12. [Typowe problemy](#12-typowe-problemy)
13. [Testy](#13-testy)

## 1. Szybki start

Linux, Python 3.11 lub nowszy, w środowisku wirtualnym:

```sh
pip install -e "ścieżka/do/familiar[dev]"
familiar config check
```

Pierwsze uruchomienie tworzy profil `default` i pokazuje, których plików używa:

```text
profile:        default (chosen by default)
profile file:   /home/usr/.config/familiar/profiles/default.toml
user config:    none, defaults used
project config: none found (familiar.toml here or above, or --config FILE)
configuration OK
```

Profil dla projektu, wybierany sam, gdy pracujesz w jego katalogu:

```sh
familiar profile create lab --project ~/src/moj-projekt
cd ~/src/moj-projekt
familiar config check        # profile: lab (chosen by project folder)
```

Konfiguracja projektu: plik `familiar.toml` w katalogu projektu, z poleceniami projektu:

```toml
[familiar]
format = "v1"

[[commands]]
name = "test"
help = "run the tests"
run = ["make", "test"]
```

```sh
familiar run                 # lista poleceń
familiar run test --dry-run  # co zostałoby uruchomione
familiar run test            # za pierwszym razem: pokazuje polecenia i pyta, czy ufasz plikowi
```

## 2. Instalacja

- **Python 3.11 lub nowszy** (konfigurację czyta `tomllib`, część Pythona od 3.11).
- **Jeden pakiet:** `pyserial` (porty szeregowe; instaluje się razem z familiar).
- **Środowisko wirtualne.** Na Ubuntu 24.04 system odrzuca `pip` poza środowiskiem wirtualnym. W workspace'ie Zephyra
  użyj jego środowiska (np. `~/src/.venv`), w którym jest też `west`.

```sh
pip install -e "ścieżka/do/familiar[dev]"    # [dev]: także pytest i pytest-cov do testów
```

`-e` (tryb edycji): zmiany w kodzie działają od razu, bez ponownej instalacji. Polecenie `familiar` jest dostępne,
gdy środowisko jest aktywne (`source ~/src/.venv/bin/activate`), albo jako `~/src/.venv/bin/familiar`. Działa też
`python -m familiar`.

## 3. Jak działa jedno uruchomienie

Każde uruchomienie `familiar`:

1. czyta konfigurację użytkownika `~/.config/familiar/config.toml`, jeśli istnieje;
2. tworzy profil `default`, jeśli go jeszcze nie ma;
3. wybiera profil ([profile](#6-profile));
4. znajduje i sprawdza konfigurację projektu ([pliki konfiguracji](#7-pliki-konfiguracji));
5. otwiera log profilu ([log](#10-log-profilu)) i wykonuje polecenie.

Każdy plik konfiguracji, którego używa uruchomienie, jest sprawdzany przed wykonaniem polecenia. Błąd w którymkolwiek
zatrzymuje uruchomienie z kodem 3 ([kody wyjścia](#11-kody-wyjścia-i-wynik-w-json)).

## 4. Opcje globalne

Podaje się je **przed** poleceniem: `familiar --profile lab config check`, a nie
`familiar config check --profile lab`.

| Opcja | Co robi |
|---|---|
| `--help`, `-h` | Pomoc. Także po poleceniu albo grupie: `familiar profile --help`, `familiar profile create -h`. |
| `--version` | Wypisuje `familiar 0.0.1`. |
| `--profile NAZWA` | Używa tego profilu tylko w tym uruchomieniu. Profil musi istnieć. |
| `--config PLIK` | Plik konfiguracji projektu w tym uruchomieniu, o dowolnej nazwie. Musi istnieć i być poprawną konfiguracją. |
| `--path NAZWA=KATALOG` | Ścieżka tylko w tym uruchomieniu, ważniejsza od projektu i profilu, np. `--path logs=/media/card` ([ścieżki](#ścieżki)). `KATALOG` względem bieżącego katalogu. Można podać kilka razy. |
| `--json` | Wypisuje wynik jako JSON zamiast tekstu ([JSON](#11-kody-wyjścia-i-wynik-w-json)). |
| `--debug` | Zapisuje do logu także identyfikatory: ścieżki, a później numery seryjne, adresy MAC i nazwy hostów. Wypisuje ostrzeżenie. Takiego logu nie udostępniaj publicznie bez przejrzenia. |

## 5. Polecenia

### `familiar profile list`

Wypisuje profile. `*` oznacza profil tego uruchomienia; przy profilu z katalogiem projektu widać ten katalog.

```text
* default
  lab  (project: /home/ty/src/moj-projekt)
```

### `familiar profile create NAZWA [--project KATALOG] [--project-config PLIK]`

Tworzy profil.

| Parametr | Znaczenie |
|---|---|
| `NAZWA` | Nazwa: tylko litery, cyfry, `-` i `_`. Nie może już istnieć. |
| `--project KATALOG` | Katalog projektu. W nim i w każdym katalogu poniżej ten profil wybiera się sam. Katalog musi istnieć. |
| `--project-config PLIK` | Plik konfiguracji projektu, gdy nie jest to `familiar.toml` w projekcie, np. plik o innej nazwie albo poza projektem. Jest sprawdzany przy tworzeniu profilu. |

Ścieżki są zapisywane jako bezwzględne. Plik profilu może czytać tylko jego właściciel.

### `familiar profile show [NAZWA]`

Pokazuje jeden profil: jego plik, katalog projektu i plik konfiguracji. Bez `NAZWA`: profil tego uruchomienia.

### `familiar config check`

Sprawdza każdy plik konfiguracji, którego używa uruchomienie, i pokazuje, które to pliki: profil i dlaczego został
wybrany, plik profilu, konfigurację użytkownika, konfigurację projektu, to, czy jej ufasz ([zaufanie](#zaufanie)),
i każdą ścieżkę razem z tym, skąd się wzięła ([ścieżki](#ścieżki)):

```text
path builds:   /home/ty/src/build (from default)
path scripts:  /home/ty/src/moj-projekt/scripts (from project)
path logs:     /media/card (from --path)
```

Kod 0: wszystkie poprawne.

### `familiar config trust [--yes]`

Pokazuje każde polecenie konfiguracji projektu i pyta, czy ufasz plikowi ([zaufanie](#zaufanie)). `--yes`: ufa
bez pytania, dla skryptów.

### `familiar doctor`

Sprawdza, czy środowisko profilu jest gotowe do pracy, i mówi, czego brakuje i jak to naprawić. Tylko czyta:
niczego nie instaluje, niczego nie zmienia i nie uruchamia żadnego programu, więc nie wymaga zaufania.

| Sprawdzenie | Co |
|---|---|
| Python | Wersja Pythona i to, czy jest zainstalowany `pyserial`. |
| Konfiguracja | Pliki tego uruchomienia (jak `familiar config check`) i to, czy ufasz konfiguracji projektu ([zaufanie](#zaufanie)). |
| Programy | Pierwszy argument każdego kroku poleceń oraz `read_id` i `reset` typów płytek: w `PATH` albo, dla ścieżki, plik wykonywalny. Polecenia z `shell = true` nie są sprawdzane: z napisu powłoki nie da się uczciwie wyciągnąć programów. |
| Ścieżki | Każda ścieżka projektu ([ścieżki](#ścieżki)) istnieje i jest katalogiem. |
| Porty | Podłączone porty szeregowe dają się czytać i zapisywać; jeśli nie, do której grupy dołączyć (np. `dialout`). |
| Płytki | Podłączone porty bez typu płytki, płytki z kolekcji z nieznanym typem i, gdy projekt wymienia role, podłączone płytki bez roli. |

```text
ok       python 3.12.3, pyserial 3.5
warning  familiar.toml is not trusted: its commands ask first; read its commands and trust it: familiar config trust
problem  program not found in PATH: codechecker (used by command 'analyze'); install it, or activate the virtual environment it is in
info     path builds: /home/ty/src/build does not exist yet (the first build makes it)
warning  path scripts: /home/ty/src/moj-projekt/scripts does not exist: familiar script does not work; make it, or give another folder for scripts (the profile, or --path)
ok       serial ports: 1 accessible
3 to look at: 1 problem(s), 2 warning(s)
```

- **ok**: w porządku; **info**: nic do zrobienia; **warning**: warto poprawić, praca idzie dalej (np. brak
  katalogu skryptów: skrypty są opcjonalne); **problem**: coś na pewno nie zadziała.
- Kod 1, gdy jest choć jeden problem; same ostrzeżenia dają 0.
- Błędny plik konfiguracji zatrzymuje uruchomienie przed doctorem, jak przy każdym poleceniu (kod 3, z plikiem i
  linią); błędny plik typów płytek albo kolekcji to problem na liście.
- Do logu trafia tylko podsumowanie (`doctor: 1 problem(s), 2 warning(s)`); z `--debug` także każdy komunikat.

### `familiar run [POLECENIE] [WARIANT] [opcje]`

Uruchamia polecenie z konfiguracji projektu ([uruchamianie poleceń](#8-uruchamianie-poleceń)). Bez `POLECENIE`:
lista poleceń.

| Parametr | Znaczenie |
|---|---|
| `POLECENIE` | Polecenie, po jego `name` w konfiguracji projektu. |
| `WARIANT` | Wariant, dla polecenia, które go wymaga, np. `familiar run build nexus-web`. Przy poleceniu z `needs` można go pominąć, gdy gotowy jest jeden wariant; gdy kilka, familiar pyta ([buildy](#buildy-i-inne-wyniki)). |
| `--list` | Lista poleceń; z `POLECENIE`: lista jego wariantów, a dla polecenia z `output` także to, które są zbudowane (czas, rozmiar). |
| `--built` | Tylko zbudowane warianty `POLECENIE`, np. `familiar run build --built`. |
| `--dry-run` | Pokazuje kroki z wstawionymi wartościami i katalog, w którym ruszą; nic nie uruchamia. |
| `--save [PLIK]` | Zapisuje też wyjście, każdą linię z czasem komputera ([zapisywanie](#zapisywanie-wyjścia)). |
| `--duration CZAS` | Zatrzymuje polecenie po tym czasie: `30s`, `15m`, `2h`, `2d`. |
| `--board NAZWA`, `--role ROLA`, `--port PORT` | Dla polecenia, które działa na płytce: która płytka ([wybór płytki](#wybór-płytki)). |
| `--yes` | Odpowiada „tak” bez pytania, dla skryptów: ufa nowej albo zmienionej konfiguracji i akceptuje to, co polecenie zrobi z płytką. |
| `-- ARGUMENTY` | Na samym końcu: argumenty dla polecenia z `args = true`, np. `familiar run check-card -- /media/card` ([argumenty](#argumenty-po---)). |

Opcje z wartością podaje się po `POLECENIE` i `WARIANT`: `familiar run monitor --save`, a nie
`familiar run --save monitor` (tam `monitor` byłby nazwą pliku).

### `familiar script list`, `familiar script run NAZWA [opcje] [-- ARGUMENTY]`

Skrypty projektu, w katalogu ścieżki `scripts` ([skrypty](#skrypty)).

| Polecenie | Co robi |
|---|---|
| `script list` | Pliki w katalogu skryptów, każdy z pierwszą linią, która mówi, co robi. |
| `script run NAZWA [-- ARGUMENTY]` | Uruchamia jeden skrypt z tymi argumentami, np. `familiar script run check-card -- /media/card`. `NAZWA`: nazwa pliku albo nazwa bez rozszerzenia (`check-card` dla `check-card.py`). |

`script run` przyjmuje `--dry-run`, `--save [PLIK]` i `--duration CZAS`, jak `familiar run`.

### `familiar output list [POLECENIE]`, `familiar output remove ...`

Katalogi tworzone przez polecenia projektu, np. buildy ([buildy](#buildy-i-inne-wyniki)).

| Polecenie | Co robi |
|---|---|
| `output list [POLECENIE]` | Istniejące wyniki: polecenie, wariant, katalog, rozmiar, czas ostatniej zmiany. |
| `output remove POLECENIE WARIANT...` | Usuwa wyniki tych wariantów, np. `familiar output remove build nexus-web il-th1`. |
| `output remove POLECENIE [--all]` | Wszystkie wyniki polecenia (`--all` jest potrzebne, gdy ma warianty). |
| `output remove --all` | Wyniki wszystkich poleceń. |

`output remove` pokazuje, co zostanie usunięte, i najpierw pyta; `--yes` dla skryptów, `--dry-run` pokazuje i nic
nie usuwa.

### `familiar board ...`

Płytki: podłączone porty, twoja kolekcja, typy płytek i role ([płytki](#9-płytki)).

| Polecenie | Co robi |
|---|---|
| `board list [--all]` | Podłączone płytki: nazwa, typ i rola albo podpowiedź, jak dodać nieznaną. `--all`: także płytki z kolekcji, które nie są podłączone. |
| `board types` | Typy płytek, skąd pochodzi każdy (`user` albo `project`) i jak odczytać identyfikator. |
| `board add NAZWA [--port PORT] [--type TYP] [--id ID]` | Dodaje płytkę do kolekcji. Bez `--port`: jedyna nieznana płytka, która się przedstawia. Bez `--type`: typ pasujący do jej identyfikatorów USB. `--id`: dla płytki, która się nie przedstawia. |
| `board rename NAZWA NOWA` | Nowa nazwa; role płytki we wszystkich profilach idą za nią. |
| `board remove NAZWA [--yes]` | Usuwa płytkę z kolekcji razem z jej rolami we wszystkich profilach. Najpierw pyta. |
| `board role NAZWA ROLA`, `board role NAZWA --clear` | Ustawia albo usuwa rolę płytki w profilu tego uruchomienia. |
| `board monitor [--board NAZWA \| --role ROLA \| --port PORT] [--baud N] [--save [PLIK]] [--duration CZAS] [--reset] [--yes]` | Pokazuje, co płytka wypisuje na swój port szeregowy ([monitor](#monitor)). Nigdy nie restartuje płytki, chyba że podasz `--reset`: **z `--reset` płytka się restartuje** (po twoim „tak”). |
| `board identify PORT [--type TYP] [--yes]` | Uruchamia `read_id` typu płytki, żeby odczytać identyfikator. **Przerywa pracę płytki:** najpierw mówi, co się stanie, i pyta. |

## 6. Profile

Profil to jeden zestaw konfiguracji dla jednego projektu: np. `implab` dla projektu publicznego i `prywatny-x` dla
prywatnego, każdy z własnymi ustawieniami i własnym logiem. Profile to pliki `~/.config/familiar/profiles/<nazwa>.toml`:

```toml
[familiar]
format = "v1"

[profile]
project = "/home/ty/src/moj-projekt"           # opcjonalnie
config = "/home/ty/konf/moj-projekt.toml"      # opcjonalnie

[paths]                                        # opcjonalnie: twoje ścieżki, ważniejsze od projektu ([ścieżki](#ścieżki))
builds = "/mnt/ssd/moj-projekt-buildy"
logs = "/home/ty/kopie-karty"

[roles]                                        # zapisuje familiar board role
nexus-desk = "nexus"
```

familiar sam zapisuje ten plik (`profile create`, `board role`, `board rename`, `board remove`): zmiany wprowadzone
ręcznie zostają, komentarze nie.

**Którego profilu używa uruchomienie**, w tej kolejności:

1. `--profile NAZWA`;
2. zmienna środowiskowa `FAMILIAR_PROFILE` (dla jednego terminala: `export FAMILIAR_PROFILE=lab`);
3. profil, którego katalog `project` zawiera bieżący katalog; jeśli kilka, to najgłębszy;
4. `default_profile` w `~/.config/familiar/config.toml`;
5. `default`.

Profil jest wybierany przy każdym uruchomieniu, nigdy przełączany dla całego systemu, więc kilka profili może
działać naraz, np. po jednym w każdym terminalu.

**Nazwy:** tylko litery, cyfry, `-` i `_`. Nazwa jest częścią nazw plików (profilu, jego logu), więc inne znaki są
odrzucane.

## 7. Pliki konfiguracji

Każdy plik konfiguracji to TOML i zaczyna się od:

```toml
[familiar]
format = "v1"
```

- `format` to `v` i liczba całkowita: `"v1"`, później `"v2"`, …; nowy numer tylko wtedy, gdy stare pliki przestają
  działać.
- Plik bez tego jest odrzucany: `not a familiar configuration`. Dzięki temu inny plik TOML, np. `pyproject.toml`,
  nigdy nie zostanie przez pomyłkę wzięty za konfigurację.
- Format nowszy, niż zna ta wersja familiar, jest odrzucany: plik zostaje bez zmian, trzeba zaktualizować familiar.
- Nieznana tabela albo klucz albo wartość złego typu to błąd z plikiem i linią, np.
  `familiar.toml:4: unknown key 'max_kb' in [log] (allowed: backups, max_kib)`.

### Konfiguracja użytkownika: `~/.config/familiar/config.toml`

Opcjonalna; bez niej używane są wartości domyślne.

| Klucz | Domyślnie | Znaczenie |
|---|---|---|
| `[familiar] default_profile` | — | Profil używany, gdy nic innego go nie wybiera ([profile](#6-profile)). |
| `[log] max_kib` | `1024` | Rozmiar logu profilu w KiB, po którym następuje rotacja. Co najmniej 1. |
| `[log] backups` | `3` | Ile logów po rotacji jest przechowywanych (`.1`, `.2`, …). |
| `[save] warn_after` | `"24h"` | Zapis (`--save`), który może trwać dłużej, dostaje ostrzeżenie ([zapisywanie](#zapisywanie-wyjścia)). Czas, np. `12h` albo `2d`, albo `"off"`. |

### Konfiguracja projektu

To, co definiuje projekt: jego polecenia i ich warianty ([uruchamianie poleceń](#8-uruchamianie-poleceń)), typy
płytek i role jego płytek ([płytki](#9-płytki)). Który plik:

1. `--config PLIK`;
2. `config` w profilu;
3. najbliższy `familiar.toml` w bieżącym katalogu albo w katalogu wyżej (tak jak git szuka `.git`).

Bez żadnego z nich uruchomienie działa bez konfiguracji projektu. `familiar config check` pokazuje, który plik jest
używany.

### Gdzie są pliki

| Co | Gdzie |
|---|---|
| Konfiguracja użytkownika, profile | `$XDG_CONFIG_HOME/familiar/` (domyślnie `~/.config/familiar/`) |
| Typy płytek, kolekcja płytek | `$XDG_CONFIG_HOME/familiar/board-types.toml`, `boards.toml` |
| Zaufanie | `$XDG_CONFIG_HOME/familiar/trust/<profil>.json` |
| Logi | `$XDG_STATE_HOME/familiar/` (domyślnie `~/.local/state/familiar/`) |
| Zapisane wyjście | `$XDG_DATA_HOME/familiar/<profil>/` (domyślnie `~/.local/share/familiar/<profil>/`) |

Katalogi tworzone przez familiar są dostępne tylko dla właściciela (`700`); pliki profili, kolekcja płytek, pliki
zaufania, logi i zapisane wyjście także (`600`).

## 8. Uruchamianie poleceń

Polecenia projektu to wpisy `[[commands]]` w jego konfiguracji:

```toml
[familiar]
format = "v1"

[project]
workdir = ".."        # gdzie ruszają polecenia, względem tego pliku; domyślnie: katalog tego pliku

[paths]               # katalogi, których używają polecenia, względem workdir ([ścieżki](#ścieżki))
builds = "build"      # gdzie trafiają buildy; domyślnie: "build"
scripts = "{project}/scripts"

[[variants.app]]      # zestaw wariantów o nazwie app
name = "small"        # nazwa, którą podajesz familiar run
help = "the small application"
path = "app/small"    # dowolne inne klucze: napisy dla poleceń, tu {app.path}

[[variants.app]]
name = "big"
path = "app/big"

[[commands]]
name = "build"
help = "build an application"
variant = "app"       # polecenie wymaga wariantu z zestawu app
output = "{builds}/{app.name}"    # katalog, który tworzy
run = ["west", "build", "-d", "{builds}/{app.name}", "{project}/{app.path}"]

[[commands]]
name = "test"
help = "all the tests"
low_priority = true   # najniższy priorytet CPU (nice 19): komputer zostaje używalny
steps = [
    ["west", "twister", "-j", "{cpus_half}", "-T", "{project}/tests"],
    ["python3", "{scripts}/check.py"],
]

[[commands]]
name = "lines"
help = "count the lines of the logs"
shell = true
run = "cat {workdir}/logs/*.log | wc -l"
```

`familiar run build big` uruchamia `west build -d /home/ty/src/build/big /home/ty/src/lab/app/big` w katalogu
`workdir` (`/home/ty/src`).

| Klucz polecenia | Znaczenie |
|---|---|
| `name` | Nazwa dla `familiar run`: litery, cyfry, `-` i `_`. Wymagana. |
| `help` | Jedna linia do listy poleceń. |
| `run` | Jeden krok: lista argumentów, najpierw program. |
| `steps` | Kilka kroków, uruchamianych po kolei; pierwszy nieudany kończy polecenie. Podaj `run` albo `steps`. |
| `variant` | Zestaw wariantów, którego wymaga polecenie; `familiar run POLECENIE WARIANT`. |
| `output` | Katalog, który tworzy polecenie, np. `"{builds}/{app.name}"` ([buildy](#buildy-i-inne-wyniki)). |
| `needs` | Plik, który musi istnieć, zanim polecenie ruszy, np. obraz do wgrania. |
| `board` | `true`: polecenie działa na płytce ([polecenia na płytce](#polecenia-na-płytce)). |
| `interrupts` | Z `board`: co stanie się z płytką, np. `"The board restarts with the new firmware."`; pokazywane, z pytaniem, zanim polecenie ruszy. |
| `low_priority` | `true`: uruchamia z najniższym priorytetem CPU. |
| `endless` | `true`: polecenie samo się nie kończy (monitor, `tail -f`); dla ostrzeżenia przy zapisie. |
| `args` | `true`: polecenie przyjmuje argumenty po `--` ([argumenty](#argumenty-po---)). |
| `default_args` | Z `args`: argumenty, gdy nie podasz żadnych, np. `["{logs}"]`. |
| `shell` | `true`: `run` to napis (`steps` lista napisów) dla `/bin/sh`, dla tego, co wymaga powłoki: potoków, `*`, `$(...)`. |

**Domyślnie bez powłoki.** Każdy argument trafia do programu taki, jaki jest: wartość ze spacjami, `;` albo `$`
zostaje jednym argumentem i nigdy nie jest uruchamiana jako polecenie. `shell = true` używaj tylko tam, gdzie to
potrzebne, i sam ujmuj tam wartości w cudzysłowy.

**Wartości w argumentach:**

| Wartość | Co to jest |
|---|---|
| `{project}` | Katalog pliku konfiguracji. |
| `{workdir}` | Katalog, w którym ruszają polecenia. |
| `{builds}`, `{scripts}`, `{NAZWA}` | Ścieżka: katalog na buildy i każda inna ścieżka z `[paths]` ([ścieżki](#ścieżki)). |
| `{port}`, `{board}`, `{role}` | W poleceniu z `board = true`: port płytki, jej nazwa i rola (obie puste dla płytki spoza kolekcji). |
| `{cpus}`, `{cpus_half}` | Liczba rdzeni CPU i jej połowa (co najmniej 1). |
| `{ZESTAW.KLUCZ}` | Klucz wybranego wariantu, np. `{app.path}`, `{app.name}`. |
| `{{`, `}}` | Same nawiasy klamrowe. |

Każda wartość jest sprawdzana przy czytaniu pliku: nieznana wartość albo klucz, którego brakuje w którymś
wariancie, to błąd od razu (kod 3), a nie w połowie długiego uruchomienia.

### Ścieżki

Ścieżka to katalog, którego używają polecenia, pod swoją nazwą: `{builds}` na buildy, `{scripts}` na skrypty,
`{logs}` na logi do sprawdzenia, dowolna nazwa, jakiej potrzebujesz. Dzięki temu polecenia jej nie powtarzają, a
każde miejsce zmienia się w jednym miejscu:

```toml
[paths]
builds = "build"                # względem workdir
scripts = "{project}/scripts"   # można użyć {project} i {workdir}
logs = "card"
```

Każda ścieżka pochodzi z ostatniego miejsca, które ją podaje:

1. domyślnie: `builds` to `build` w `workdir` (jedyna ścieżka z wartością domyślną);
2. `[paths]` konfiguracji projektu, względem `workdir`;
3. `[paths]` profilu: twoje własne miejsca, np. buildy na innym dysku albo logi skopiowane z karty na komputer
   (bezwzględnie albo względem `workdir`);
4. `--path NAZWA=KATALOG` dla jednego uruchomienia, względem bieżącego katalogu, np. `familiar --path
   logs=/media/card run check-card`.

Nazwy: małe litery, cyfry i `_`, nie nazwa innej wartości (`project`, `workdir`, `cpus`, `cpus_half`, `port`,
`board`, `role`). Polecenie może używać tylko ścieżek, które podaje projekt (albo profil). `familiar config check`
pokazuje każdą ścieżkę i to, skąd się wzięła. Katalog buildów, który jest `/` albo zawiera twój katalog domowy,
jest odrzucany.

### Argumenty po `--`

Polecenie z `args = true` przyjmuje argumenty po `--`; trafiają na koniec ostatniego kroku:

```toml
[[commands]]
name = "check-card"
help = "check the logs of a card"
args = true
default_args = ["{logs}"]      # bez --: te
run = ["python3", "{scripts}/check-card.py"]
```

```sh
familiar run check-card                          # python3 .../check-card.py /home/ty/src/card
familiar run check-card -- /media/card --all     # python3 .../check-card.py /media/card --all
familiar run check-card --                       # python3 .../check-card.py
```

Argumenty zastępują `default_args`, nie są do nich dokładane; `--` bez niczego za nim uruchamia bez argumentów.
Każdy argument zostaje jednym argumentem; przy `shell = true` są ujmowane w cudzysłowy dla powłoki. Polecenie bez
`args = true` odrzuca argumenty po `--`.

### Skrypty

Skrypty projektu to pliki w katalogu ścieżki `scripts` (`[paths]` projektu albo profilu, albo
`--path scripts=KATALOG`, także bez konfiguracji projektu):

```sh
familiar script list
#  check-card.py   Check the logs of an SD card.
#  check-codes.py  Check that every code is in the docs.
familiar script run check-card -- /media/card
familiar --path scripts=~/dev/moje-skrypty script run nowe-narzedzie
```

- Opis to pierwsza linia komentarza (po `#!` i linii licencji) albo pierwsza linia docstringu Pythona.
- `NAZWA` to nazwa pliku albo nazwa bez rozszerzenia, gdy ma ją tylko jeden plik. Uruchamiają się tylko pliki z
  tego katalogu: nazwa z `/` jest odrzucana. Pliki ukryte i `__pycache__` są pomijane.
- Plik wykonywalny uruchamia się taki, jaki jest; plik `.py` Pythonem familiar, plik `.sh` przez `bash`.
- Rusza w `workdir` (bez projektu: w bieżącym katalogu). Argumenty po `--` trafiają do skryptu takie, jakie są.
- Skrypty nie wymagają zaufania: katalog i skrypt wybierasz sam.

### Buildy i inne wyniki

**Wyniki.** `output` mówi, jaki katalog tworzy polecenie, dla każdego wariantu osobno. Gdy każdy wariant ma własny
katalog builda, wszystkie mogą być gotowe naraz:

```sh
familiar run build big
familiar run build small
familiar output list
#  build small  build/small  412.3 MiB  modified 2026-12-07 10:42
#  build big    build/big    298.0 MiB  modified 2026-12-07 10:51
familiar output remove build small     # jeden wariant; kilka: build small big; wszystkie z build: build --all
```

Sama lista buildów: `familiar run build --list` pokazuje każdy wariant ze stanem, `familiar run build --built`
tylko zbudowane.
`familiar output list` służy do wszystkich wyników wszystkich poleceń, np. przy sprzątaniu.

familiar usuwa tylko katalogi opisane w `output` i tylko po odpowiedzi `y`. Wynik musi leżeć wewnątrz `workdir`
albo katalogu buildów, nigdy nie może być jednym z nich, i nie może zawierać katalogu projektu ani twojego
katalogu domowego: inaczej konfiguracja jest odrzucana już przy czytaniu. Dowiązanie jest usuwane, ale nie to, na
co wskazuje; dowiązanie po drodze, które wyprowadza poza te katalogi, jest odrzucane. Sam katalog buildów może być
dowiązaniem, np. do innego dysku.

**Wymagany plik.** `needs` wskazuje plik, którego polecenie potrzebuje, np. obraz z builda:

```toml
[[commands]]
name = "flash"
variant = "app"
needs = "{builds}/{app.name}/zephyr/zephyr.bin"
run = ["west", "flash", "-d", "{builds}/{app.name}"]
```

- `familiar run flash --list` pokazuje tylko warianty, których plik istnieje, z jego czasem: buildy gotowe do
  wgrania.
- `familiar run flash` bez wariantu bierze jedyny gotowy (i mówi który) albo pyta, który, gdy gotowych jest kilka.
  Bez terminala podaj wariant.
- Brak pliku zatrzymuje uruchomienie, zanim cokolwiek ruszy, z podpowiedzią: `build/small/zephyr/zephyr.bin does
  not exist; make it with: familiar run build small`.

### Zaufanie

Konfiguracja projektu mówi, jakie programy uruchamia familiar, więc jest kodem, jak skrypt. Zanim familiar po raz
pierwszy uruchomi polecenie z pliku, pokazuje wszystkie polecenia pliku i pyta:

```text
Trust familiar.toml and let familiar run these commands in profile lab? [y/N]
```

Odpowiedź jest zapisywana dla profilu razem z SHA-256 pliku. Gdy plik się zmieni (np. po `git pull`), familiar
pyta znowu. Bez terminala (skrypt, potok) nigdy nie decyduje za ciebie: uruchomienie wymaga `--yes`, inaczej jest
odrzucane. `--dry-run` nie wymaga zaufania: niczego nie uruchamia.

### Zapisywanie wyjścia

Wyjście programów trafia do terminala na bieżąco. `--save` zapisuje je też do pliku, każdą linię z czasem komputera
na początku:

```text
2026-12-06T18:02:11.348+01:00 west build: making build/xiao
```

Bez `PLIK`: nowy plik `<polecenie>[-<wariant>]-<data>T<czas>.log` w `~/.local/share/familiar/<profil>/`.
Istniejący plik nigdy nie jest nadpisywany. Z `--save` programy piszą do potoku, nie do terminala, więc niektóre
tracą kolory.

`--duration CZAS` zatrzymuje polecenie po tym czasie, np. żeby zapisać 15 minut monitora bez zapełnienia dysku.
Program dostaje prośbę o zakończenie (SIGTERM), a po 5 sekundach jest zatrzymywany na dobre (SIGKILL). Ctrl+C
zatrzymuje go tak samo.

Nie ma górnego limitu: test 2-dniowy to `--duration 2d`. Zapis, który może urosnąć duży, dostaje jedną linię
ostrzeżenia z wolnym miejscem na dysku i rusza dalej (bez pytania, nic nie jest zatrzymywane):

- `--duration` dłuższy niż `[save] warn_after` w konfiguracji użytkownika (domyślnie `24h`);
- polecenie z `endless = true` bez `--duration`: jego plik rośnie, dopóki go nie zatrzymasz.

`warn_after = "off"` wyłącza ostrzeżenie.

## 9. Płytki

familiar zna twoje płytki dzięki trzem rzeczom, każda trzymana tam, gdzie pasuje:

| Co | Gdzie | Przykład |
|---|---|---|
| **Typ płytki**: jak familiar rozpoznaje płytkę i skąd bierze się jej identyfikator | `~/.config/familiar/board-types.toml` (piszesz go ty) albo `[[types]]` w konfiguracji projektu | `esp32c6-usb` |
| **Kolekcja**: twoja nazwa płytki, jej typ i identyfikator; jedna dla wszystkich projektów | `~/.config/familiar/boards.toml` (zapisuje go familiar) | `nexus-desk` |
| **Rola**: czym płytka jest w jednym projekcie | `[roles]` w profilu; projekt może wymienić dozwolone role | `nexus` |

Dzięki temu jedna płytka może być hubem w jednym projekcie, a węzłem testowym w innym. Płytki, na których
familiar sprawdzono na prawdziwym sprzęcie: [sprawdzone płytki](tested-boards.pl.md).

### Typy płytek

```toml
[familiar]
format = "v1"

[[types]]
name = "esp32c6-usb"
help = "ESP32-C6, built-in USB JTAG/serial"
vid = "303a"                    # identyfikatory producenta i produktu USB, szesnastkowo, jak pokazuje lsusb
pid = "1001"
id = "usb-serial"               # płytka się przedstawia: jej identyfikator to numer seryjny USB
reset = "rts"                   # jak familiar board monitor --reset ją restartuje

[[types]]
name = "ch340"
help = "a board with a CH340 USB-serial chip"
vid = "1a86"
pid = "7523"
id = "ask"                      # nie przedstawia się
id_hint = "esptool.py --port {port} read_mac"               # jak odczytujesz identyfikator
read_id = ["esptool.py", "--port", "{port}", "read_mac"]    # co uruchamia familiar board identify
read_id_resets = true           # odczyt resetuje płytkę (domyślnie: true)
```

| Klucz | Znaczenie |
|---|---|
| `name`, `help` | Nazwa typu (litery, cyfry, `-`, `_`) i jedna linia opisu. |
| `vid`, `pid` | Identyfikatory USB płytki: `lsusb` pokazuje je jako `303a:1001`. Wymagane. |
| `id` | `"usb-serial"`: płytka przedstawia się numerem seryjnym USB (np. wbudowane USB ESP32-C6, gdzie to adres MAC). `"ask"`: nie przedstawia się (np. CH340, CP2102): familiar sam nie odróżni takich płytek. Wymagany. |
| `id_hint` | Jak samodzielnie odczytać identyfikator; `{port}` to port. |
| `read_id`, `read_id_resets` | Polecenie, które uruchamia `familiar board identify`, jako lista argumentów z `{port}`, i to, czy resetuje płytkę. |
| `reset` | Jak `familiar board monitor --reset` restartuje płytkę: `"rts"` (familiar daje impuls na linii RTS portu, tak jak esptool: dla ESP32 i płytek z układem automatycznego resetu) albo polecenie jako lista argumentów z `{port}`, np. `["picotool", "reboot", "-f"]`. Bez tego klucza familiar nie restartuje płytek tego typu. |

Projekt może dostarczyć własne typy (`[[types]]` w swojej konfiguracji), np. płytkę, dla której powstał. Ta sama
nazwa typu w twoim pliku i w projekcie to błąd: zmień nazwę jednego z nich.

### Dodawanie płytek

Płytka, która się przedstawia: podłącz ją i

```sh
familiar board list
#  /dev/ttyACM0: unknown board (Espressif), type esp32c6-usb, id …; add it: familiar board add NAME --port /dev/ttyACM0
familiar board add nexus-desk
familiar board role nexus-desk nexus
familiar board list
#  /dev/ttyACM0: nexus-desk (esp32c6-usb, role nexus)
```

Od tej pory jest rozpoznawana sama, w dowolnym gnieździe USB.

Płytka, która się nie przedstawia: odczytaj jej identyfikator (adres MAC, naklejka, …) ręcznie, jak mówi
`id_hint`, albo przez `familiar board identify PORT`, i podaj go w `--id`:

```sh
familiar board add th1-balcony --port /dev/ttyUSB0 --id 58:e6:c5:00:00:00
```

Gdy taka płytka jest podłączona, `board list` pokazuje, którymi płytkami z kolekcji może być. familiar nigdy sam nie
odczytuje identyfikatora: odczyt resetuje wiele płytek. Płytki nigdy nie są rozpoznawane po gnieździe USB.

**Nazwy.** Nazwa płytki trafia do logów, jej identyfikator nie ([log](#10-log-profilu)). Nie wpisuj więc do nazwy
adresu MAC ani numeru seryjnego: nazwa typu `nexus-desk` czy `th1-balcony` jest bezpieczniejsza. familiar ostrzega,
gdy nazwa wygląda na identyfikator.

**Role.** `familiar board role NAZWA ROLA` nadaje płytce rolę w profilu tego uruchomienia. Gdy projekt wymienia
swoje role, przyjmowane są tylko one, więc literówka wychodzi od razu:

```toml
[[roles]]
name = "nexus"
help = "the hub"
```

### Wybór płytki

Każde polecenie, które działa na płytce (polecenie z `board = true`, `familiar board monitor`), wybiera ją tak samo:

| Opcja | Która płytka |
|---|---|
| `--board NAZWA` | Płytka z kolekcji o tej nazwie. |
| `--role ROLA` | Płytka z tą rolą w profilu. |
| `--port PORT` | Płytka na tym porcie, także spoza kolekcji. |
| brak | Podłączona płytka, gdy jest tylko jedna. |

Gdy pasuje więcej niż jedna płytka, familiar pyta, która. Płytki, która się nie przedstawia, nie da się odróżnić od
innych tego typu, więc familiar za każdym razem pyta, którą płytką z kolekcji jest, chyba że mówi to `--board`.
Bez terminala familiar nigdy nie zgaduje: odmawia i podpowiada, która opcja wybierze płytkę.

### Polecenia na płytce

```toml
[[variants.app]]
name = "hub"
role = "nexus"                  # build tego wariantu jest dla płytek z tą rolą

[[commands]]
name = "flash"
variant = "app"
needs = "{builds}/{app.name}/zephyr/zephyr.bin"
board = true
interrupts = "The board restarts with the new firmware: what runs on it stops."
run = ["west", "flash", "-d", "{builds}/{app.name}", "--esp-device", "{port}"]
```

```sh
familiar run flash hub --role nexus
#  familiar: nexus-desk (role nexus): The board restarts with the new firmware: what runs on it stops.
#  flash hub on nexus-desk (role nexus)? [y/N]
```

Jak wgrywać, decyduje projekt (west, esptool, picotool, openocd, …): familiar wybiera płytkę, ostrzega, pyta i
podaje poleceniu `{port}`.

- **Inna rola.** Gdy wariant ma `role`, a płytka inną, familiar to mówi („The build node is for il-th1, this board
  is nexus.”) i pyta. Nie odmawia: decydujesz ty.
- **Zajęty port.** Z portu szeregowego może naraz korzystać tylko jeden program. Przed poleceniem na płytce
  familiar sprawdza, kto ma port otwarty. Inny program: familiar mówi który i nic nie robi („close it first”).
  `familiar board monitor`: familiar proponuje go zatrzymać, po twoim „tak”; jego zapisane wyjście zostaje.

### Akcje przerywające pracę płytki

Polecenie z `interrupts`, `familiar board identify` i `familiar board monitor --reset` przerywają to, co działa na
płytce. Każde takie polecenie
najpierw mówi, co się stanie, wykonuje się dopiero po odpowiedzi `y` i zapisuje twoją decyzję w logu jako akcję
użytkownika (np. `user action: flash hub on nexus-desk (role nexus)`), żeby restart nie wyglądał później na
awarię. W skrypcie wymaga `--yes`, inaczej jest odrzucane. `--dry-run` pokazuje płytkę i kroki, nic nie uruchamia.

### Monitor

`familiar board monitor` pokazuje, co płytka wypisuje na swój port szeregowy, dla dowolnej płytki:

```sh
familiar board monitor --role nexus
familiar board monitor --board th1-balcony --save --duration 12h
```

- Tylko odczyt: nic nie jest wysyłane do płytki. Ctrl+C kończy monitor.
- **Monitor nigdy sam nie restartuje płytki.** Linux przy otwieraniu portu włącza linie DTR i RTS;
  familiar wyłącza je zaraz potem, najpierw RTS, bo wyłączone DTR przy włączonym RTS to reset płytek ESP32. Dzięki
  temu samo otwarcie portu nie restartuje płytki: to, co na niej działa, działa dalej, a monitor pokazuje to, co
  przychodzi od tej chwili.
- `--baud N`: prędkość portu, domyślnie 115200.
- `--save [PLIK]`, `--duration CZAS`: jak w `familiar run` ([zapisywanie](#zapisywanie-wyjścia)); bez `PLIK` plik
  to `monitor-<płytka>-<data>T<czas>.log`. Bez `--duration` `--save` dostaje ostrzeżenie: monitor sam się nie
  kończy.
- Gdy płytka zniknie (odłączona albo jej USB się zrestartuje), monitor kończy się kodem 1.

**`--reset`: płytka się restartuje.** Żeby zobaczyć start płytki od pierwszej linii, podaj `--reset`. Wtedy familiar
**restartuje płytkę**, a to, co na niej działa, zatrzymuje się. Dzieje się to tylko na twoje żądanie, tak, jak mówi
`reset` typu płytki ([typy płytek](#typy-płytek)):

- `reset = "rts"`: familiar najpierw otwiera port, potem restartuje płytkę, więc monitor pokazuje start od pierwszej
  linii;
- polecenie: rusza najpierw, potem familiar otwiera port (pierwsze linie startu mogą umknąć).

Jak każda akcja przerywająca pracę płytki, `--reset` najpierw mówi, co się stanie, i pyta (`--yes` w skrypcie), a
w logu zapisuje `user action: reset of <płytka> for the monitor`. Typ płytki bez `reset` jest odrzucany: familiar
nie zgaduje, jak zrestartować płytkę.

```sh
familiar board monitor --role nexus --reset
#  familiar: nexus-desk (role nexus): --reset: familiar restarts the board right after it opens the port: what runs
#  on the board stops, and the monitor shows its start from the first line.
#  Monitor with a reset on nexus-desk (role nexus)? [y/N]
```

Monitor, który dekoduje awarie (np. `west espressif monitor`), potrzebuje builda, który działa na płytce; to
polecenie projektu z `board = true` i `endless = true`. **`west espressif monitor` zawsze restartuje płytkę przy
starcie** (nie ma opcji, żeby zostawić ją działającą), więc takie polecenie potrzebuje `interrupts`, które to mówi:

```toml
[[commands]]
name = "monitor-decode"
variant = "app"
needs = "{builds}/{app.name}/zephyr/zephyr.elf"
board = true
endless = true
interrupts = "The monitor of Espressif restarts the board when it starts: what runs on the board stops."
shell = true
run = 'cd "{builds}/{app.name}" && west espressif monitor -p "{port}" --enable-address-decoding -e "{builds}/{app.name}/zephyr/zephyr.elf"'
```

## 10. Log profilu

`~/.local/state/familiar/familiar-<profil>.log`: zawsze z nazwą profilu, więc praca nad jednym projektem nigdy nie
pojawia się w logu innego.

```text
2026-12-06T18:02:11+01:00 INFO start: familiar 0.0.1, run, profile lab (chosen by project folder)
2026-12-06T18:02:11+01:00 INFO project configuration: familiar.toml
2026-12-06T18:02:14+01:00 INFO configuration trusted: familiar.toml
2026-12-06T18:02:14+01:00 INFO run: build big (1 step)
2026-12-06T18:03:40+01:00 INFO run: build big: done
2026-12-06T18:03:40+01:00 INFO end: run, exit code 0
```

- **Co trafia do logu:** to, co zrobił familiar: polecenie, profil, wynik, ostrzeżenia i twoje decyzje.
- **Co nie trafia:** wyjście programów uruchamianych przez familiar (do tego jest `--save`); sekrety (hasła,
  klucze, tokeny) nigdy.
- **Płytki** po ich nazwach z kolekcji; płytka spoza kolekcji np. jako `unknown board on /dev/ttyACM0
  (Espressif)`.
- **Identyfikatory** (ścieżki z nazwą użytkownika, numery seryjne, adresy MAC, a później nazwy hostów): tylko z
  `--debug`, jako linie `DEBUG`, łatwe do znalezienia i usunięcia przed udostępnieniem logu. Bez `--debug`
  nieudane polecenie jest zapisywane tylko z rodzajem błędu (np. `UsageError`), bo komunikat może zawierać ścieżkę.
- Rotacja według rozmiaru: `[log] max_kib` i `backups` w konfiguracji użytkownika.

## 11. Kody wyjścia i wynik w JSON

| Kod | Znaczenie |
|---|---|
| 0 | zrobione |
| 1 | polecenie się nie udało: np. krok `familiar run` zakończył się błędem albo plik nie dostał zaufania |
| 2 | złe argumenty, nieznany profil, polecenie albo płytka, albo potrzebna odpowiedź bez terminala (`--yes`) |
| 3 | brakuje pliku konfiguracji albo jest on błędny lub ma nowszy format |
| 4 | zatrzymane po czasie z `--duration` |
| 130 | zatrzymane przez Ctrl+C (jak w powłoce) |

Kody nie zmienią się w kolejnych wersjach, więc skrypty mogą na nich polegać. Komunikaty błędów trafiają na stderr
jako jedna linia zaczynająca się od `familiar:`.

`--json` wypisuje wynik jako JSON na stdout, np. `familiar --json config check`:

```json
{
  "profile": "lab",
  "chosen_by": "project folder",
  "profile_file": "/home/ty/.config/familiar/profiles/lab.toml",
  "user_config": null,
  "project_config": "/home/ty/src/moj-projekt/familiar.toml",
  "project_trusted": true,
  "paths": {
    "builds": {"path": "/home/ty/src/moj-projekt/build", "from": "default"},
    "scripts": {"path": "/home/ty/src/moj-projekt/scripts", "from": "project"}
  }
}
```

## 12. Typowe problemy

| Komunikat | Co zrobić |
|---|---|
| `error: externally-managed-environment` przy instalacji | Instaluj w środowisku wirtualnym ([instalacja](#2-instalacja)). |
| `familiar: command not found` | Aktywuj środowisko wirtualne albo użyj pełnej ścieżki (`~/src/.venv/bin/familiar`). |
| `no profile 'x' (--profile)` | Zobacz `familiar profile list`; utwórz profil: `familiar profile create x`. |
| `no profile 'x' (FAMILIAR_PROFILE)` | Zmienna środowiskowa wskazuje nieistniejący profil: `unset FAMILIAR_PROFILE` albo utwórz profil. |
| `not a familiar configuration` | Plik nie ma tabeli `[familiar]` z `format` albo `--config` wskazuje inny plik TOML. |
| `format N is newer than this familiar knows` | Plik powstał dla nowszego familiar: zaktualizuj familiar. |
| `unrecognized arguments: --profile` | Opcje globalne podaje się przed poleceniem ([opcje globalne](#4-opcje-globalne)). |
| `... needs your answer: run it in a terminal, or add --yes` | Uruchom w terminalu albo dodaj `--yes`, jeśli ufasz plikowi ([zaufanie](#zaufanie)). |
| `familiar.toml is not trusted: nothing was run` | Odpowiedziałeś nie. Sprawdź plik; uruchom ponownie, żeby znów dostać pytanie. |
| `unknown value {x}` | Polecenie używa wartości, której familiar nie zna, albo klucza innego zestawu ([wartości](#8-uruchamianie-poleceń)). |
| `step N: program not found: X` | Program nie jest zainstalowany albo nie ma go w `PATH` (np. środowisko wirtualne nie jest aktywne). |
| `the file exists already` (`--save PLIK`) | Podaj inną nazwę; familiar nigdy nie nadpisuje pliku. |
| `no board type for USB 303a:1001` | Opisz typ dla tych identyfikatorów USB w `~/.config/familiar/board-types.toml` ([typy płytek](#typy-płytek)). |
| `several unknown boards connected: give --port` | Wybierz płytkę przez `--port`; `familiar board list` pokazuje porty. |
| `does not present itself` | Odczytaj jej identyfikator i podaj go w `--id` ([dodawanie płytek](#dodawanie-płytek)). |
| `type 'x' is defined in ... too` | Ta sama nazwa typu w twoich typach płytek i w projekcie: zmień nazwę swojego. |
| `no role 'x' in familiar.toml` | Projekt wymienia swoje role: wybierz jedną z nich. |
| `no connected board fits (...)` | Żadna podłączona płytka nie ma tej nazwy ani roli: zobacz `familiar board list`. |
| `Which board? needs your answer` | Pasuje kilka płytek albo płytka się nie przedstawia: podaj `--board` albo `--port`. |
| `port ... is in use by ... close it first` | Zamknij program, który używa portu (np. inny monitor), i uruchom ponownie. |
| `... does not exist; make it with: ...` | Brakuje pliku, którego potrzebuje polecenie: uruchom polecenie z podpowiedzi. |
| `nothing ready for 'x'` | Żaden wariant polecenia nie ma jeszcze pliku z `needs`: najpierw zbuduj któryś. |
| `output ... must be a folder inside workdir or builds` | Popraw `output` w konfiguracji projektu: familiar usuwa tylko katalogi wewnątrz tych dwóch. |
| `--path X: give it as NAME=DIR` | Podaj też nazwę ścieżki, np. `--path logs=/media/card` ([ścieżki](#ścieżki)). |
| `invalid path name 'x'` | Małe litery, cyfry i `_`, nie nazwa innej wartości, np. `workdir` czy `port`. |
| `takes no arguments after --` | Polecenie nie ma `args = true` albo to polecenie familiar nie przyjmuje argumentów ([argumenty](#argumenty-po---)). |
| `no scripts folder` | Podaj ścieżkę `scripts` w `[paths]` projektu albo profilu, albo `--path scripts=KATALOG` ([skrypty](#skrypty)). |
| `... is not executable: chmod +x it, or name it .py or .sh` | Nadaj skryptowi prawo wykonania albo rozszerzenie jego języka. |
| `--reset: board type 'x' has no reset` | Dodaj `reset` do typu płytki ([typy płytek](#typy-płytek)) albo uruchom monitor bez `--reset`. |
| `the reset of ... failed: the monitor was not started` | Polecenie `reset` typu płytki się nie udało: uruchom je ręcznie, żeby zobaczyć dlaczego. |

## 13. Testy

```sh
cd ścieżka/do/familiar
python -m pytest
```

Każde uruchomienie mierzy też pokrycie (`pytest-cov`, z `[dev]`) i wypisuje linie bez testu. Nie ma progu
procentowego: pokryta linia to jeszcze nie sprawdzony wynik. Raport HTML: `python -m pytest --cov-report=html`
(katalog `htmlcov/`). Każdy test działa we własnym tymczasowym katalogu domowym, więc nie dotyka twojej konfiguracji
ani logów.
