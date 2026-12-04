# Audio and storage

Visual notifications work on all profiles. Select the AUDIO profile only for a verified board and compatible speaker: sound is on by default, so an AUDIO build plays at the first prayer time once the clock is valid. Settings for muted playback and per-prayer alerts are independent. [Hardware](HARDWARE.md)

## Defaults and consent

| Setting | Default | Effect |
| --- | --- | --- |
| Mute | Off | Prayer times are heard without changing settings. |
| Volume | 50% | |
| Prayer alerts | All five on | Fajr, Dhuhr, Asr, Maghrib and Isha. |
| Adhan | Mishary Rashid Alafasy 1 — Kuwait (1.8 MiB) | The general Adhan, for Dhuhr, Asr, Maghrib and Isha. **Chime only** and the other recordings are in the picker. |
| Fajr Adhan | Mishary Rashid Alafasy 3 — Fajr Kuwait (1.4 MiB) | The Fajr Adhan adds *as-salatu khayrun min an-nawm*. **Same as other prayers** plays the Adhan above at Fajr too. |
| Allow downloads | On | Copies the selected recording to an inserted SD card. |
| Allow online streaming | On | Streams it when no verified copy is on a card. |
| Wi-Fi | Off | Nothing is downloaded or streamed until you turn Wi-Fi on. |

Turning on Wi-Fi is the consent for online media. Both media switches default to on so that the selected Adhan works once a connection exists, and either switch turns its part off. A new device therefore plays the chime until Wi-Fi is on. It then streams the default recordings, or downloads both to an inserted card and plays them offline from then on. Wi-Fi credentials stay in RAM, so after a power loss the device has no connection until you enter them again. A verified copy on the card keeps working then, which makes the card the reliable source. [Security](SECURITY.md)

## Choosing an Adhan

On the AUDIO profile, the settings menu shows the chosen Adhan under **Notifications and sound**. The **Adhan** section at the top of that page shows two selections, each with its region and download size: the Adhan for Dhuhr, Asr, Maghrib and Isha, and below it the Fajr Adhan (marked *Fajr*). Tap either to open its picker. Choose a region; each entry shows how many recordings it holds. Each row shows the title and the size in MiB, rounded to one decimal. The Arabic interface shows the Arabic title when the release lists one. **Chime only** uses the built-in chime.

The Fajr picker opens on **Fajr recordings**, the 16 recordings whose name marks them as a Fajr Adhan; the regions follow, so any recording can be chosen for Fajr. Its first row, **Same as other prayers**, plays the Adhan above at Fajr; if that is the chime, the chime plays. There is no separate chime-only choice for Fajr.

Tapping a row chooses it and plays it once, so you hear what you choose. The picker stays open, so several recordings can be compared. A bar below the list shows the state (a hint, *Playing*, offline or failed) and **Stop playback** while a preview plays. Tapping another row stops the current preview and starts the new one. **Same as other prayers** previews the Adhan of the other prayers. Leaving the picker stops it as well. **Back** returns with the choice in the page's draft, and **Save** applies it.

A preview plays the verified copy on the card when the tapped recording is one of the saved selections; otherwise it streams. It uses the volume shown on the page. Because you asked for it, mute and the streaming switch do not apply, but Wi-Fi must be connected for a stream. Without a connection the bar says so at once. A preview never interrupts a prayer alert: during an alert, taps only change the choice, and a prayer time that begins during a preview replaces it. A preview never falls back to the chime.

The picker lists 231 MP3 recordings in nine regions. Each region is a release of this repository, tagged `adhan-<region>`, and each recording is one release asset. The catalog is embedded at build time with the exact size and SHA-256 digest of every file. The device never queries the GitHub API and never downloads a listing. [Collection](adhan/README.md) · [Catalog](../src/audio/adhan_catalog.h)

Below the selections, a status line says where the saved recordings will play from. It covers both and appears only while the page shows the saved choices:

| Status | Condition |
| --- | --- |
| Downloading, with a progress bar | A download is running. |
| Saved on the SD card. Plays offline. | Copies of both recordings were verified on the mounted card. |
| Not enough free space on the SD card | A download of the latest attempt did not fit (file plus 1 MiB reserve). |
| Turn on Wi-Fi to download or stream it | Wi-Fi is off and a recording has no verified copy; until then the chime plays for it. |
| Not on the SD card yet. Downloads when online. | A card is mounted and downloads are allowed. |
| Streams online at prayer time. | No card or downloads off, and streaming is allowed. |
| Insert an SD card and allow downloads, or allow online streaming. | Neither path is allowed. |

