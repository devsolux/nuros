# Changelog

All notable changes to NurOS are documented here. The project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.0] - Unreleased

### Added

- Firmware for the Guition ESP32-S3-4848S040 480 × 480 touchscreen with mutually exclusive UNKNOWN (default), RELAY and AUDIO capability profiles.
- Local prayer calculation with 25 methods (23 established, two custom), Standard/Hanafi Asr, high-latitude rules, per-prayer adjustments, Qiyam and tabular Hijri date. Isha after local midnight is supported at high latitudes.
- UTC schedule with all 417 geographic IANA time zones (generated from tzdata 2026f), stored by name. The time zone page searches by city or country code, suggests the zones nearest to the position, and keeps UTC as the fallback. Custom POSIX rules, DST handling and manual-time gap/fold rejection.
- Explicit clock validity: manual entry, SNTP or a warm reset within the same power session. Alerts are suppressed while the clock is invalid.
- Restart-safe alert deduplication with a monotonic NVS ledger.
- Modern LVGL interface for the 480 × 480 panel: design system with dark, light and automatic themes; home screen with 96 px clock, weekday, Hijri date, next-prayer countdown with progress and a daily prayer grid; sectioned settings with draft/save editors, sliders, switches, steppers and date/time wheels; guided first-run setup; full-screen alert with dismiss; toasts; idle dimming with wake-tap protection and automatic return to the home screen.
- Ten UI locales with runtime switching, English fallback, Arabic RTL layout, localized weekday and Hijri month names, and embedded 20/28 px multilingual and 96 px clock fonts.
- Wi-Fi management: an on/off switch, asynchronous scans of 2.4 GHz networks with signal strength and security, password entry on the touchscreen keyboard, hidden networks by name, **Forget network**, automatic reconnection with backoff, and a connection and internet status in all ten languages. Turning Wi-Fi off keeps the device fully offline.
- Wi-Fi passwords are stored only in builds with NVS encryption (HMAC eFuse key); the default build keeps them until the next restart and says so on the Wi-Fi page.
- First-run setup in three steps: language, Wi-Fi, and a summary. After joining a network, the device synchronizes the clock and detects its position, city and time zone through an IP geolocation service (two configurable HTTPS services, bounded, nothing logged), then proposes the calculation method and Asr rule customary in the country. Every value stays editable, and **Skip** leads to an offline path through the time zone search.
- AUDIO profile: MP3 and PCM WAV playback, a user-selected Adhan, verified resumable SD copies, consent-based HTTPS streaming and a synthesized chime.
- Adhan picker with 231 recordings in nine regions. Each row shows the title (Arabic title in the Arabic interface) and the size in MiB. The selected recording is downloaded to the SD card and verified so it plays offline (offline first). Without a verified copy, it is streamed from its GitHub release (realtime). Downloads resume with HTTP range requests, and redirects stay on GitHub hosts. A user's `adhan.mp3` or `adhan.wav` on the card still plays first.
- Embedded recording catalog generated from `docs/adhan/links.json`, with host tests and a CI freshness check.
- One-time preview in the Adhan picker: tapping a recording chooses it and plays it once, from the verified card copy or a stream. A bar below the list shows the state and a Stop button. Leaving the picker stops the preview, and a preview never interrupts a prayer alert.
- Automatic download retries after 1, 5 and 15 minutes, then hourly. A transfer that receives nothing for 20 s or loses Wi-Fi ends early instead of waiting for its overall limit.
- Adhan status messages for a full SD card and for Wi-Fi being off.
- A separate Fajr Adhan, which adds *as-salatu khayrun min an-nawm*. Its picker opens on the 16 recordings labelled Fajr, and **Same as other prayers** uses the general Adhan at Fajr. Both recordings are downloaded to the card and verified, and a user's `adhan-fajr.mp3` or `adhan-fajr.wav` plays first at Fajr.
- Task watchdog supervision, core dumps to flash and periodic heap and stack diagnostics.
- Manufacturer-verified 16 MHz panel timing and GT911 touch detection at either I²C address.
- Host unit tests for calculation, civil time, scheduling and localization, and a host UI preview renderer.
- microSD hot-swap storage manager on all profiles: optional debounced card-detect interrupt, removal probes on boards without a switch, gated I/O that fails fast on removal, file leases with deferred unmount, a shared SPI bus mutex with an explicit panel handoff, and `NUROS_STORAGE_EVENT` notifications.
- Procedure for converting a relay board to the audio variant by moving the 0 Ω links R25–R27 to R21–R23, with the location of the links and of the speaker connector P7, checks and a first-start test. A speaker on P7 stays silent until R21–R23 are fitted. [Hardware](docs/HARDWARE.md#converting-a-relay-board-to-audio)
- A bridged audio fitting: R21–R23 are added beside the kept R25–R27, so a speaker on P7 and an amplifier module on H1 play together from the same AUDIO build. The relay daughterboard must stay off H1. Not yet verified on a unit. [Audio fittings](docs/HARDWARE.md#audio-fittings)
- Wiring and checks for an I²S amplifier module such as the MAX98357A on the relay header H1, so a relay board without its daughterboard can play sound with the AUDIO build and no soldering. Not yet verified on a unit. [Hardware](docs/HARDWARE.md#amplifier-module-on-h1)
- Format recovery for SD cards that NurOS cannot read (exFAT, NTFS, unformatted or damaged). A dialog offers to format the card. A confirmation page shows its size, warns that every file will be erased and reports progress. The card is formatted as FAT32 (FAT16 up to 2 GB) only if its hardware identity still matches the confirmed card.

### Changed

- Sound is on by default (mute off, volume 50%), so the Adhan plays at prayer times without changing settings first. Settings saved earlier keep their mute choice.
- **Allow downloads** and **Allow online streaming** are on by default. Wi-Fi stays off until the user turns it on, which is the consent for online media. With a card inserted the selection is downloaded; without one, or until the copy is verified, it is streamed. Settings saved earlier keep their choices.
- A new device has recordings selected: Mishary Rashid Alafasy 1 — Kuwait for Dhuhr through Isha and Mishary Rashid Alafasy 3 — Fajr Kuwait for Fajr. **Chime only** remains in the picker.
- A source that fails after it became audible ends playback. A partly played Adhan is no longer followed by another source or the chime.
- The home screen shows the SD card icon whenever a card is mounted, on every profile.
- On boards without a card-detect switch, a card inserted after startup is mounted within about 3 s, without **Rescan card**. Removing a card that could not be read clears its error, and a different card is checked; the same card is not mounted again.
- The serial log names the source, format and output settings of every playback, the step at which a silent one stopped, which signal drives each amplifier pin and the loudest sample sent to the amplifier. A troubleshooting table tells software faults from board faults. [No sound](docs/HARDWARE.md#no-sound)
- A streamed Adhan or preview no longer stays silent when internal memory runs short: the audio output and its DMA buffers are reserved when the media task starts instead of at the first decoded frame, and TLS buffers move to PSRAM.
- The settings menu shows the chosen Adhan under **Notifications and sound**, and the SD card status and size under **Device**, updated while the menu is open. The Adhan section now comes first on **Notifications and sound**.
- Preferences schema 3 stores the selected recordings for the Adhan and the Fajr Adhan. Settings saved by earlier builds are rejected, and the device starts first-run setup again.
- The media task stack grows from 10 KiB to 20 KiB, and the I²S DMA ring from 4 KiB to 22.5 KiB, for MP3 decoding and streaming.
- The amplifier always receives standard I²S at 48 kHz in 32-bit slots, the reference format of its datasheet, and every recording is converted to that rate. Recordings at 22.05 and 44.1 kHz sent at their own rate in 16-bit slots were not heard on the reference unit, although the log showed the signal at the pins. [Audio](docs/AUDIO.md#decoding-and-output)

### Fixed

- Choosing Auto, Dark or Light under **Settings → Display** had no effect: the selection snapped back and **Save** stored the previous theme. The segmented control now reports a choice when the finger is lifted, after the tapped option is selected.

### Removed

- The build-time **NurOS licensed recording** options (`CONFIG_NUROS_ADHAN_URL`, `CONFIG_NUROS_ADHAN_BYTES`, `CONFIG_NUROS_ADHAN_SHA256`). The recording is now chosen on the device from the embedded catalog.
