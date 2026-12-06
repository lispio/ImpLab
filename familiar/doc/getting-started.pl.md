# ImpFamiliar — pierwsze kroki

*[English version](getting-started.md)*

Ten przewodnik opisuje ImpFamiliar 0.0.1 w obecnym stanie: profile, pliki konfiguracji, polecenia projektu i log
każdego profilu. Rośnie z każdym nowym poleceniem.

## Spis treści

1. [Szybki start](#1-szybki-start)
2. [Instalacja](#2-instalacja)
3. [Jak działa jedno uruchomienie](#3-jak-działa-jedno-uruchomienie)
4. [Opcje globalne](#4-opcje-globalne)
5. [Polecenia](#5-polecenia)
6. [Profile](#6-profile)
7. [Pliki konfiguracji](#7-pliki-konfiguracji)
8. [Uruchamianie poleceń](#8-uruchamianie-poleceń)
9. [Log profilu](#9-log-profilu)
10. [Kody wyjścia i wynik w JSON](#10-kody-wyjścia-i-wynik-w-json)
11. [Typowe problemy](#11-typowe-problemy)
12. [Testy](#12-testy)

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
5. otwiera log profilu ([log](#9-log-profilu)) i wykonuje polecenie.

Każdy plik konfiguracji, którego używa uruchomienie, jest sprawdzany przed wykonaniem polecenia. Błąd w którymkolwiek
zatrzymuje uruchomienie z kodem 3 ([kody wyjścia](#10-kody-wyjścia-i-wynik-w-json)).

## 4. Opcje globalne

Podaje się je **przed** poleceniem: `familiar --profile lab config check`, a nie
`familiar config check --profile lab`.

| Opcja | Co robi |
|---|---|
| `--help`, `-h` | Pomoc. Także po poleceniu albo grupie: `familiar profile --help`, `familiar profile create -h`. |
| `--version` | Wypisuje `familiar 0.0.1`. |
| `--profile NAZWA` | Używa tego profilu tylko w tym uruchomieniu. Profil musi istnieć. |
| `--config PLIK` | Plik konfiguracji projektu w tym uruchomieniu, o dowolnej nazwie. Musi istnieć i być poprawną konfiguracją. |
| `--json` | Wypisuje wynik jako JSON zamiast tekstu ([JSON](#10-kody-wyjścia-i-wynik-w-json)). |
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
wybrany, plik profilu, konfigurację użytkownika, konfigurację projektu i to, czy jej ufasz
([zaufanie](#zaufanie)). Kod 0: wszystkie poprawne.

### `familiar config trust [--yes]`

Pokazuje każde polecenie konfiguracji projektu i pyta, czy ufasz plikowi ([zaufanie](#zaufanie)). `--yes`: ufa
bez pytania, dla skryptów.

### `familiar run [POLECENIE] [WARIANT] [opcje]`

Uruchamia polecenie z konfiguracji projektu ([uruchamianie poleceń](#8-uruchamianie-poleceń)). Bez `POLECENIE`:
lista poleceń.

| Parametr | Znaczenie |
|---|---|
| `POLECENIE` | Polecenie, po jego `name` w konfiguracji projektu. |
| `WARIANT` | Wariant, dla polecenia, które go wymaga, np. `familiar run build nexus-web`. |
| `--list` | Lista poleceń; z `POLECENIE`: lista jego wariantów. |
| `--dry-run` | Pokazuje kroki z wstawionymi wartościami i katalog, w którym ruszą; nic nie uruchamia. |
| `--save [PLIK]` | Zapisuje też wyjście, każdą linię z czasem komputera ([zapisywanie](#zapisywanie-wyjścia)). |
| `--duration CZAS` | Zatrzymuje polecenie po tym czasie: `30s`, `15m`, `2h`. |
| `--yes` | Ufa nowej albo zmienionej konfiguracji bez pytania, dla skryptów. |

Opcje z wartością podaje się po `POLECENIE` i `WARIANT`: `familiar run monitor --save`, a nie
`familiar run --save monitor` (tam `monitor` byłby nazwą pliku).

## 6. Profile

Profil to jeden zestaw konfiguracji dla jednego projektu: np. `implab` dla projektu publicznego i `prywatny-x` dla
prywatnego, każdy z własnymi ustawieniami i własnym logiem. Profile to pliki `~/.config/familiar/profiles/<nazwa>.toml`:

```toml
[familiar]
format = "v1"

[profile]
project = "/home/ty/src/moj-projekt"           # opcjonalnie
config = "/home/ty/konf/moj-projekt.toml"      # opcjonalnie
```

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

### Konfiguracja projektu

To, co definiuje projekt: jego polecenia i ich warianty ([uruchamianie poleceń](#8-uruchamianie-poleceń)). Płytki
dojdą w kolejnych krokach. Który plik:

1. `--config PLIK`;
2. `config` w profilu;
3. najbliższy `familiar.toml` w bieżącym katalogu albo w katalogu wyżej (tak jak git szuka `.git`).

Bez żadnego z nich uruchomienie działa bez konfiguracji projektu. `familiar config check` pokazuje, który plik jest
używany.

### Gdzie są pliki

| Co | Gdzie |
|---|---|
| Konfiguracja użytkownika, profile | `$XDG_CONFIG_HOME/familiar/` (domyślnie `~/.config/familiar/`) |
| Zaufanie | `$XDG_CONFIG_HOME/familiar/trust/<profil>.json` |
| Logi | `$XDG_STATE_HOME/familiar/` (domyślnie `~/.local/state/familiar/`) |
| Zapisane wyjście | `$XDG_DATA_HOME/familiar/<profil>/` (domyślnie `~/.local/share/familiar/<profil>/`) |

Katalogi tworzone przez familiar są dostępne tylko dla właściciela (`700`); pliki profili, zaufania, logi i zapisane
wyjście także (`600`).

## 8. Uruchamianie poleceń

Polecenia projektu to wpisy `[[commands]]` w jego konfiguracji:

```toml
[familiar]
format = "v1"

[project]
workdir = ".."        # gdzie ruszają polecenia, względem tego pliku; domyślnie: katalog tego pliku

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
run = ["west", "build", "-d", "build/{app.name}", "{project}/{app.path}"]

[[commands]]
name = "test"
help = "all the tests"
low_priority = true   # najniższy priorytet CPU (nice 19): komputer zostaje używalny
steps = [
    ["west", "twister", "-j", "{cpus_half}", "-T", "{project}/tests"],
    ["python3", "{project}/scripts/check.py"],
]

[[commands]]
name = "lines"
help = "count the lines of the logs"
shell = true
run = "cat {workdir}/logs/*.log | wc -l"
```

`familiar run build big` uruchamia `west build -d build/big /home/ty/src/lab/app/big` w katalogu `workdir`.

| Klucz polecenia | Znaczenie |
|---|---|
| `name` | Nazwa dla `familiar run`: litery, cyfry, `-` i `_`. Wymagana. |
| `help` | Jedna linia do listy poleceń. |
| `run` | Jeden krok: lista argumentów, najpierw program. |
| `steps` | Kilka kroków, uruchamianych po kolei; pierwszy nieudany kończy polecenie. Podaj `run` albo `steps`. |
| `variant` | Zestaw wariantów, którego wymaga polecenie; `familiar run POLECENIE WARIANT`. |
| `low_priority` | `true`: uruchamia z najniższym priorytetem CPU. |
| `shell` | `true`: `run` to napis (`steps` lista napisów) dla `/bin/sh`, dla tego, co wymaga powłoki: potoków, `*`, `$(...)`. |

**Domyślnie bez powłoki.** Każdy argument trafia do programu taki, jaki jest: wartość ze spacjami, `;` albo `$`
zostaje jednym argumentem i nigdy nie jest uruchamiana jako polecenie. `shell = true` używaj tylko tam, gdzie to
potrzebne, i sam ujmuj tam wartości w cudzysłowy.

**Wartości w argumentach:**

| Wartość | Co to jest |
|---|---|
| `{project}` | Katalog pliku konfiguracji. |
| `{workdir}` | Katalog, w którym ruszają polecenia. |
| `{cpus}`, `{cpus_half}` | Liczba rdzeni CPU i jej połowa (co najmniej 1). |
| `{ZESTAW.KLUCZ}` | Klucz wybranego wariantu, np. `{app.path}`, `{app.name}`. |
| `{{`, `}}` | Same nawiasy klamrowe. |

Każda wartość jest sprawdzana przy czytaniu pliku: nieznana wartość albo klucz, którego brakuje w którymś
wariancie, to błąd od razu (kod 3), a nie w połowie długiego uruchomienia.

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

## 9. Log profilu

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
- **Identyfikatory** (ścieżki z nazwą użytkownika, a później numery seryjne, adresy MAC, nazwy hostów): tylko z
  `--debug`, jako linie `DEBUG`, łatwe do znalezienia i usunięcia przed udostępnieniem logu. Bez `--debug`
  nieudane polecenie jest zapisywane tylko z rodzajem błędu (np. `UsageError`), bo komunikat może zawierać ścieżkę.
- Rotacja według rozmiaru: `[log] max_kib` i `backups` w konfiguracji użytkownika.

## 10. Kody wyjścia i wynik w JSON

| Kod | Znaczenie |
|---|---|
| 0 | zrobione |
| 1 | polecenie się nie udało: np. krok `familiar run` zakończył się błędem albo plik nie dostał zaufania |
| 2 | złe argumenty, nieznany profil albo polecenie, albo potrzebna odpowiedź bez terminala (`--yes`) |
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
  "project_trusted": true
}
```

## 11. Typowe problemy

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

## 12. Testy

```sh
cd ścieżka/do/familiar
python -m pytest
```

Każde uruchomienie mierzy też pokrycie (`pytest-cov`, z `[dev]`) i wypisuje linie bez testu. Nie ma progu
procentowego: pokryta linia to jeszcze nie sprawdzony wynik. Raport HTML: `python -m pytest --cov-report=html`
(katalog `htmlcov/`). Każdy test działa we własnym tymczasowym katalogu domowym, więc nie dotyka twojej konfiguracji
ani logów.