**Download recording**, shown while downloads and Wi-Fi are on, starts an attempt at once.

## Source selection

At a fresh enabled boundary, the media task tries these sources in order and plays the first that works. At Fajr, *selected recording* means the Fajr selection, or the Adhan when Fajr uses **Same as other prayers**.

1. Your own recording at the card root: at Fajr `adhan-fajr.mp3` and `adhan-fajr.wav` first, then at every prayer `adhan.mp3`, then `adhan.wav`.
2. The selected recording, from a copy on the card whose digest was verified since the card was mounted.
3. The same recording streamed from its GitHub release, if online streaming is allowed and Wi-Fi is connected.
4. The synthesized chime.

Once a source is audible, a failure ends playback: a card removed or a connection lost halfway through does not start a second Adhan or the chime. A source that fails before anything was heard passes on to the next. There is no bundled Adhan asset. The visual alert is independent of playback success. Readable local files remain eligible on a full or write-protected card. Network and file I/O run on the media task under a storage lease; removing the card during playback or download stops that source without blocking. A later alert supersedes a pending one. Stop, rescan, a settings change or a discontinuous clock adjustment can cancel playback. Playback must start within 15 seconds of the boundary.

## Offline first: copy on the card

Whenever a card is mounted and a recording is selected, the media task checks the card for it: the Adhan first, then the Fajr Adhan if it is a different recording. This happens after boot, after a card is inserted or swapped, after a new selection and after a change of download permission. A copy found on the card is read in full and checked against the catalog size and SHA-256 once per mount. Only a verified copy plays.

When no copy exists, **Allow downloads** is on, Wi-Fi is connected and the clock is valid, the media task downloads the recording. The valid clock is needed for certificate checks. One progress bar covers both downloads. If one recording fails, the other is still checked and downloaded, and the failed one is retried.

- The copy is stored as `/nuros/<sha256>.mp3`. Identical audio listed under several titles is stored once.
- Before staging, the card needs the remaining bytes of that file plus a 1 MiB reserve. [Storage](STORAGE.md)
- Data is staged in `/nuros/<sha256>.part`. An interrupted download resumes with an HTTP range request. If the server sends the whole file instead, the staged prefix must match it byte for byte.
- After flush, sync and a size and SHA-256 check, a same-directory rename creates the final file.
- A complete staging file with the wrong digest is renamed `/nuros/<sha256>.bad` and kept for inspection. The next attempt starts over. While an older `.bad` file exists, the staging file stays where it is and that recording is not downloaded again until one of the two files is removed.
- A final file with the wrong digest is left untouched and never played.
- A failed attempt is retried automatically after 1, 5 and 15 minutes, then hourly, while the card stays mounted and downloads remain permitted. A new card, selection, permission, connection or **Download recording** starts again at the first step. A retry interrupted by a prayer time resumes afterwards.
- Copies of earlier selections and interrupted staging files stay on the card. Choosing that recording again uses or resumes them. NurOS does not delete them.

FAT power-loss behavior and cards with hardware write protection still need qualification on hardware.

## Realtime: streaming from GitHub

Without a verified copy, the recording is streamed at prayer time from its release when **Allow online streaming** is on and Wi-Fi is connected. This covers a device with no card, with downloads off or with a download in progress. TLS authenticates the stream, and the response must have the exact catalog length. Its digest cannot be checked before playback begins. Streamed audio is not stored on the card or in internal flash. If the stream fails before anything is heard, the chime plays; if it fails later, playback ends.

## Scenarios

The tables assume the AUDIO profile and a selected recording, which a new device has by default. At Fajr they apply to the Fajr selection. A user `adhan.mp3` or `adhan.wav` on the card always plays first, and at Fajr `adhan-fajr.mp3` or `adhan-fajr.wav` before it.

### At a prayer time

Requires a valid clock, that prayer's alert on, sound on and volume above zero. *Verified copy* means a copy checked on the current mount.

| Card | Verified copy | Wi-Fi connected | Streaming | Plays |
| --- | --- | --- | --- | --- |
| Inserted | Yes | Any | Any | Card copy, offline |
| Inserted | No (download pending, running or failed) | Yes | On | Stream; a running download pauses and resumes afterwards |
| Inserted | No | No | Any | Chime |
| Inserted | No | Yes | Off | Chime |
| None or removed | — | Yes | On | Stream |
| None or removed | — | No | Any | Chime |
| Any | — | Any | Any, but **Chime only** selected (at Fajr: **Same as other prayers** with **Chime only**) | Chime |

