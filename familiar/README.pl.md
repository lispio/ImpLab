# ImpFamiliar

*[English version](README.md)*

Lokalny, konfigurowalny interfejs do narzędzi twojego labu: jedno miejsce na buildy, płytki, wgrywanie i logi, dla
dowolnego projektu i dowolnych płytek. ImpFamiliar nie zastępuje twoich narzędzi (west, esptool, ssh, …), tylko je
uruchamia tak, jak mówi twoja konfiguracja.

**Stan: 0.0.1, wydana 2026-12-09.** CLI ma wszystkie podstawowe funkcje. Kolejne wersje przyniosą TUI nad tym samym CLI
i nowe polecenia (np. analizę logów), w obu trybach albo w jednym ([lista zmian](doc/CHANGELOG.pl.md)). Teraz:
profile (jeden zestaw konfiguracji na projekt), pliki konfiguracji, polecenia projektu z wariantami i buildami
(`familiar run`, `familiar output`), skrypty projektu (`familiar script`), sprawdzenie środowiska
(`familiar doctor`), twoje płytki z rolami i monitor (`familiar board`) oraz log każdego profilu. Tylko Linux.

## Szybki start

Python 3.11 lub nowszy, w środowisku wirtualnym:

```sh
pip install -e "ścieżka/do/familiar[dev]"
familiar config check
familiar profile create lab --project ~/src/moj-projekt
familiar run --list            # polecenia projektu (familiar.toml)
```

Każde polecenie, opcja i plik: [pierwsze kroki](doc/getting-started.pl.md). Płytki, na których go
sprawdzono: [sprawdzone płytki](doc/tested-boards.pl.md).

## Licencja

[Apache-2.0](LICENSE).
