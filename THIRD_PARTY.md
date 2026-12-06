# Third-party components

Imp Lab's own code is under [GPL-3.0](LICENSE). The firmware is built with Zephyr RTOS and the modules below,
fetched by `west` (versions in [west.yml](west.yml): Zephyr v4.5.0 and the module revisions it pins). They are not
copied into this repository and keep their own licenses; the full texts are in each module's directory.

## In the firmware

| Component | Used for | License | Imp Nexus | Node |
|---|---|---|---|---|
| [Zephyr RTOS](https://github.com/zephyrproject-rtos/zephyr) | kernel, drivers, Bluetooth host, network stack, HTTP server | Apache-2.0 | yes | yes |
| [hal_espressif](https://github.com/zephyrproject-rtos/hal_espressif) | ESP32-C6 support | Apache-2.0 | yes | yes |
| Espressif binary libraries (`hal_espressif`, `zephyr/blobs`) | Wi-Fi, BLE controller, PHY, coexistence; closed source | Apache-2.0 (binary only) | yes | yes (BLE, PHY) |
| wpa_supplicant (in `hal_espressif`) | Wi-Fi security (WPA2) | BSD-3-Clause | yes | no |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls), [TF-PSA-Crypto](https://github.com/Mbed-TLS/TF-PSA-Crypto) | TLS of the local page, PSA crypto (ImpTalk keys, PIN) | Apache-2.0 OR GPL-2.0-or-later | yes | yes |
| [LVGL](https://github.com/lvgl/lvgl) | screens | MIT | yes | no |
| Montserrat and Font Awesome glyphs (in LVGL) | fonts and symbols on the screen | SIL OFL 1.1 | yes | no |
| [FatFs](http://elm-chan.org/fsw/ff/) (ChaN) | FAT file system on the SD card | FatFs license (BSD-style, 1 clause) | yes | no |
| [picolibc](https://github.com/picolibc/picolibc) (from the Zephyr SDK) | C library | BSD-style (several, see its `COPYING.picolibc`) | yes | yes |

## Fetched but not in the firmware

`mcuboot`, `zcbor`, `littlefs` and `hostap` are in the `west.yml` allow-list, but no build of 0.1.0 uses them.

## Notes

- Imp Lab is released as source code only; whoever distributes their own firmware builds is responsible for the
  notices of these licenses.