Further cases:

- Muted, volume 0 or that prayer's alert off: no sound. The visual alert follows the alert switch.
- Clock not valid: no alert and no download.
- No source can start within 15 s of the boundary: no sound. The visual alert still appears.
- Audible playback fails halfway: playback ends. Nothing replaces it.
- A missed prayer time is never replayed, even after a restart or reconnect.
- At Fajr only the Fajr recording is considered. If its copy is missing and it cannot stream, the chime plays; the Adhan of the other prayers is not used instead.

### Downloads

| Situation | Result |
| --- | --- |
| Card inserted, downloads on, Wi-Fi connected, clock valid | Downloads the Adhan, then a different Fajr Adhan; one progress bar on the settings page |
| Fajr uses **Same as other prayers**, or both selections are the same recording | One copy serves both |
| One of the two recordings fails | The other is still stored; the failed one is retried |
| No card | Nothing to download; streams at prayer time if allowed |
| Card removed during a download | Stops at once; the staging file stays on that card and resumes when it returns |
| Different card inserted | Checked and downloaded for that card |
| Wi-Fi lost during a download | Ends within 20 s; resumes from the staged bytes when Wi-Fi returns |
| Server error or stalled transfer | Retried after 1, 5, 15 minutes, then hourly |
| Not enough free space | Status says so; retried on the same schedule and on a new card |
| Digest mismatch | Kept as `.bad`; the next attempt starts over |
| New selection saved during a download | The old transfer stops and its staging file stays; the new one starts |
| Prayer time during a download | The download pauses, the Adhan plays, the download resumes |
| Power loss | Wi-Fi needs its credentials again; a verified copy still plays offline; staging resumes later |

### Previews in the picker

| Situation | Result |
| --- | --- |
| Tapped row is the saved choice and verified on the card | Plays the card copy |
| Wi-Fi connected | Streams the tapped recording once |
| No Wi-Fi and no verified copy | The bar asks to connect to Wi-Fi; nothing plays |
| **Chime only** tapped | The chime plays once |
| **Same as other prayers** tapped in the Fajr picker | The Adhan of the other prayers plays once (in the draft, before Save) |
| Another row tapped | The previous preview stops; the new one plays |
| **Stop playback**, **Back**, or leaving the picker (including the idle return to the home screen) | The preview stops |
| A prayer time begins | The Adhan for that prayer replaces the preview |
| A prayer alert is playing | Taps change the choice but do not interrupt the alert |
| A download is running | It pauses for the preview and resumes afterwards |
| Stream fails | The bar shows that the recording could not be played |

## Network rules

Downloads and streams use the same request rules:

- The request goes to `https://github.com/devsolux/nuros/releases/download/<tag>/<file>`, which is built from the catalog.
- At most three redirects are followed, each manually. A redirect must carry exactly one `Location` header naming `https://github.com/`, `https://release-assets.githubusercontent.com/` or `https://objects.githubusercontent.com/`. The host cannot be followed by a port or user information. Control characters, spaces and URLs of 2,048 bytes or more are refused.
- Every hop verifies the certificate chain and hostname against the ESP-IDF certificate bundle.
- The response must be 200 with the exact file length, or 206 for a resumed download. A 206 must start at the requested byte and carry the remaining length.
- Each read times out after 2.5 s. A quiet connection is waited for until it has delivered nothing for 20 s, Wi-Fi drops, or the overall limit is reached. The limit is 60 s plus the file size at 8 KiB/s for a download or 4,000 B/s for a stream.

A transfer starts on each trigger: a new card, a new selection, a change of download permission, a reconnect or **Download recording**. A failed one is retried on the schedule above. Prayer playback, previews and settings changes pre-empt a download, which resumes once the media task is free. A reconnect cannot replay missed alerts.

## Your own recording

A file you add takes precedence over the catalog. Use a recording you have permission to reproduce, and place it at the root of a FAT-formatted microSD. `adhan.*` plays at every prayer; `adhan-fajr.*`, in the same formats, plays at Fajr before it.

- **`adhan.mp3`**, **`adhan-fajr.mp3`**: MPEG audio Layer III, mono or stereo, 8 to 48 kHz, starting with an ID3v2 tag or a frame header.
- **`adhan.wav`**, **`adhan-fajr.wav`**: canonical RIFF/WAVE PCM, signed little-endian 16-bit mono at 16,000 Hz, a 16-byte fmt chunk and a single data chunk starting at byte 44. Additional metadata chunks require conversion.

