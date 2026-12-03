# Changelog

All notable changes to NurOS are documented here. The project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.0] - Unreleased

### Added

- Firmware for the Guition ESP32-S3-4848S040 480 × 480 touchscreen with mutually exclusive UNKNOWN (default), RELAY and AUDIO capability profiles.
- Local prayer calculation with 25 methods (23 established, two custom), Standard/Hanafi Asr, high-latitude rules, per-prayer adjustments, Qiyam and tabular Hijri date. Isha after local midnight is supported at high latitudes.
- UTC schedule with POSIX timezone catalog, offline zone suggestion, custom rules, DST handling and manual-time gap/fold rejection.
- Explicit clock validity: manual entry, SNTP or a warm reset within the same power session. Alerts are suppressed while the clock is invalid.
- Restart-safe alert deduplication with a monotonic NVS ledger.
- Modern LVGL interface for the 480 × 480 panel: design system with dark, light and automatic themes; home screen with 96 px clock, weekday, Hijri date, next-prayer countdown with progress and a daily prayer grid; sectioned settings with draft/save editors, sliders, switches, steppers and date/time wheels; guided first-run setup; full-screen alert with dismiss; toasts; idle dimming with wake-tap protection and automatic return to the home screen.
- Ten UI locales with runtime switching, English fallback, Arabic RTL layout, localized weekday and Hijri month names, and embedded 20/28 px multilingual and 96 px clock fonts.
- Optional Wi-Fi station with bounded reconnects and SNTP; RAM-only credentials.
- AUDIO profile: local PCM WAV playback, verified resumable SD provisioning, consent-based HTTPS streaming and a synthesized chime.
- Task watchdog supervision, core dumps to flash and periodic heap and stack diagnostics.
- Manufacturer-verified 16 MHz panel timing and GT911 touch detection at either I²C address.
- Host unit tests for calculation, civil time, scheduling and localization, and a host UI preview renderer.
- microSD hot-swap storage manager on all profiles: optional debounced card-detect interrupt, removal probes on boards without a switch, gated I/O that fails fast on removal, file leases with deferred unmount, a shared SPI bus mutex with an explicit panel handoff, and `NUROS_STORAGE_EVENT` notifications.
- Format recovery for SD cards that NurOS cannot read (exFAT, NTFS, unformatted or damaged). A dialog offers to format the card. A confirmation page shows its size, warns that every file will be erased and reports progress. The card is formatted as FAT32 (FAT16 up to 2 GB) only if its hardware identity still matches the confirmed card.
