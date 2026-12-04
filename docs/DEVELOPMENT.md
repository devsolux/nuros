# Development

Use VS Code with the PlatformIO IDE extension. The firmware uses ESP-IDF C and C++17 with the SDK-managed FreeRTOS port; Arduino is not used. [PlatformIO IDE](https://platformio.org/install/ide?install=vscode) · [ESP-IDF build system](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-guides/build-system.html)

## Version

`version.txt` (currently `1.0.0`) is the single application version source. ESP-IDF reads it into the application descriptor (`PROJECT_VER`), and the firmware logs it at boot via `esp_app_get_description()`. Record changes in the changelog. [Changelog](../CHANGELOG.md)

## Dependency record

| Input | Version | Notes |
| --- | --- | --- |
| PlatformIO Core | 6.2.0 | CI and reference CLI. [Release](https://pypi.org/project/platformio/6.2.0/) |
| PlatformIO Espressif32 platform | 9.0.0 | Exact pin in `platformio.ini`; ships ESP-IDF 6.1.1. [Release](https://github.com/platformio/platform-espressif32/releases/tag/v9.0.0) |
| ESP-IDF, Xtensa toolchain | 6.1.1, selected by the platform | FreeRTOS, Wi-Fi, TLS, NVS, FATFS, SDSPI, I²S and RGB LCD are SDK facilities. Do not override framework-managed packages. |
| LVGL | 9.6.0~1 | Espressif registry revision of LVGL 9.6.0. [Registry](https://components.espressif.com/components/lvgl/lvgl/versions/9.6.0~1) |
| esp_lcd_st7701 | 2.0.3 | Requires IDF ≥ 5.4; supports ESP32-S3. [Registry](https://components.espressif.com/components/espressif/esp_lcd_st7701) |
| esp_lcd_panel_io_additions | 1.0.1~1 | 3-wire SPI panel IO. [Registry](https://components.espressif.com/components/espressif/esp_lcd_panel_io_additions) |
| esp_lcd_touch_gt911 | 1.2.2 | [Registry](https://components.espressif.com/components/espressif/esp_lcd_touch_gt911) |
| esp_audio_codec | 2.6.2 | MP3 decoder (simple decoder API). Resolved for every profile and called only on AUDIO. Prebuilt libraries under the Espressif Modified MIT License, limited to Espressif products. [License](../LICENSES/Espressif-Modified-MIT.txt) [Registry](https://components.espressif.com/components/espressif/esp_audio_codec/versions/2.6.2) |

Direct dependencies are pinned exactly in the component manifest. The resolver lock records component hashes and transitive pins (esp_lcd_touch 1.2.1, esp_io_expander 1.2.1, cmake_utilities 0.5.3). Keep the lock in version control and re-resolve it whenever the manifest changes or an optional LVGL dependency is enabled. Adding `esp_audio_codec` requires a firmware build to re-resolve the lock, and the result must be committed. [Manifest](../src/idf_component.yml) · [Lock](../dependencies.lock)

## Source layout

| Path | Contents |
| --- | --- |
| `src/prayer` | Calculator, method table, prayer settings and date arithmetic (plain C++). |
| `src/app/clock.*`, `src/app/schedule.*`, `src/app/locale.h` | Timezone catalog lookups and search, manual time, UTC agenda, windows, alert eligibility (plain C++); `zones.inc` is generated. |
| `src/app/place.*` | Location service replies and the choice of a catalog zone (plain C++). |
| `src/app/controller.*` | Controller task: clock validity, schedule refresh, alerts, command handling. |
| `src/storage` | NVS preferences and alert ledger; microSD storage manager and its decision rules (plain C++). |
| `src/network` | Wi-Fi station, SNTP and internet reachability (`station.*`); location lookup task (`locate.*`). |
| `src/audio` | Media task: playback, MP3 decoding, card copies and streaming (`media.*`). Embedded recording catalog with lookups, URLs, card paths and input checks (`adhan_catalog.*`, plain C++); `adhan_catalog.inc` is generated. |
| `src/board` | Pin ownership, shared SPI bus, display, touch and backlight. |
| `src/ui` | LVGL theme, shell, prayer widget, settings pages, translations, formatting and generated fonts. |
| `test/host` | Host unit tests for the plain C++ modules. |
| `tools` | Font generation, font coverage check, time zone and recording catalog generators and the host UI preview. |

## Conventions

- Persist only through `src/storage`. A change to `Preferences` requires a new `kPreferencesSchema` value, documented defaults and validation. Older records are rejected and the device returns to first-run setup; there is no migration code.
- Append to persisted enumerations (calculation method IDs, locales); never reorder after a release. Time zones are persisted by IANA name, so the zone catalog may be regenerated in any order.
- Add translations in `src/ui/messages.inc`. Each row must have ten entries; the build enforces this. Run the font coverage check after adding text and regenerate the fonts when it reports missing glyphs. [Internationalization](INTERNATIONALIZATION.md)
- Keep generated `.pio`, `managed_components` and `sdkconfig.*` files out of version control.

## Host tests and checks

The plain C++ modules compile on a workstation with any C++17 compiler and CMake 3.22 or newer. The test target enables AddressSanitizer and UBSan on GCC and Clang (`-DNUROS_SANITIZE=OFF` disables them).

```sh
cmake -S test -B build/host-tests
cmake --build build/host-tests
ctest --test-dir build/host-tests --output-on-failure
python3 test/documentation_links_test.py
python3 tools/check_font_coverage.py
python3 tools/generate_adhan_catalog.py --check
python3 tools/generate_zones.py --check
```

The last command fails when `src/audio/adhan_catalog.inc` no longer matches `docs/adhan/links.json`. Run it without `--check` to regenerate the table. [Maintaining the catalog](AUDIO.md#maintaining-the-catalog)

The zone check compares `src/app/zones.inc` with the workstation's compiled tz database (`/usr/share/zoneinfo`, or `--zoneinfo DIR`). It passes only when that database has the release named in the file's first line, so CI does not run it. Run the generator without `--check` when adopting a new tzdata release. [Timezone coverage](PRAYER_CALCULATION.md#timezone-coverage)

## UI preview

The preview renders the real UI sources on the workstation with representative data and writes 480 × 480 PNG files (home in several locales and both themes, every settings page, the Wi-Fi page connected, off and after a wrong password, the time zone search, the setup steps with and without Wi-Fi, and the alert). It reuses the LVGL sources that the first firmware build places in `managed_components` and needs zlib.

```sh
pio run -e nuros-unknown          # once, fetches LVGL
cmake -S tools/ui-preview -B build/ui-preview
cmake --build build/ui-preview
./build/ui-preview/nuros_ui_preview build/ui-preview
./build/ui-preview/nuros_ui_preview_audio build/ui-preview
```

Before rendering, both binaries tap every theme option on the Display page through a simulated touch input, which delivers press and release like the panel, and check the applied theme and the value that **Save** stores. They print `pass` or `FAIL` for each step and exit with status 1 on a failure. The second binary is built with `NUROS_BOARD_AUDIO`. It renders the notifications page with the volume and Adhan controls in several media states (`audio-alerts-*.png`). The first binary also renders the recording picker (`page-adhan*.png`).

The manually dispatched CI workflow runs these checks and builds all three firmware environments. Firmware build commands and profile selection are in the installation guide. [Installation](INSTALLATION.md) · [CI workflow](../.github/workflows/ci.yml)
