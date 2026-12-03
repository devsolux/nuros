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

Direct dependencies are pinned exactly in the component manifest. The resolver lock records component hashes and transitive pins (esp_lcd_touch 1.2.1, esp_io_expander 1.2.1, cmake_utilities 0.5.3). Keep the lock in version control and re-resolve it whenever the manifest changes or an optional LVGL dependency is enabled. [Manifest](../src/idf_component.yml) · [Lock](../dependencies.lock)

## Source layout

| Path | Contents |
| --- | --- |
| `src/prayer` | Calculator, method table, prayer settings and date arithmetic (plain C++). |
| `src/app/clock.*`, `src/app/schedule.*`, `src/app/locale.h` | Timezone catalog, manual time, UTC agenda, windows, alert eligibility (plain C++). |
| `src/app/controller.*` | Controller task: clock validity, schedule refresh, alerts, command handling. |
| `src/storage` | NVS preferences and alert ledger; microSD storage manager and its decision rules (plain C++). |
| `src/network` | Wi-Fi station and SNTP. |
| `src/audio` | Playback and provisioning. |
| `src/board` | Pin ownership, shared SPI bus, display, touch and backlight. |
| `src/ui` | LVGL theme, shell, prayer widget, settings pages, translations, formatting and generated fonts. |
| `test/host` | Host unit tests for the plain C++ modules. |
| `tools` | Font generation, font coverage check and the host UI preview. |

## Conventions

- Persist only through `src/storage`. A change to `Preferences` requires a new `kPreferencesSchema` value, documented defaults and validation. Older records are rejected and the device returns to first-run setup; there is no migration code.
- Append to persisted enumerations (calculation method IDs, zone catalog indices, locales); never reorder after a release.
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
```

## UI preview

The preview renders the real UI sources on the workstation with representative data and writes 480 × 480 PNG files (home in several locales and both themes, every settings page, setup steps and the alert). It reuses the LVGL sources that the first firmware build places in `managed_components` and needs zlib.

```sh
pio run -e nuros-unknown          # once, fetches LVGL
cmake -S tools/ui-preview -B build/ui-preview
cmake --build build/ui-preview
./build/ui-preview/nuros_ui_preview build/ui-preview
```

The manually dispatched CI workflow runs these checks and builds all three firmware environments. Firmware build commands and profile selection are in the installation guide. [Installation](INSTALLATION.md) · [CI workflow](../.github/workflows/ci.yml)
