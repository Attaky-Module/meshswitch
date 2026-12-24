<div align="center">

  <a href="https://attaky.com">
    <img alt="Attaky" src="./.github/attaky-logo-horizontal.png" width="32%" />
  </a>

  <h2>MeshSwitch</h2>

  <h4>Meshtastic and WadaMesh on one LoRa Pager</h4>

  <p>
    <img src="https://img.shields.io/badge/board-Attaky_Core_1.0-C0252B?style=flat-square" alt="Attaky Core 1.0" />
    <a href="./LICENSE"><img src="https://img.shields.io/badge/code-Apache_2.0-blue?style=flat-square" alt="Code licence" /></a>
    <a href="https://discord.attaky.com"><img src="https://img.shields.io/badge/Discord-attaky-5865F2?style=flat-square&logo=discord&logoColor=white" alt="Discord" /></a>
  </p>

  <a href="https://attaky.com">Attaky home</a>
  &nbsp;·&nbsp;
  <a href="https://discord.attaky.com">Discord</a>

  <br /><br />

  <img alt="The screen for choosing a firmware" src="./tests/golden/2-countdown.png" width="320" />

</div>

MeshSwitch installs Meshtastic and WadaMesh in one go, and you pick one each time you turn the device on.

- **A choice at every power-on:** the device starts the firmware you used last after 5 seconds, unless
  you pick the other one. Any other restart goes straight back to the firmware you selected.
- **Separate data:** each firmware keeps its own messages, channels and settings.
- **One firmware runs at a time:** the two firmwares do not exchange messages with each other.

## Compatible devices

MeshSwitch needs Core: ESP32 1.0 and one of these radio modules:

- **LoRa Pager 1.0**
- **LoRa Pager 1W 1.0**

It is not made for the Junior models with LoRa / GPS 1.0.

## Install

Install MeshSwitch from the Attaky Firmware Store in your browser. The first install clears the messages
and settings stored inside the device.

This repository holds the chooser, the bootloader and the packaging. The two firmwares have their own
repositories, listed under [Sources and licences](#sources-and-licences).

## Repository layout

| Directory | Contents | Built with |
|---|---|---|
| `bootloader/` | ESP-IDF bootloader plus the rule that starts the chooser | ESP-IDF v4.4.7 |
| `chooser/` | The chooser | ESP-IDF v5.5.4 |
| `probe/` | Stand-in firmware that tests the boot chain on hardware | ESP-IDF v4.4.7 |
| `components/boot_state/` | Boot decisions shared by the above | - |
| `components/chooser_core/` | Chooser behaviour, screens and the order of its flash writes; no hardware access | - |
| `components/board/` | Screen, keys and touch | - |
| `tools/gen_assets.py` | Draws the texts and icons in `chooser_core/ui_assets.*` | Python 3, Pillow |
| `tools/pack.py` | Checks the parts and writes the flash package | Python 3 |

## Build

1. `bootloader/`, with ESP-IDF v4.4.7: `idf.py build`. This also builds the partition table.
2. `chooser/`, with ESP-IDF v5.5.4: `idf.py build`.
3. Meshtastic: `pio run -e atk_meshcombo_v1_tft`.
4. WadaMesh: `pio run -e attaky_mesh_series_companion_radio_touch`.
5. `python3 tools/pack.py --meshtastic <firmware.bin> --wadamesh <firmware.bin> --out out/package`

The package folder then holds the five parts and `flash_args`. Flash them from inside that folder:
`esptool.py --chip esp32s3 write_flash @flash_args`

The partition table must not change after the first release, because an update would then lose the
data of both firmwares. `pack.py` refuses a table that differs from `partitions.sha256`.

## Tests

Host tests (need Pillow): `python3 -m unittest discover -s tests`. `tests/golden/` holds the approved screens.

Boot chain test, for a test device only: build `chooser` in its own build directory with
`idf.py -B build-test -D SDKCONFIG=build-test/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.boot_test" build`,
build `probe`, and pack that chooser (`--chooser`) with the probe image as both firmwares. Erase the
whole flash first, because the test starts from a first install. The first run tests the Meshtastic
slot by itself. At the next power-on, choose WadaMesh to test the other slot. Each slot prints
`RESULT PASS` when every kind of reset came back to it without going through the chooser.

`sdkconfig.serial_keys` lets a test drive the chooser over the serial port. Never ship it.

## Support

- **MeshSwitch and the Attaky ports:** Attaky [Discord](https://discord.attaky.com)
- **Meshtastic itself:** [`meshtastic/firmware`](https://github.com/meshtastic/firmware/issues)
- **WadaMesh itself:** [`ALLFATHER-BV/wadamesh`](https://github.com/ALLFATHER-BV/wadamesh/issues)

## Sources and licences

MeshSwitch's own code in this repository is licensed under Apache-2.0; the built chooser also contains
the two icons named below and is distributed under GPL-3.0. The two firmwares are separate
programs under their own licences, and each is built from its own repository:

| Firmware | Licence | Repository | Tag |
|---|---|---|---|
| Meshtastic for Attaky | GPL-3.0 | https://github.com/Attaky-Module/meshtastic-firmware | `2.7.26-A004` |
| WadaMesh for Attaky | GPL-3.0-or-later | https://github.com/Attaky-Module/wadamesh | `meshswitch-1.0.0` |

`tools/font/` holds Montserrat, licensed under the SIL Open Font License (`tools/font/OFL.txt`).

The two firmware icons are not under Apache-2.0. Both are drawn into `ui_assets.c` and the screens in
`tests/golden/`, and both are under the GPL (`tools/logo/COPYING`):

- `tools/logo/m-powered.png` is the "M-Powered" logo from https://github.com/meshtastic/design
  (GPL-3.0), scaled down.
- The WadaMesh icon follows the mark in https://github.com/ALLFATHER-BV/wadamesh (GPL-3.0-or-later).

Meshtastic® is a registered trademark of Meshtastic LLC. MeshSwitch is not affiliated with or endorsed
by the Meshtastic project or WadaMesh.
