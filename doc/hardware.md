# Imp Lab — sprzęt

*[English version](hardware.en.md)*

Sprzęt obsługiwany przez firmware i jego podłączenie. Działanie urządzeń opisują [urządzenia](devices.md).

## Płytki

Każda płytka to jeden wiersz; co daje który wariant Imp Nexus, mówi tabela [wariantów](devices.md#warianty).

| Płytka | Rola | Warianty Imp Nexus | Uwagi |
|---|---|---|---|
| **Seeed XIAO ESP32-C6** | Imp Nexus i węzeł `IL-TH1` | z ekranem, bez ekranu | 512 KB RAM, 4 MB flash, Wi-Fi 6 i BLE 5. Płytka wyprowadza tylko 11 pinów (D0–D10): na Imp Nexus 10 zajmują ekran, karta SD i dotyk, a D1 jest wolny; na magistralę I²C można jeszcze dołączyć RTC, ale nie urządzenie SPI. |
| Espressif ESP32 DevKit V1 (ESP32) | nie nadaje się | — | Bluetooth 4.2: brak extended advertising, a wiadomość z odczytami ImpTalk ma do 51 B (zwykłe rozgłaszanie: 31 B); RAM bardziej podzielony niż w C6. |

## Imp Nexus

Imp Nexus na XIAO ESP32-C6 z modułem ekranu (devicetree:
[`app/nexus/boards/xiao_esp32c6_esp32c6_hpcore.overlay`](../app/nexus/boards/xiao_esp32c6_esp32c6_hpcore.overlay)).

### Moduł ekranu

Pierwszy sprzęt Imp Nexus: moduł 3,5" IPS 480×320 (np. MSP3525/MSP3526) z kontrolerem ekranu **ST7796U** (SPI),
kontrolerem dotyku pojemnościowego **FT6336U** (I²C, adres **0x38**) i gniazdem karty SD na tej samej magistrali SPI.
Sterowniki w Zephyrze: `sitronix,st7796s`, `focaltech,ft5336`, `zephyr,sdhc-spi-slot`.

Podłączenie do XIAO ESP32-C6 (w kolejności pinów złącza modułu):

| Pin modułu | XIAO | GPIO | Funkcja |
|---|---|---|---|
| SD_CS | D7 | 17 | wybór karty SD |
| CTP_INT | D0 | 0 | przerwanie dotyku (z rezystorem podciągającym) |
| CTP_SDA | D4 | 22 | I²C SDA |
| CTP_RST | 3V3 | — | reset dotyku nieaktywny |
| CTP_SCL | D5 | 23 | I²C SCL |
| SDO (MISO) | D9 | 20 | SPI MISO (karta SD) |
| LED | 3V3 | — | podświetlenie zawsze włączone |
| SCK | D8 | 19 | zegar SPI |
| SDI (MOSI) | D10 | 18 | SPI MOSI |
| LCD_RS | D6 | 16 | dane/komenda ekranu |
| LCD_RST | D2 | 2 | reset ekranu (sterownik Zephyra wymaga pinu resetu) |
| LCD_CS | D3 | 21 | wybór ekranu |
| GND | GND | — | masa |
| VCC | 3V3 | — | zasilanie |

### Przydział pinów na XIAO ESP32-C6

Przydział jest sprawdzony na sprzęcie (jak w [module ekranu](#moduł-ekranu)). Płytka ma 11 wyprowadzeń (D0–D10)
oraz na płytce: przycisk BOOT (GPIO9) i diodę użytkownika (GPIO15).

| Pin | GPIO | Funkcja domyślna płytki | Imp Nexus |
|---|---|---|---|
| D0 | 0 | A0, LP_GPIO0 | przerwanie dotyku |
| D1 | 1 | A1, LP_GPIO1 | wolny |
| D2 | 2 | A2, LP_GPIO2 | reset ekranu |
| D3 | 21 | — | CS ekranu |
| D4 | 22 | I²C SDA | SDA: kontroler dotyku |
| D5 | 23 | I²C SCL | SCL |
| D6 | 16 | UART0 TX | DC ekranu |
| D7 | 17 | UART0 RX | CS karty SD |
| D8 | 19 | SPI SCK | SCK: ekran + karta SD |
| D9 | 20 | SPI MISO | MISO: karta SD |
| D10 | 18 | SPI MOSI | MOSI: ekran + karta SD |
| — | 15 | dioda użytkownika | dioda stanu |
| — | 9 | przycisk BOOT | z ekranem nieużywany; bez ekranu tryb konfiguracji |

- Podświetlenie bez osobnego pinu (do 3,3 V).
- **GPIO9 (BOOT) jest pinem rozruchowym**: przytrzymany podczas resetu przełącza układ w tryb wgrywania firmware.

### Imp Nexus bez ekranu

Ta sama płytka bez modułu ekranu: moduł czytnika kart SD na SPI i czujnik **AHT10** (I²C, adres **0x38**) wprost na
Imp Nexus (devicetree: [`app/nexus/headless.overlay`](../app/nexus/headless.overlay), nakładany na ten płytki; build:
[firmware](firmware.md#dodatki-firmwareu)). Karta jest wymagana, tak jak z ekranem. Na sprzęcie sprawdzona goła płytka (bez
czytnika i czujnika, 2026-12-08): tryb konfiguracji, dioda, strona lokalna, ustawienia na stronie, czas i odcisk
certyfikatu w logu. Czytnik kart sprawdzony 2026-12-08 (moduł microSD na 3,3 V bez stabilizatora: piny `3v3`, `CS`,
`MOSI`, `CLK`, `MISO`, `GND`): na płytce stykowej karta nie odpowiadała (`no card at start`), na pewnych połączeniach
działa, a pliki karty widać na stronie. AHT10 jeszcze niesprawdzony.

| Pin modułu | XIAO | GPIO | Funkcja |
|---|---|---|---|
| CS czytnika kart | D7 | 17 | wybór karty SD |
| SCK czytnika kart | D8 | 19 | zegar SPI |
| MISO czytnika kart | D9 | 20 | SPI MISO (podciągnięcie włączone w układzie) |
| MOSI czytnika kart | D10 | 18 | SPI MOSI |
| SDA AHT10 | D4 | 22 | I²C SDA |
| SCL AHT10 | D5 | 23 | I²C SCL |
| VCC (oba) | 3V3 | — | zasilanie (moduł na logikę 3,3 V) |
| GND (oba) | GND | — | masa |

D0–D3 i D6 zostają wolne. Dioda stanu (GPIO15) i przycisk BOOT (GPIO9) są takie same jak w
[przydziale pinów](#przydział-pinów-na-xiao-esp32-c6). BOOT przytrzymany przez 5 s w czasie pracy włącza tryb
konfiguracji, a dioda pokazuje stan ([pierwsza konfiguracja](devices.md#pierwsza-konfiguracja)).

## Węzeł IL-TH1

Węzeł `IL-TH1` na XIAO ESP32-C6 z czujnikiem AHT10 (devicetree:
[`app/nodes/IL-TH1/boards/xiao_esp32c6_esp32c6_hpcore.overlay`](../app/nodes/IL-TH1/boards/xiao_esp32c6_esp32c6_hpcore.overlay)).

| Pin czujnika | XIAO | GPIO | Funkcja |
|---|---|---|---|
| VCC | 3V3 | — | zasilanie |
| GND | GND | — | masa |
| SDA | D4 | 22 | I²C SDA |
| SCL | D5 | 23 | I²C SCL |

Na płytce:

| Element | GPIO | Funkcja |
|---|---|---|
| przycisk BOOT | 9 | przytrzymany przez 5 s w czasie pracy: zapomnienie Imp Nexus i ponowne dołączanie ([dołączanie](devices.md#dołączanie-węzła)) |
| dioda użytkownika | 15 | stan dołączania: miga, gdy węzeł czeka na dołączenie, świeci, gdy BOOT jest wciśnięty |

- Pozostałe piny są wolne.
- Temperaturę układu mierzy czujnik wbudowany w ESP32-C6 (`coretemp`), bez podłączania.
- **GPIO9 (BOOT) jest pinem rozruchowym**: przytrzymany podczas resetu przełącza układ w tryb wgrywania firmware,
  dlatego węzeł czyta go dopiero w czasie pracy.

## Czujniki

- **AHT10** (temperatura i wilgotność, I²C 0x38): czujnik węzła `IL-TH1`. Zephyr nie ma sterownika AHT10; działa
  ze sterownikiem `aosong,dht20` (to samo polecenie pomiaru), a AHT10 nie wysyła sumy CRC (`CONFIG_DHT20_CRC`
  wyłączone). Na Imp Nexus adres 0x38 zajmuje kontroler dotyku.

## Zegar RTC

- Opcjonalny: firmware Imp Nexus używa dowolnego zegara RTC ze sterownikiem w Zephyrze, wskazanego aliasem `rtc`
  w devicetree; zegar przechowuje czas UTC ([data i czas](devices.md#data-i-czas)). Domyślny build nie ma RTC,
  a obsługa nie jest jeszcze sprawdzona na sprzęcie.
