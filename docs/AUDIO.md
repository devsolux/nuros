# Audio and storage

Visual notifications work on all profiles. Select the AUDIO profile only for a verified board and compatible speaker: sound is on by default, so an AUDIO build plays at the first prayer time once the clock is valid. Defaults are mute off, volume 50%, all five alerts enabled, downloads off and streaming off. Without a recording on the card or streaming consent, the chime plays. Settings for muted playback and per-prayer alerts are independent. [Hardware](HARDWARE.md)

## Choosing an Adhan

On the AUDIO profile, **Settings → Notifications and sound → Adhan** shows the selected recording with its region and download size. Tap it to open the picker. Choose a region; each entry shows how many recordings it holds. Then choose a recording. Each row shows the title and the size in MiB, rounded to one decimal. The Arabic interface shows the Arabic title when the release lists one. **Chime only** uses the built-in chime. The choice belongs to the page's draft, and **Save** applies it.

The picker lists 231 MP3 recordings in nine regions. Each region is a release of this repository, tagged `adhan-<region>`, and each recording is one release asset. The catalog is embedded at build time with the exact size and SHA-256 digest of every file. The device never queries the GitHub API and never downloads a listing. [Collection](adhan/README.md) · [Catalog](../src/audio/adhan_catalog.h)

Below the selection, a status line says where the recording will play from: saved on the card, waiting for a download, streamed online, or neither (insert a card and allow downloads, or allow streaming). A progress bar follows a download. **Download recording** retries a failed download.

## Source selection

At a fresh enabled boundary, the media task tries these sources in order and plays the first that works:

1. Your own recording at the card root: `adhan.mp3`, then `adhan.wav`.
2. The selected recording, from a copy on the card whose digest was verified since the card was mounted.
3. The same recording streamed from its GitHub release, if online streaming is allowed and Wi-Fi is connected.
4. The synthesized chime.

There is no bundled Adhan asset. The visual alert is independent of playback success. Readable local files remain eligible on a full or write-protected card. Network and file I/O run on the media task under a storage lease; removing the card during playback or download stops that source without blocking. A later alert supersedes a pending one. Stop, rescan, a settings change or a discontinuous clock adjustment can cancel playback. Playback must start within 15 seconds of the boundary.

## Offline first: copy on the card

Whenever a card is mounted and a recording is selected, the media task checks the card for it. This happens after boot, after a card is inserted or swapped, after a new selection and after a change of download permission. A copy found on the card is read in full and checked against the catalog size and SHA-256 once per mount. Only a verified copy plays.

When no copy exists, **Allow downloads** is on, Wi-Fi is connected and the clock is valid, the media task downloads the recording. The valid clock is needed for certificate checks.

- The copy is stored as `/nuros/<sha256>.mp3`. Identical audio listed under several titles is stored once.
- Before staging, the card needs the remaining bytes of the file plus a 1 MiB reserve. [Storage](STORAGE.md)
- Data is staged in `/nuros/<sha256>.part`. An interrupted download resumes with an HTTP range request. If the server sends the whole file instead, the staged prefix must match it byte for byte.
- After flush, sync and a size and SHA-256 check, a same-directory rename creates the final file.
- A complete staging file with the wrong digest is renamed `/nuros/<sha256>.bad` and kept for inspection. The next attempt starts over. While an older `.bad` file exists, the staging file stays where it is and that recording is not downloaded again until one of the two files is removed.
- A final file with the wrong digest is left untouched and never played.

FAT power-loss behavior and cards with hardware write protection still need qualification on hardware.

## Realtime: streaming from GitHub

Without a verified copy, the recording is streamed at prayer time from its release when **Allow online streaming** is on and Wi-Fi is connected. This covers a device with no card, with downloads off or with a download in progress. TLS authenticates the stream, and the response must have the exact catalog length. Its digest cannot be checked before playback begins. Streamed audio is not stored on the card or in internal flash. If the stream fails, the chime plays.

