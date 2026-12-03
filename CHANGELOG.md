# Changelog

All notable changes to NurOS are documented here. The project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.0] - Unreleased

### Added

- Firmware for the Guition ESP32-S3-4848S040 480 × 480 touchscreen with mutually exclusive UNKNOWN (default), RELAY and AUDIO capability profiles.
- Local prayer calculation with 25 methods (23 established, two custom), Standard/Hanafi Asr, high-latitude rules, per-prayer adjustments, Qiyam and tabular Hijri date. Isha after local midnight is supported at high latitudes.
- UTC schedule with POSIX timezone catalog, offline zone suggestion, custom rules, DST handling and manual-time gap/fold rejection.
- Explicit clock validity: manual entry, SNTP or a warm reset within the same power session. Alerts are suppressed while the clock is invalid.
- Restart-safe alert deduplication with a monotonic NVS ledger.
- LVGL interface with home screen, settings, first-run setup, brightness, idle dimming with wake-tap protection and factory reset.
- Ten UI locales with runtime switching, English fallback, Arabic RTL shaping and an embedded multilingual font subset.
- Optional Wi-Fi station with bounded reconnects and SNTP; RAM-only credentials.
- AUDIO profile: local PCM WAV playback, verified resumable SD provisioning, consent-based HTTPS streaming and a synthesized chime.
- Task watchdog supervision, core dumps to flash and periodic heap and stack diagnostics.
- Host unit tests for calculation, civil time, scheduling and localization.
