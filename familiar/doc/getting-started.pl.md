# ImpFamiliar — pierwsze kroki

*[English version](getting-started.md)*

Ten przewodnik opisuje ImpFamiliar 0.0.1 w obecnym stanie: profile, pliki konfiguracji i log każdego profilu.
Rośnie z każdym nowym poleceniem.

## Spis treści

1. [Szybki start](#1-szybki-start)
2. [Instalacja](#2-instalacja)
3. [Jak działa jedno uruchomienie](#3-jak-działa-jedno-uruchomienie)
4. [Opcje globalne](#4-opcje-globalne)
5. [Polecenia](#5-polecenia)
6. [Profile](#6-profile)
7. [Pliki konfiguracji](#7-pliki-konfiguracji)
8. [Log profilu](#8-log-profilu)
9. [Kody wyjścia i wynik w JSON](#9-kody-wyjścia-i-wynik-w-json)
10. [Typowe problemy](#10-typowe-problemy)
11. [Testy](#11-testy)

## 1. Szybki start

Linux, Python 3.11 lub nowszy, w środowisku wirtualnym:

```sh
pip install -e "ścieżka/do/familiar[dev]"
familiar config check
```

Pierwsze uruchomienie tworzy profil `default` i pokazuje, których plików używa:

```text
profile:        default (chosen by default)
profile file:   /home/ty/.config/familiar/profiles/default.toml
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

Konfiguracja projektu: plik `familiar.toml` w katalogu projektu:

```toml
[familiar]
format = 1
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
5. otwiera log profilu ([log](#8-log-profilu)) i wykonuje polecenie.

Każdy plik konfiguracji, którego używa uruchomienie, jest sprawdzany przed wykonaniem polecenia. Błąd w którymkolwiek
zatrzymuje uruchomienie z kodem 3 ([kody wyjścia](#9-kody-wyjścia-i-wynik-w-json)).

## 4. Opcje globalne

Podaje się je **przed** poleceniem: `familiar --profile lab config check`, a nie
`familiar config check --profile lab`.

| Opcja | Co robi |
|---|---|
| `--help`, `-h` | Pomoc. Także po poleceniu albo grupie: `familiar profile --help`, `familiar profile create -h`. |
| `--version` | Wypisuje `familiar 0.0.1`. |
| `--profile NAZWA` | Używa tego profilu tylko w tym uruchomieniu. Profil musi istnieć. |
| `--config PLIK` | Plik konfiguracji projektu w tym uruchomieniu, o dowolnej nazwie. Musi istnieć i być poprawną konfiguracją. |
| `--json` | Wypisuje wynik jako JSON zamiast tekstu ([JSON](#9-kody-wyjścia-i-wynik-w-json)). |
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
wybrany, plik profilu, konfigurację użytkownika, konfigurację projektu. Kod 0: wszystkie poprawne.

## 6. Profile

Profil to jeden zestaw konfiguracji dla jednego projektu: np. `implab` dla projektu publicznego i `prywatny-x` dla
prywatnego, każdy z własnymi ustawieniami i własnym logiem. Profile to pliki `~/.config/familiar/profiles/<nazwa>.toml`:

```toml
[familiar]
format = 1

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
format = 1
```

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

To, co definiuje projekt. W 0.0.1 tylko `[familiar] format`; buildy i płytki dojdą w kolejnych krokach. Który plik:

1. `--config PLIK`;
2. `config` w profilu;
3. najbliższy `familiar.toml` w bieżącym katalogu albo w katalogu wyżej (tak jak git szuka `.git`).

Bez żadnego z nich uruchomienie działa bez konfiguracji projektu. `familiar config check` pokazuje, który plik jest
używany.

### Gdzie są pliki

| Co | Gdzie |
|---|---|
| Konfiguracja użytkownika, profile | `$XDG_CONFIG_HOME/familiar/` (domyślnie `~/.config/familiar/`) |
| Logi | `$XDG_STATE_HOME/familiar/` (domyślnie `~/.local/state/familiar/`) |

Katalogi tworzone przez familiar są dostępne tylko dla właściciela (`700`); pliki profili i logi także (`600`).

## 8. Log profilu

`~/.local/state/familiar/familiar-<profil>.log`: zawsze z nazwą profilu, więc praca nad jednym projektem nigdy nie
pojawia się w logu innego.

```text
2026-12-06T18:02:11+01:00 INFO start: familiar 0.0.1, config check, profile lab (chosen by project folder)
2026-12-06T18:02:11+01:00 INFO project configuration: familiar.toml
2026-12-06T18:02:11+01:00 INFO end: config check, exit code 0
```

- **Co trafia do logu:** to, co zrobił familiar: polecenie, profil, wynik, ostrzeżenia i twoje decyzje.
- **Co nie trafia:** wyjście programów uruchamianych przez familiar; sekrety (hasła, klucze, tokeny) nigdy.
- **Identyfikatory** (ścieżki z nazwą użytkownika, a później numery seryjne, adresy MAC, nazwy hostów): tylko z
  `--debug`, jako linie `DEBUG`, łatwe do znalezienia i usunięcia przed udostępnieniem logu. Bez `--debug`
  nieudane polecenie jest zapisywane tylko z rodzajem błędu (np. `UsageError`), bo komunikat może zawierać ścieżkę.
- Rotacja według rozmiaru: `[log] max_kib` i `backups` w konfiguracji użytkownika.

## 9. Kody wyjścia i wynik w JSON

| Kod | Znaczenie |
|---|---|
| 0 | zrobione |
| 1 | polecenie się nie udało |
| 2 | złe argumenty, nieznany profil albo niepoprawna nazwa profilu |
| 3 | brakuje pliku konfiguracji albo jest on błędny lub ma nowszy format |

Kody nie zmienią się w kolejnych wersjach, więc skrypty mogą na nich polegać. Komunikaty błędów trafiają na stderr
jako jedna linia zaczynająca się od `familiar:`.

`--json` wypisuje wynik jako JSON na stdout, np. `familiar --json config check`:

```json
{
  "profile": "lab",
  "chosen_by": "project folder",
  "profile_file": "/home/ty/.config/familiar/profiles/lab.toml",
  "user_config": null,
  "project_config": "/home/ty/src/moj-projekt/familiar.toml"
}
```

## 10. Typowe problemy

| Komunikat | Co zrobić |
|---|---|
| `error: externally-managed-environment` przy instalacji | Instaluj w środowisku wirtualnym ([instalacja](#2-instalacja)). |
| `familiar: command not found` | Aktywuj środowisko wirtualne albo użyj pełnej ścieżki (`~/src/.venv/bin/familiar`). |
| `no profile 'x' (--profile)` | Zobacz `familiar profile list`; utwórz profil: `familiar profile create x`. |
| `no profile 'x' (FAMILIAR_PROFILE)` | Zmienna środowiskowa wskazuje nieistniejący profil: `unset FAMILIAR_PROFILE` albo utwórz profil. |
| `not a familiar configuration` | Plik nie ma tabeli `[familiar]` z `format` albo `--config` wskazuje inny plik TOML. |
| `format N is newer than this familiar knows` | Plik powstał dla nowszego familiar: zaktualizuj familiar. |
| `unrecognized arguments: --profile` | Opcje globalne podaje się przed poleceniem ([opcje globalne](#4-opcje-globalne)). |

## 11. Testy

```sh
cd ścieżka/do/familiar
python -m pytest
```

Każde uruchomienie mierzy też pokrycie (`pytest-cov`, z `[dev]`) i wypisuje linie bez testu. Nie ma progu
procentowego: pokryta linia to jeszcze nie sprawdzony wynik. Raport HTML: `python -m pytest --cov-report=html`
(katalog `htmlcov/`). Każdy test działa we własnym tymczasowym katalogu domowym, więc nie dotyka twojej konfiguracji
ani logów.
