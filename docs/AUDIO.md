# Audio and storage

Visual notifications work on all profiles. Select a verified AUDIO board and compatible speaker before enabling sound. Defaults are mute on, volume 50%, all five visual alerts enabled, downloads off and streaming off. Settings for muted playback and per-prayer alerts are independent. [Hardware](HARDWARE.md)

## Preparing a recording

Use a recording you have permission to reproduce. The implemented decoder accepts canonical RIFF/WAVE PCM, signed little-endian 16-bit mono at 16,000 Hz, a 16-byte fmt chunk and a single data chunk starting at byte 44. Maximum file size is 16 MiB, roughly 8 minutes 44 seconds. Additional metadata chunks, compressed codecs and playlists require conversion. For example, on a desktop with FFmpeg, create a new output file with:

```sh
ffmpeg -n -i input-audio -map_metadata -1 -fflags +bitexact -flags:a +bitexact -ac 1 -ar 16000 -c:a pcm_s16le adhan.wav
```

Place the file at the root of a FAT-formatted microSD as `adhan.wav`. Mount occurs at startup and a removed card is unmounted automatically. On the reference board, which has no card-detect switch, use **Settings → Sound and storage → Rescan card** after inserting a card; an alert also checks the socket. [Storage](STORAGE.md) The device reports free and total capacity in MiB. An 8 GB card is a practical starting point. Smaller and larger FAT cards are eligible according to available bytes. The firmware offers to format a card only when it cannot read it (exFAT, NTFS, unformatted or damaged), and only after you confirm on the device. [Format recovery](STORAGE.md#format-recovery)

## Source selection

At a fresh enabled boundary, the worker tries the user recording, then the validated managed recording on SD, then a configured HTTPS stream if connected and permitted, then a synthesized local chime. There is no bundled Adhan asset. The visual alert is independent of playback success. Readable local files remain eligible on a full or write-protected card. Network and file I/O run on the media task under a storage lease; removing the card during playback or download stops that source without blocking. A later alert supersedes a pending one. Stop, rescan, a settings change or a discontinuous clock adjustment can cancel playback. The media start deadline is 15 seconds. The driver receives mono samples duplicated into both stereo slots.

## Provisioning a managed recording

A distributor can bind one recording in the **NurOS licensed recording** menu of the AUDIO environment. Supply a direct HTTPS URL, exact file byte count and the lowercase SHA-256 digest of the final WAV obtained from a trusted source. Record its creator, permission, license and any changes before distribution. The endpoint must return 200 and a matching Content-Length. Redirects and unknown-length responses are rejected. The SDK validates the certificate chain and hostname. Downloads and streaming each need separate user consent. Digest verification protects staged and managed SD files. Live audio is authenticated by TLS and begins before a complete content hash could be available.

No hosted full Adhan in the implemented format has been selected for this distribution. One author-declared CC0 item is a 42-second Ogg announcement. That listing does not establish a complete, format-compatible production recording. The URL, size and digest ship empty. [Recording metadata and license](https://commons.wikimedia.org/wiki/File:Adhan.ogg)

Once connectivity, valid time and download consent coincide, firmware requests provisioning. **Download recording** requests another attempt after a failure. A rescan also checks eligibility. The worker first checks the existing final file. It requires the remaining asset bytes plus 1 MiB free before staging. NurOS reserves `/nuros/<digest>.part` and `/nuros/<digest>.wav` on the card. An interrupted prefix is compared byte-for-byte before appending. The final file becomes eligible after flush, sync, digest verification, close and same-directory rename. A damaged prefix or conflicting final file is preserved for owner inspection. FAT power-loss behavior and cards with hardware write protection still need qualification on hardware.

A transfer makes one connection attempt with bounded reads, a 2.5 s I/O timeout and an overall time limit. A new consent/connectivity transition, rescan or explicit request can retry. Prayer playback can preempt provisioning. A reconnect cannot replay missed alerts. The device never caches network audio in internal flash.
