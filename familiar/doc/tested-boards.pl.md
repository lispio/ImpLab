# ImpFamiliar — sprawdzone płytki

*[English version](tested-boards.md)*

Płytki, na których ImpFamiliar sprawdzono ręcznie, na prawdziwym sprzęcie. Testy na PC (`python -m pytest`)
używają portów wirtualnych: nie pokażą, jak zachowuje się prawdziwa płytka.

| Płytka | Połączenie USB | Typ w familiar | Co sprawdzone | Wersja familiar, data | Stan | Dodatkowe uwagi |
|---|---|---|---|---|---|---|
| Seeed XIAO ESP32-C6 | wbudowane USB JTAG/serial (`303a:1001`) | `id = "usb-serial"`, `reset = "rts"` | list, add, role, monitor, `--reset`, flash, monitor-decode; buildy i testy przez `familiar run`. Jeszcze niesprawdzone: `flash-erase`, `board identify`, port zajęty przez inny program, płytka odłączona w trakcie monitora, `doctor` bez dostępu do portu | 0.0.1, 2026-12-09 | częściowo sprawdzona | Znalezione i poprawione podczas sprawdzania: `familiar board monitor` restartował płytkę przy otwieraniu portu (DTR był wyłączany przed RTS). |

**Stan:**

- **sprawdzona:** sprawdzona ręcznie na prawdziwej płytce; kolumna *Co sprawdzone* mówi, co.
- **częściowo sprawdzona:** sprawdzona część funkcji; kolumna *Co sprawdzone* mówi które.
- **w trakcie sprawdzania:** sprawdzanie się zaczęło i nie jest skończone: nic tu jeszcze nie jest potwierdzone.

Inne płytki z portem szeregowym USB (np. STM32, Nordic) też powinny działać: ich identyfikatory USB w typie
płytki, monitor, reset przez polecenie (`reset = [...]`). Dopóki nie są sprawdzone na prawdziwej płytce, to
założenie, a nie wynik, więc nie ma ich w tabeli.
