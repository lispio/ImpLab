# Imp Lab — hardware

*[Wersja polska](hardware.md)*

The hardware supported by the firmware and how to connect it. How the devices work is described in
[devices](devices.en.md).

## Boards

One row per board; what each Imp Nexus variant gives is in the table of [variants](devices.en.md#variants).

| Board | Role | Imp Nexus variants | Notes |
|---|---|---|---|
| **Seeed XIAO ESP32-C6** | Imp Nexus and the `IL-TH1` node | with a screen, without a screen | 512 KB RAM, 4 MB flash, Wi-Fi 6 and BLE 5. The board has only 11 pins (D0–D10): on Imp Nexus the screen, the SD card and touch take 10 and D1 is free; an RTC can still go on the I²C bus, but not an SPI device. |
| Espressif ESP32 DevKit V1 (ESP32) | not suitable | — | Bluetooth 4.2: no extended advertising, and an ImpTalk readings message is up to 51 B (legacy advertising: 31 B); RAM more fragmented than on the C6. |

## Imp Nexus

Imp Nexus on the XIAO ESP32-C6 with the display module (devicetree:
[`app/nexus/boards/xiao_esp32c6_esp32c6_hpcore.overlay`](../app/nexus/boards/xiao_esp32c6_esp32c6_hpcore.overlay)).

### Display module

First Imp Nexus hardware: a 3.5" IPS 480×320 module (e.g. MSP3525/MSP3526) with an **ST7796U** display controller
(SPI), an **FT6336U** capacitive touch controller (I²C, address **0x38**) and an SD card slot on the same SPI bus.
Zephyr drivers: `sitronix,st7796s`, `focaltech,ft5336`, `zephyr,sdhc-spi-slot`.

Wiring to the XIAO ESP32-C6 (in the order of the module's header pins):

| Module pin | XIAO | GPIO | Function |
|---|---|---|---|
| SD_CS | D7 | 17 | SD card chip select |
| CTP_INT | D0 | 0 | touch interrupt (with a pull-up) |
| CTP_SDA | D4 | 22 | I²C SDA |
| CTP_RST | 3V3 | — | touch reset inactive |
| CTP_SCL | D5 | 23 | I²C SCL |
| SDO (MISO) | D9 | 20 | SPI MISO (SD card) |
| LED | 3V3 | — | backlight always on |
| SCK | D8 | 19 | SPI clock |
| SDI (MOSI) | D10 | 18 | SPI MOSI |
| LCD_RS | D6 | 16 | display data/command |
| LCD_RST | D2 | 2 | display reset (the Zephyr driver requires a reset pin) |
| LCD_CS | D3 | 21 | display chip select |
| GND | GND | — | ground |
| VCC | 3V3 | — | power |

### Pin assignment on the XIAO ESP32-C6

The assignment is checked on hardware (as in the [display module](#display-module)). The board has 11 pins
(D0–D10) plus, on the board: the BOOT button (GPIO9) and a user LED (GPIO15).

| Pin | GPIO | Board default function | Imp Nexus |
|---|---|---|---|
| D0 | 0 | A0, LP_GPIO0 | touch interrupt |
| D1 | 1 | A1, LP_GPIO1 | free |
| D2 | 2 | A2, LP_GPIO2 | display reset |
| D3 | 21 | — | screen CS |
| D4 | 22 | I²C SDA | SDA: touch controller |
| D5 | 23 | I²C SCL | SCL |
| D6 | 16 | UART0 TX | screen DC |
| D7 | 17 | UART0 RX | SD card CS |
| D8 | 19 | SPI SCK | SCK: screen + SD card |
| D9 | 20 | SPI MISO | MISO: SD card |
| D10 | 18 | SPI MOSI | MOSI: screen + SD card |
| — | 15 | user LED | status LED |
| — | 9 | BOOT button | not used with the screen; without one the setup mode |

- Backlight without a separate pin (to 3.3 V).
- **GPIO9 (BOOT) is a strapping pin**: held during reset, it switches the chip into firmware download mode.

### Imp Nexus without a screen

The same board without the display module: an SD card reader module on SPI and the **AHT10** sensor (I²C, address
**0x38**) directly on Imp Nexus (devicetree: [`app/nexus/headless.overlay`](../app/nexus/headless.overlay), over the
board one; build: [firmware](firmware.en.md#firmware-add-ons)). The card is required, as with the screen. Checked on
hardware: the bare board (without the reader and the sensor, 2026-12-08): the setup mode, the LED, the local page,
the settings on the page, the time and the certificate's fingerprint in the log. The card reader checked 2026-12-08 (a
microSD module for 3.3 V without a regulator: pins `3v3`, `CS`, `MOSI`, `CLK`, `MISO`, `GND`): on a breadboard the
card did not answer (`no card at start`), with solid connections it works and the card's files are on the page. The
AHT10 not checked yet.

| Module pin | XIAO | GPIO | Function |
|---|---|---|---|
| card reader CS | D7 | 17 | SD card chip select |
| card reader SCK | D8 | 19 | SPI clock |
| card reader MISO | D9 | 20 | SPI MISO (the pull-up is on in the chip) |
| card reader MOSI | D10 | 18 | SPI MOSI |
| AHT10 SDA | D4 | 22 | I²C SDA |
| AHT10 SCL | D5 | 23 | I²C SCL |
| VCC (both) | 3V3 | — | power (a module for 3.3 V logic) |
| GND (both) | GND | — | ground |

D0–D3 and D6 stay free. The status LED (GPIO15) and the BOOT button (GPIO9) are the same as in the
[pin assignment](#pin-assignment-on-the-xiao-esp32-c6). BOOT held for 5 s at work starts the setup mode, and the LED
shows the state ([first setup](devices.en.md#first-setup)).

## Node IL-TH1

The `IL-TH1` node on the XIAO ESP32-C6 with an AHT10 sensor (devicetree:
[`app/nodes/IL-TH1/boards/xiao_esp32c6_esp32c6_hpcore.overlay`](../app/nodes/IL-TH1/boards/xiao_esp32c6_esp32c6_hpcore.overlay)).

| Sensor pin | XIAO | GPIO | Function |
|---|---|---|---|
| VCC | 3V3 | — | power |
| GND | GND | — | ground |
| SDA | D4 | 22 | I²C SDA |
| SCL | D5 | 23 | I²C SCL |

On the board:

| Part | GPIO | Function |
|---|---|---|
| BOOT button | 9 | held for 5 s at work: forget Imp Nexus and join again ([joining](devices.en.md#joining-a-node)) |
| user LED | 15 | joining state: blinks while the node waits to join, on while BOOT is held |

- The other pins are free.
- The chip temperature comes from the sensor built into the ESP32-C6 (`coretemp`), nothing to connect.
- **GPIO9 (BOOT) is a strapping pin**: held during reset, it switches the chip into firmware download mode, so the
  node reads it only at work.

## Sensors

- **AHT10** (temperature and humidity, I²C 0x38): the sensor of the `IL-TH1` node. Zephyr has no AHT10 driver; it
  works with the `aosong,dht20` driver (the same measurement command), and the AHT10 sends no CRC
  (`CONFIG_DHT20_CRC` off). On Imp Nexus, address 0x38 is taken by the touch controller.

## RTC

- Optional: Imp Nexus firmware uses any RTC with a Zephyr driver, pointed to by the `rtc` alias in devicetree; the
  clock keeps UTC ([date and time](devices.en.md#date-and-time)). The default build has no RTC, and the support is
  not checked on hardware yet.
