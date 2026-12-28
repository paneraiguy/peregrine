# Third-party notices

Peregrine's own firmware source is [MIT](LICENSE). The release image also
contains code and fonts under the terms below. Keep the release notice ZIP
with copies of the image. The matching relink archive contains the application
source and the Arduino library source and build instructions.

## Application libraries

| Component | Version and terms |
| --- | --- |
| [MeshCore for Cardputer ADV](https://github.com/zbruceli/meshcore_cardputer) | v0.6.2, MIT, credited in the project [LICENSE](LICENSE) |
| [MeshCore](https://github.com/meshcore-dev/MeshCore) | a2921870ce519bc05db29e1a8aa6d717ba19624c, [MIT](LICENSES/MeshCore.txt) |
| Ed25519 bundled by MeshCore | [zlib-style](LICENSES/Ed25519.txt) |
| RadioLib | 7.7.1, [MIT](LICENSES/RadioLib.txt) |
| Arduino Crypto | 0.4.0, [MIT](LICENSES/Crypto.txt) |
| Adafruit BusIO | 1.17.4, [MIT](LICENSES/Adafruit-BusIO.txt) |
| RTClib | 2.1.4, [MIT](LICENSES/RTClib.txt) |
| Melopero RV3028 | 1.2.0, [MIT](LICENSES/Melopero-RV3028.txt) |
| ArduinoJson | 7.4.3, [MIT](LICENSES/ArduinoJson.txt) |
| CayenneLPP | 1.6.1, [MIT](LICENSES/CayenneLPP.txt) |
| base64 | 1.4.0, [MIT](LICENSES/base64.txt) |
| M5Cardputer | 1.1.1, [MIT](LICENSES/M5Cardputer.txt) with the bundled [Adafruit TCA8418 driver under BSD-3-Clause](LICENSES/Adafruit-TCA8418.txt) |
| M5Unified | 0.2.29, [MIT](LICENSES/M5Unified.txt) |
| M5GFX | 0.2.36, [MIT](LICENSES/M5GFX.txt), with [miniz](LICENSES/M5GFX-miniz.txt), [Adafruit GFX](LICENSES/M5GFX-Adafruit-GFX.txt), [efont](LICENSES/M5GFX-efont.txt), [IPA font](LICENSES/M5GFX-IPA.txt), [PNGle](LICENSES/M5GFX-PNGle.txt), [QRCode](LICENSES/M5GFX-QRCode.txt), and [TJpgDec](LICENSES/M5GFX-TJpgDec.txt) notices |
| Barlow Condensed and Silkscreen | SIL OFL 1.1, [Barlow](assets/fonts/BarlowCondensed-OFL.txt) and [Silkscreen](assets/fonts/Silkscreen-OFL.txt) |
| Terminus Font bold 8x16, 4.49.1 (letter shapes in `src/font_latin.h`) | SIL OFL 1.1, [Terminus](assets/fonts/Terminus-OFL.txt) |

## Arduino core and ESP32 SDK

- Arduino-ESP32 2.0.17, PlatformIO package `3.20017.241212+sha.dcc1105b`,
  includes [LGPL-2.1-or-later](LICENSES/Arduino-ESP32-LGPL-2.1.txt) code
  in the core, SPI, Wire, FS, WiFi, WiFiClientSecure and HTTPClient. The SD,
  SPIFFS and [ESP32 BLE Arduino](LICENSES/ESP32-BLE-Apache-2.0.txt) wrappers
  use Apache-2.0. See the [relink instructions](scripts/RELINK.md).
- ESP-IDF 4.4.7 and the bootloader use [Apache-2.0](LICENSES/ESP-IDF-Apache-2.0.txt)
  and the terms in [Espressif's component notices](LICENSES/ESP-IDF-notices.rst).
  The [LICENSES folder](LICENSES/) also contains texts for Newlib, lwIP, FreeRTOS,
  FatFS, TLSF, wpa_supplicant, cJSON, SPIFFS, protobuf-c, Mbed TLS (Apache-2.0
  option), nghttp2, argtable3, linenoise and the Espressif Wi-Fi, Bluetooth and PHY
  libraries. GCC runtime objects are covered by [GPL-3.0](LICENSES/GCC-GPL-3.txt)
  with the [GCC Runtime Library Exception](LICENSES/GCC-Runtime-Exception.txt).
- The [archive list](LICENSES/firmware-archives.txt) records the reviewed
  linker inputs. IRremote is resolved for the board library, then excluded
  from firmware linking. PlatformIO, esptool and SCons run on the build host.
  The web installer loads [ESP Web Tools 10.5.2](https://github.com/esphome/esp-web-tools),
  which is Apache-2.0.

## Content downloads

The [library source register](library/SOURCES.md) and
[library terms](library/LICENSES/README.md) cover the articles. Map data is ©
[OpenStreetMap contributors](https://www.openstreetmap.org/copyright) under
the [Open Database Licence 1.0](LICENSES/ODbL-1.0.txt). Keep the
[map attribution](tools/maps/ATTRIBUTION.txt) with the map download.
