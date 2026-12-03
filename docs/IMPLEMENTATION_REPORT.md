# NurOS 1.0.0 implementation report

**PARTIALLY IMPLEMENTED — INDEPENDENT QA PENDING**

All firmware features for 1.0.0 are implemented in source. Two blockers remain outside the code: the creators, permissions and licenses of the hosted Adhan recordings are not recorded, and hardware qualification has only started. The reference unit (16 MB flash, 8 MB PSRAM, relay variant per its owner) runs NurOS on the AUDIO profile after its owner followed the relay-to-audio instructions, and **Test sound** plays the chime. Recorded Adhan playback, streaming and downloads are not yet tested.

## Verification record

| Check | Result (2026-12-03, macOS workstation) |
| --- | --- |
| Firmware builds | `pio run -e nuros-unknown -e nuros-relay -e nuros-audio` with PlatformIO Core 6.2.0, Espressif32 9.0.0, ESP-IDF 6.1.1: all three succeed without warnings in project sources. Images: 2,256,784 B (UNKNOWN, RELAY), 2,542,288 B (AUDIO); static RAM 54,876 B (UNKNOWN, RELAY) and 55,084 B (AUDIO). The build re-resolved `dependencies.lock` for `esp_audio_codec` 2.6.2. |
| Host unit tests | 44 cases, 0 failures, no compiler warnings, AddressSanitizer and UBSan enabled (Apple Clang). |
| Documentation links, font coverage, catalog freshness | Pass. Fonts regenerated from hash-verified Noto originals with lv_font_conv 1.5.3; the clock font output was unchanged. |
| UI preview | All pages, both themes and six locales rendered with `tools/ui-preview`; layout, clipping and right-to-left order reviewed visually. The Adhan picker (English dark and light, German, Arabic, Chinese, with the preview bar idle and playing), the Fajr picker (Fajr group, **Same as other prayers**, a region, Arabic) and the AUDIO notifications page (stored, downloading, chime only, Wi-Fi off, Fajr following the Adhan, Arabic) were reviewed with both preview binaries. |
| Board identification (read-only) | esptool 5.4.0 over the CH340 bridge: ESP32-S3 (QFN56) revision 0.2, 16 MB quad flash, 8 MB embedded PSRAM, secure boot and flash encryption disabled. The installed application is the factory Arduino firmware (built 25 Nov 2023, ESP-IDF 5.1.1). The owner reports the relay variant. Nothing was written to the board. |
| Flashing and first boot | `pio run -e nuros-unknown -t upload` on the reference unit (relay variant, links not yet moved) wrote the bootloader, partition table and 2,256,784 B application with verified hashes. At the owner's request there was no backup, so the factory firmware is gone; the chip was not erased. The boot log shows QIO flash at 80 MHz, 8 MB octal PSRAM passing its test, NurOS 1.0.0 with profile UNKNOWN, ST7701 panel initialization, GT911 touch ID 911 and no settings storage error. Without a card, SD initialization timed out and the GPIO driver warned about GPIO 42 (card chip select). |
| AUDIO upload and boot | At the owner's request after the [relay-to-audio procedure](HARDWARE.md#converting-a-relay-board-to-audio), `pio run -e nuros-audio -t upload` wrote the 2,542,288 B application with verified hashes. The boot log shows profile AUDIO, internal heap 218,563 B free (minimum 169,608 B, largest DMA block 126,976 B) and media task stack headroom 19,636 of 20,480 B before any playback; the rest matches the UNKNOWN boot. The I²S pins are configured only when sound plays, so booting does not drive GPIO 1, 2 or 40. The link state and the speaker were not checked. |
| Hardware behavior (owner report) | On the AUDIO build, setup and **Settings** work by touch and **Test sound** plays the chime through the on-board NS4168 and speaker, so I²S reaches the amplifier. No relay clicked during playback, which fits R25–R27 being removed (an unplugged daughterboard would also be silent). Not yet tested: MP3 decoding of a recording, streaming, card downloads, the Fajr selection, previews and volume levels. No measurements were taken. [Converting a relay board](HARDWARE.md#converting-a-relay-board-to-audio) |

## Provenance

The prayer calculator, method table and calendar arithmetic derive from InkSalah by limengdu (MIT). The exact upstream commit of the imported snapshot is unknown. NurOS 1.0.0 starts a fresh version history on the `main` branch of [devsolux/nuros](https://github.com/devsolux/nuros). No release tag or published release exists. Earlier targets, UI, configuration formats, assets and tests are not part of this code base, and no settings migration exists. [Notices](../NOTICE.md)

## Implementation status

| Area | Implemented | Remaining evidence or limitation |
| --- | --- | --- |
| Version and repository | `version.txt` 1.0.0 as sole version source, fresh changelog, English technical content, vendor-neutral agent instructions, manually dispatched CI. | Exact upstream commit unknown. |
| Dependencies | PlatformIO Espressif32 9.0.0 (ESP-IDF 6.1.1), LVGL 9.6.0~1, ST7701 2.0.3, panel IO 1.0.1~1, GT911 1.2.2, esp_audio_codec 2.6.2, resolver lock. [Development](DEVELOPMENT.md) | Re-resolve the lock after every manifest change. |
| Architecture | Controller, UI, media and station owners; one-slot queues; atomic-flag callbacks; task watchdog; core dump; hourly diagnostics. [Architecture](ARCHITECTURE.md) | Concurrency review under load; watchdog fault injection. |
| UI | Design system with dark/light/auto themes, home widget (96 px clock, next-prayer card, daily grid), sectioned settings with draft/save editors, setup wizard, alert overlay, toasts, idle dimming and return-to-home, widget registry, host preview. [UI](WIDGET_DEVELOPMENT.md) | Colors, touch accuracy, responsiveness and minimum usable brightness on the physical panel. |
| Prayer engine | 25 methods, Standard/Hanafi Asr, three high-latitude rules, seven adjustments, Qiyam, tabular Hijri, post-midnight Isha. [Calculation](PRAYER_CALCULATION.md) | Comparison with independent references across methods and latitudes. |
| Schedule and alerts | Three-day UTC agenda, windows, countdown, 60 s eligibility, monotonic NVS ledger, jump cancellation. | Restart, DST and clock-jump behavior on the device. |
| Time and setup | Explicit time sources (none, manual, SNTP, retained across warm reset), manual entry with gap/fold rejection, 50-entry zone catalog, conservative offline suggestion, custom POSIX rules, 24-hour default and 12-hour option, setup without Wi-Fi or SD. | No battery-backed RTC on the reference board. libc handling of all catalog rules on the target. |
| Internationalization | Ten locales, compile-time column check, English fallback, RTL Arabic, embedded font subset, coverage tool. [Internationalization](INTERNATIONALIZATION.md) | Native-speaker review; on-device clipping and glyph inspection. |
| Hardware profiles | UNKNOWN (default), RELAY, AUDIO; central pin ownership; I²S only on AUDIO; no relay control. [Hardware](HARDWARE.md) | Audio rework and speaker on the reference unit; relay driver polarity and pre-initialization pin levels. |
| Storage and audio | Hot-swap storage manager with leases, gated I/O and status probes ([Storage](STORAGE.md)), SD mount, user-confirmed FAT32 format of unreadable cards, capacity reporting, MP3 and PCM WAV playback, embedded catalog of 231 recordings with a region picker, a separate Fajr selection and one-time previews, verified resumable SD copies with timed retries, streaming from GitHub releases with a redirect allowlist, chime, visual fallback, single media owner. [Audio](AUDIO.md) | **Blocker:** creators and licenses of the hosted recordings are not recorded; this matters most for the two preselected recordings, which every new device fetches once Wi-Fi is on. MP3 decoding load, stream start time, redirects, previews, Fajr selection, retries and stall detection, SD removal during I/O, formatting, the card-detect path, power loss and speaker compatibility untested on hardware. |
| Configuration and security | Versioned validated preference blob, confirmed factory reset with damaged-partition recovery, RAM-only credentials, TLS verification, bounded inputs. [Security](SECURITY.md) | NVS failure handling and consent transitions on the device. Settings are not encrypted at rest. |
| Resources | Proposed budgets for flash, PSRAM, DMA, stacks, heap and timing. | All values unmeasured. |
| Tests | Host tests for calculator, dates, timezone rules, manual time, schedule, alerts, localization and the recording catalog (lookups, URLs, card paths, sizes, MP3 signatures, redirect allowlist), with sanitizers; catalog freshness check; documentation link and font coverage checks; UI preview renderer. | Executed on the workstation (see verification record). Firmware-level and hardware tests do not exist yet. |

## Decisions made without explicit guidance

- **Clock validity.** A warm reset keeps a clock that a reliable source set earlier in the same power session (RTC no-init marker plus reset reason). A cold start always requires manual time or SNTP.
- **High-latitude Isha.** Isha may fall after local midnight instead of making the day unavailable. Fajr through Maghrib must still lie within the civil day.
- **Credentials.** RAM-only storage was kept, because protecting stored credentials requires irreversible eFuse configuration.
- **Partitions.** One 16,256 KiB factory slot plus a 64 KiB core-dump partition. OTA slots were not reserved: a pre-flashed board may carry stale OTA data, and no update mechanism exists yet.
- **Watchdog.** Task watchdog timeout 10 s with panic, so that a hung UI or controller restarts and keeps a valid clock.
- **Zone suggestion.** Nearest reference city within 100 km, refused near a different civil rule. Zones with irregular rules (for example, Morocco) are left to custom rules.
- **Audio format.** MP3 through Espressif's decoder, because the published recordings are MP3 and PCM copies would be several times larger. Canonical 16 kHz mono 16-bit PCM WAV remains supported for user files. Input, output and DMA buffers stay bounded.
- **Online media defaults.** Downloads and streaming are on by default, and Wi-Fi, which is off by default, is the consent. A user who turns on Wi-Fi and chooses an Adhan expects to hear it; either switch still turns its part off. [Defaults and consent](AUDIO.md#defaults-and-consent)
- **Default recording.** Mishary Rashid Alafasy 1 — Kuwait (1.8 MiB) is preselected. He heads the collection's list of well-known muezzins, and the recording is a general Adhan: the catalog labels his Fajr versions separately, so this one serves Dhuhr through Isha. Its size suggests a full-length recording; it has not been listened to on the device. Like every catalog entry, its license is not recorded.
- **Fajr Adhan.** Fajr has its own selection, by default Mishary Rashid Alafasy 3 — Fajr Kuwait (1.4 MiB), the same muezzin as the general default. An empty selection means **Same as other prayers**; there is no chime-only choice for Fajr. The picker groups the recordings whose file name contains the word `fajr`; titles are not checked by ear. Both recordings are kept on the card, and a user's `adhan-fajr.*` plays first at Fajr. At Fajr the general Adhan is never used in place of an unavailable Fajr recording, because it lacks the Fajr phrase.
- **Previews.** Tapping a recording plays it once. The request is explicit, so mute and the streaming switch do not apply, but a preview never displaces a prayer alert and never falls back to the chime.
- **No second source after audible failure.** A partly heard Adhan followed by another recording or the chime would be confusing, so playback ends instead.
- **Fonts.** A digits-only 96 px Roboto font renders the clock; 20 px and 28 px multilingual subsets cover body text and headings. Line heights are tightened in code because the generated metrics reserve room for rare stacked Arabic marks.
- **Panel timing.** The manufacturer-verified 16 MHz timing replaces Espressif's 26 MHz board definition to lower PSRAM bandwidth.
- **Right-to-left numbers.** Times and dates use separate left-to-right labels because LVGL misorders digits and separators in mixed Arabic labels.

## Assets and sources

No Adhan recording is bundled. The firmware embeds a catalog (file names, titles, sizes and SHA-256 digests) of recordings published as release assets of this repository. It is generated from `docs/adhan/links.json`, and the device fetches only the recording the user selects. Fonts are OFL 1.1; the panel initialization table is Apache-2.0. [Notices](../NOTICE.md) · [Audio sources](AUDIO.md)

## Verification references

| Topic | Document |
| --- | --- |
| Build, upload, backup and recovery | [Installation](INSTALLATION.md) |
| Pins, profiles and memory assumptions | [Hardware](HARDWARE.md) |
| Ownership, clock authority, alerts, partitions and budgets | [Architecture](ARCHITECTURE.md) |
| Calculation, high latitudes and timezones | [Prayer calculation](PRAYER_CALCULATION.md) |
| Release gates | [Release](RELEASE.md) |
