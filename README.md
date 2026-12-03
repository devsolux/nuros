# NurOS

NurOS (from the Turkish *nur*, “light”) is an offline-first prayer clock for the Guition ESP32-S3-4848S040 4-inch 480 × 480 touchscreen. It is an ESP-IDF application on the SDK's FreeRTOS kernel with an LVGL user interface.

**Status: independent qualification pending.** The firmware has not yet been built, tested or run on hardware as part of a recorded qualification. Start with the default `nuros-unknown` profile. [Implementation report](docs/IMPLEMENTATION_REPORT.md)

## Features

- Local astronomical prayer times: 23 established calculation methods plus custom angles and custom interval, Standard or Hanafi Asr, three high-latitude rules, per-prayer minute adjustments and Qiyam (last third of the night). [Calculation rules](docs/PRAYER_CALCULATION.md)
- Home screen with large clock, Gregorian and tabular Hijri date, current prayer window, next-prayer countdown and the daily schedule.
- First-run setup without Wi-Fi or SD card: language, coordinates, timezone (with offline suggestion), manual date and time, prayer preferences.
- UTC-based scheduling with POSIX timezone rules, automatic DST, half- and quarter-hour offsets, and rejection of nonexistent or ambiguous manual times.
- 24-hour clock by default, 12-hour AM/PM on request. Ten built-in UI languages: English, German, French, Italian, Dutch, Spanish, Turkish, Arabic (RTL), Indonesian and Simplified Chinese. [Languages](docs/INTERNATIONALIZATION.md)
- Per-prayer visual alerts with restart-safe deduplication; backlight brightness and idle dimming.
- Optional Wi-Fi for SNTP time synchronization. Credentials stay in RAM only.
- On identified audio hardware: local WAV playback from microSD, consent-based verified download to SD or online streaming of a configured licensed recording, and a built-in chime. [Audio and storage](docs/AUDIO.md)

## Getting started

1. Install VS Code and the PlatformIO IDE extension, then open this folder. [Installation](docs/INSTALLATION.md)
2. Identify your board variant before selecting a profile. [Hardware profiles](docs/HARDWARE.md)
3. Build and upload `nuros-unknown`, then complete first-run setup on the display.

## Engineering

- [Architecture and resource budgets](docs/ARCHITECTURE.md)
- [Development, dependencies and host tests](docs/DEVELOPMENT.md)
- [Widget development](docs/WIDGET_DEVELOPMENT.md)
- [Security design](docs/SECURITY.md)
- [Release process](docs/RELEASE.md) and [changelog](CHANGELOG.md)
- [Repository instructions](AGENTS.md), [contributing](CONTRIBUTING.md), [license](LICENSE) and [third-party notices](NOTICE.md)
