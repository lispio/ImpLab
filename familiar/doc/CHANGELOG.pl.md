# ImpFamiliar — lista zmian

*[English version](../CHANGELOG.md)*

Ważne zmiany ImpFamiliar, od najnowszych. Każdy nagłówek to dokładnie tag git wydania. Dopóki familiar jest w repo
Imp Lab, jego tagi to `familiar/v…`.

Kategorie: Dodane, Zmienione, Poprawione, Usunięte, Bezpieczeństwo, Zgodność, Znane ograniczenia.

## familiar/v0.0.1 — 2026-12-09

Pierwsze wydanie: interfejs wiersza poleceń (CLI) ze wszystkimi podstawowymi funkcjami. Wydane razem z Imp Nexus
`nexus/v0.1.1`.

| Co | Wersja |
|---|---|
| ImpFamiliar | 0.0.1 |
| Format konfiguracji | `v1` (`[familiar] format = "v1"`) |
| Python | 3.11 lub nowszy |
| System | Linux |
| Sprawdzone płytki | [lista](tested-boards.pl.md) |

### Dodane

- Profile: jeden zestaw konfiguracji na projekt, wybierany przez `--profile`, `FAMILIAR_PROFILE`, katalog projektu
  albo domyślnie; log każdego profilu, bez sekretów i, bez `--debug`, bez identyfikatorów.
- Pliki konfiguracji w TOML z numerem formatu, sprawdzane z plikiem i linią; `familiar config check`.
- Zaufanie do konfiguracji projektu (SHA-256 dla profilu): jej polecenia ruszają dopiero po „tak” albo z `--yes`.
- `familiar run`: polecenia projektu z wariantami, krokami, wartościami w argumentach, bez powłoki, chyba że o nią
  poprosisz, z argumentami po `--`, `--dry-run`, `--save` (każda linia z czasem), `--duration`.
- Ścieżki (`[paths]`): buildy, skrypty, logi i każdy inny katalog, z projektu, profilu albo `--path`.
- Buildy: `output` i `needs`, `familiar run POLECENIE --list` / `--built`, `familiar output list` i
  `familiar output remove`, które usuwa tylko katalogi wewnątrz workdir albo katalogu buildów.
- `familiar script list` i `familiar script run`: skrypty projektu.
- Płytki: typy płytek, twoja kolekcja (po numerze seryjnym USB albo z pytaniem), role w profilu,
  `familiar board list`, `add`, `rename`, `remove`, `role`, `types`, `identify`; wybór płytki po nazwie, roli albo
  porcie.
- Polecenia na płytce: `{port}`, `{board}`, `{role}`; akcja przerywająca pracę płytki mówi, co się stanie, pyta i
  trafia do logu jako akcja użytkownika; port zajęty przez inny program jest odrzucany.
- `familiar board monitor`: dowolna płytka, tylko odczyt, bez restartu; `--reset` restartuje ją celowo, po „tak”.
- `familiar doctor`: Python, konfiguracja, zaufanie, programy, ścieżki, dostęp do portów i płytki; niczego nie
  zmienia i nie uruchamia żadnego programu.
- Kody wyjścia, które się nie zmieniają, i `--json` dla wyników (listy, sprawdzenia, próby `--dry-run`).

### Znane ograniczenia

- Tylko Linux.
- Tylko CLI; TUI przyjdzie w kolejnej wersji.
- Płytki sprawdzone na prawdziwym sprzęcie: [lista sprawdzonych płytek](tested-boards.pl.md). XIAO ESP32-C6 jest
  częściowo sprawdzona: rzadkie ścieżki (`flash-erase`, `board identify`, port zajęty przez inny program, płytka
  odłączona w trakcie monitora, `doctor` bez dostępu do portu) nie są jeszcze sprawdzone na płytce.