Both formats are limited to 16 MiB. For example, on a desktop with FFmpeg:

```sh
ffmpeg -n -i input-audio -map_metadata -1 -ac 1 -c:a libmp3lame -b:a 96k adhan.mp3
ffmpeg -n -i input-audio -map_metadata -1 -fflags +bitexact -flags:a +bitexact -ac 1 -ar 16000 -c:a pcm_s16le adhan.wav
```

Mount occurs at startup and a removed card is unmounted automatically. On the reference board, which has no card-detect switch, the device checks the socket every 3 s while no card is mounted, so an inserted card is mounted within a few seconds. **Settings → Device → Rescan card** checks at once, and an alert also checks the socket. The settings menu shows the card status and size under **Device**. [Storage](STORAGE.md) The device reports free and total capacity in MiB. An 8 GB card is a practical starting point. Smaller and larger FAT cards are eligible according to available bytes. The firmware offers to format a card only when it cannot read it (exFAT, NTFS, unformatted or damaged), and only after you confirm on the device. [Format recovery](STORAGE.md#format-recovery)

## Decoding and output

Espressif's `esp_audio_codec` simple decoder decodes MP3 on the media task. It needs about 28 KB of heap for its state, plus a 2 KiB input buffer and a PCM buffer of one frame that grows to at most 16 KiB. The I²S channel and its 23,040 B DMA ring are allocated once, when the media task starts, so a download or a TLS connection cannot take that internal memory first. If the startup allocation failed, each playback tries again and logs the free internal heap and the largest DMA block when it fails.

The amplifier always receives the same format: standard (Philips) I²S at 48 kHz with 32-bit slots, so the bit clock runs at 64 times the frame rate. Each sample is placed at the top (MSB) of its slot and written to both slots. 48 kHz is the reference rate of the NS4168 datasheet, and 64 bit clocks per frame suit any standard I²S receiver, whatever word length it expects. Recordings at 22.05 or 44.1 kHz and the 16 kHz chime and WAV files are converted to 48 kHz by linear interpolation on the media task (`src/audio/resample.h`, host-tested). The clock starts with the first decoded frame and stops when playback ends. Earlier builds sent each source at its own rate in 16-bit slots; the chime at 16 kHz was heard on the reference unit, but no recording at 22.05 or 44.1 kHz was, although the log showed the signal at the pins. [NS4168 datasheet](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/tree/main/docs/datasheets) · [4848S040 test suite notes](https://github.com/jeromedontdev/esp32-s3-4848s040-test-suite)

The serial log names each playback's source (card copy, stream or chime), the decoded format, and the output's sample rate and volume. A playback that ends early logs the step that failed and the byte position: connection, HTTP status or length, read, decoding, format, start deadline or I²S output. Cancelled jobs are not reported, and URLs are never logged, because signed redirect URLs carry access tokens. The first playback after boot also reads back which signal drives GPIO 1, 2 and 40 and logs the I²S port, bit clock and DMA size; a later playback logs this again only when a pin is not driven by the I²S port. When the output stops, the log gives how long it ran and the largest sample sent to the amplifier, so a silent source can be told apart from a silent speaker. [No sound](HARDWARE.md#no-sound) Stereo is downmixed to mono, scaled by the volume and written to both slots. Decoder, buffer and stack budgets are listed in the architecture document. [Resource budgets](ARCHITECTURE.md#proposed-resource-budgets)

## Maintaining the catalog

The firmware reads its catalog from `docs/adhan/links.json`:

1. After adding or replacing release assets, run `python3 docs/adhan/fetch-links.py`.
2. Run `python3 tools/generate_adhan_catalog.py` to regenerate `src/audio/adhan_catalog.inc`.

The generator checks names, sizes, digests, URLs and region tags. Its `--check` mode fails in CI when the generated table is out of date.

Publish changed audio under a new file name. Released firmware keeps the old digest and would reject replaced content as a failed download. Removing a file from the catalog turns a saved selection of it into the chime. The default recordings (`NUROS_DEFAULT_ADHAN` and `NUROS_DEFAULT_FAJR_ADHAN` in the catalog header) must stay listed; the first must not be a Fajr Adhan and the second must be one. The host tests check this. A recording counts as a Fajr Adhan when `fajr` is a hyphen-separated word of its file name, so name Fajr recordings accordingly. New regions show their release title until they receive a translation.

NurOS bundles no recording. The catalog records each file's title, size and digest, but not its creator, permission or license. Whoever publishes a release is responsible for the right to distribute its recordings. [Notices](../NOTICE.md)