## Network rules

Downloads and streams use the same request rules:

- The request goes to `https://github.com/devsolux/nuros/releases/download/<tag>/<file>`, which is built from the catalog.
- At most three redirects are followed, each manually. A redirect must carry exactly one `Location` header naming `https://github.com/`, `https://release-assets.githubusercontent.com/` or `https://objects.githubusercontent.com/`. The host cannot be followed by a port or user information. Control characters, spaces and URLs of 2,048 bytes or more are refused.
- Every hop verifies the certificate chain and hostname against the ESP-IDF certificate bundle.
- The response must be 200 with the exact file length, or 206 for a resumed download. A 206 must start at the requested byte and carry the remaining length.
- Each read times out after 2.5 s, and a quiet connection is retried until the overall limit. The limit is 60 s plus the file size at 8 KiB/s for a download or 4,000 B/s for a stream.

A transfer is attempted once per trigger: a new card, a new selection, a change of download permission, a reconnect or **Download recording**. Prayer playback and settings changes pre-empt a download. It resumes after the media task is free. A reconnect cannot replay missed alerts.

## Your own recording

A file you add takes precedence over the catalog. Use a recording you have permission to reproduce, and place it at the root of a FAT-formatted microSD.

- **`adhan.mp3`**: MPEG audio Layer III, mono or stereo, 8 to 48 kHz, starting with an ID3v2 tag or a frame header.
- **`adhan.wav`**: canonical RIFF/WAVE PCM, signed little-endian 16-bit mono at 16,000 Hz, a 16-byte fmt chunk and a single data chunk starting at byte 44. Additional metadata chunks require conversion.

Both formats are limited to 16 MiB. For example, on a desktop with FFmpeg:

```sh
ffmpeg -n -i input-audio -map_metadata -1 -ac 1 -c:a libmp3lame -b:a 96k adhan.mp3
ffmpeg -n -i input-audio -map_metadata -1 -fflags +bitexact -flags:a +bitexact -ac 1 -ar 16000 -c:a pcm_s16le adhan.wav
```

Mount occurs at startup and a removed card is unmounted automatically. On the reference board, which has no card-detect switch, use **Settings → Sound and storage → Rescan card** after inserting a card; an alert also checks the socket. [Storage](STORAGE.md) The device reports free and total capacity in MiB. An 8 GB card is a practical starting point. Smaller and larger FAT cards are eligible according to available bytes. The firmware offers to format a card only when it cannot read it (exFAT, NTFS, unformatted or damaged), and only after you confirm on the device. [Format recovery](STORAGE.md#format-recovery)

## Decoding and output

Espressif's `esp_audio_codec` simple decoder decodes MP3 on the media task. It needs about 28 KB of heap for its state, plus a 2 KiB input buffer and a PCM buffer of one frame that grows to at most 16 KiB. I²S starts at the stream's sample rate on the first decoded frame. Stereo is downmixed to mono, scaled by the volume and written to both slots. Decoder, buffer and stack budgets are listed in the architecture document. [Resource budgets](ARCHITECTURE.md#proposed-resource-budgets)

## Maintaining the catalog

The firmware reads its catalog from `docs/adhan/links.json`:

1. After adding or replacing release assets, run `python3 docs/adhan/fetch-links.py`.
2. Run `python3 tools/generate_adhan_catalog.py` to regenerate `src/audio/adhan_catalog.inc`.

The generator checks names, sizes, digests, URLs and region tags. Its `--check` mode fails in CI when the generated table is out of date.

Publish changed audio under a new file name. Released firmware keeps the old digest and would reject replaced content as a failed download. Removing a file from the catalog turns a saved selection of it into the chime. New regions show their release title until they receive a translation.

NurOS bundles no recording. The catalog records each file's title, size and digest, but not its creator, permission or license. Whoever publishes a release is responsible for the right to distribute its recordings. [Notices](../NOTICE.md)
