# NurOS

NurOS (from the Turkish *nur*, “light”) is an offline-first prayer clock for the Guition ESP32-S3-4848S040 4-inch 480 × 480 touchscreen. It is an ESP-IDF application on the SDK's FreeRTOS kernel with an LVGL user interface.

**Status: independent qualification pending.** All firmware profiles build and the host tests pass; the firmware has not yet been qualified on hardware. Start with the default `nuros-unknown` profile. [Implementation report](docs/IMPLEMENTATION_REPORT.md)

![Home screen, dark theme](docs/images/home-dark.png) ![Home screen, light theme](docs/images/home-light.png) ![Arabic, right-to-left](docs/images/home-arabic.png)

*Screens rendered by the host UI preview from the firmware sources.*

## Features

- Local astronomical prayer times: 23 established calculation methods plus custom angles and custom interval, Standard or Hanafi Asr, three high-latitude rules, per-prayer minute adjustments and Qiyam (last third of the night). [Calculation rules](docs/PRAYER_CALCULATION.md)
- Modern 480 × 480 touch interface: large clock, weekday, Gregorian and Hijri date, next-prayer card with countdown and progress, and a daily grid highlighting the current and next prayer. Dark, light and automatic (dark from Maghrib to sunrise) themes. [UI design](docs/WIDGET_DEVELOPMENT.md)
- Three-step first-run setup: language, Wi-Fi, then a summary. With Wi-Fi the device detects its position, city and time zone, synchronizes the clock and proposes the calculation method customary in the country. Without Wi-Fi, search the time zone (UTC as the fallback) and enter the coordinates and the time by hand. No SD card is needed.
- UTC-based scheduling with all 417 geographic IANA time zones, automatic DST, half- and quarter-hour offsets, and rejection of nonexistent or ambiguous manual times.
- 24-hour clock by default, 12-hour AM/PM on request. Ten built-in UI languages: English, German, French, Italian, Dutch, Spanish, Turkish, Arabic (RTL), Indonesian and Simplified Chinese. [Languages](docs/INTERNATIONALIZATION.md)
- Full-screen prayer alerts with restart-safe deduplication; brightness slider with live preview and idle dimming.
- Optional Wi-Fi with network scanning, signal strength, hidden networks, automatic reconnection and an internet indicator. Prayer times keep working offline. The password is stored only in builds with NVS encryption; otherwise it lasts until the next restart. [Security](docs/SECURITY.md#credentials)
- On identified audio hardware: choose one of 231 Adhan recordings by region, with title and size in MiB, and a separate Fajr Adhan; Mishary Rashid Alafasy's general and Fajr recordings are preselected. The recordings are downloaded to microSD and verified so it plays offline, or streamed from GitHub when there is no card. Tapping a recording plays it once so you can compare. Your own `adhan.mp3` or `adhan.wav` (and `adhan-fajr.*` at Fajr) takes precedence, and a built-in chime is the fallback. Nothing is fetched until you turn on Wi-Fi; downloads and streaming each have their own switch. [Audio and storage](docs/AUDIO.md)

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
