# Architecture

NurOS is a single ESP-IDF application running on the SDK's FreeRTOS kernel. The prayer schedule is its first registered UI module. Each responsibility has exactly one owner.

| Owner | Source | Inputs | Responsibility |
| --- | --- | --- | --- |
| Board display | `src/board` | Compile-time pins, Espressif drivers | Initialize backlight PWM, ST7701S RGB panel, GT911 touch and LVGL; copy RGB565 regions into the framebuffer. Owns the shared SPI bus mutex and hands SCK/MOSI to the SPI host after the panel commands. |
| Main/UI task | `src/main.cpp`, `src/ui` | Latest snapshot, LVGL events | Sole LVGL caller. Theme, shell, home widget, settings drafts, setup wizard, keyboard, toasts, alert overlay, brightness and idle dimming. [UI](WIDGET_DEVELOPMENT.md) |
| Controller task | `src/app/controller.cpp` | One-slot command queue, system clock, NVS | Validate and persist settings, own clock validity, compute the schedule, dispatch alerts, publish snapshots. |
| Prayer engine | `src/prayer` | Coordinates, method, date, UTC offset | Deterministic astronomical calculation. No SDK dependencies. |
| Clock and schedule | `src/app/clock.*`, `src/app/schedule.*` | POSIX TZ rule, UTC instants | Zone catalog, manual-time conversion, three-day UTC agenda, windows, alert eligibility. No SDK dependencies. |
| Preferences | `src/storage` | Validated values | NVS schema, validation, factory reset and alert ledger. Called only by the controller. |
| Station | `src/network` | Session credentials, ESP-IDF events | Station mode, bounded reconnects, SNTP. Callbacks publish atomic flags only. |
| Storage manager | `src/storage/sd_card.*`, `src/storage/sd_policy.*` | Card-detect interrupt, rescan and probe requests | Sole owner of the microSD volume lifecycle on all profiles: debounce, mount, unmount, interface reset, leases, capacity and `NUROS_STORAGE_EVENT`. Never writes files; formats an unreadable card only on a confirmed user request. [Storage](STORAGE.md) |
| Media task (AUDIO) | `src/audio` | One-slot job queue, embedded recording catalog | SD files under storage leases, HTTPS client, MP3 decoder and I²S output; prayer playback, one-time previews, verified card copies of the selected Adhan and Fajr Adhan with timed retries, streaming and cancellation. [Audio](AUDIO.md) |

## Data flow and concurrency

- The UI sends a value copy of its draft through a one-element queue without waiting. It disables the page until the snapshot's `completed` counter changes. Preview and stop-preview requests are fire-and-forget: they leave the page enabled, and a request the full queue refused is sent again on the next refresh. No LVGL pointer crosses tasks.
- The controller wakes at least every 250 ms, polls the station, updates the schedule and overwrites a one-element snapshot queue. The UI peeks at that snapshot from a 250 ms LVGL timer.
- Media requests are posted to a one-element overwrite queue with a generation token. A newer request cancels older work at the next bounded I/O step. A card sync never displaces queued work. When playback, a preview or a stop pre-empts a sync, the media task queues it again once it is idle. A preview is refused while a prayer alert is queued or playing, and a prayer alert replaces a preview. A failed download is retried from the media task's own queue timeout (1, 5, 15, then 60 minutes); a transfer that delivers nothing for 20 s or loses the station ends early.
- ESP-IDF event and SNTP callbacks only set atomic flags. No callback blocks on storage, network or audio.
- The controller and UI tasks are subscribed to the task watchdog (10 s, panic and restart on expiry). The media and storage tasks perform bounded I/O and are not subscribed.
- Without a working display, the controller still runs; SD access stays disabled because the panel command bus shares the SD lines and never hands them over.
- Every SD file access holds a storage lease. On removal the manager closes a gate in the FatFs disk driver, so I/O fails fast with `EIO`, then unmounts once leases drain. Storage transitions are posted on the default event loop; the UI reads them through the snapshot. [Storage](STORAGE.md)

## Clock authority

Internal time is UTC (`time_t`). The configured POSIX TZ rule converts instants into the local date and display labels; monotonic `esp_timer` time drives retries, deadlines, dimming and jump detection.

| Time source | When it applies |
| --- | --- |
| None | Cold start (power-on, brown-out). The board has no battery-backed calendar RTC. The UI requests manual entry or Wi-Fi synchronization; no schedule or alert is produced. |
| Manual | User saved a valid local date and time. |
| Network | SNTP completed a synchronization. |
| Retained | A software, panic or watchdog reset occurred in the same power session after a reliable source had set the clock. A marker in RTC no-init memory records this. |

A stored timestamp is never used to restore time. Changes of the timezone rule, preferences, the local date or clock validity trigger a new schedule. Each date is calculated in the fixed UTC offset that applies at its local noon; the resulting instants are exact UTC values, so a DST transition affects only display conversion. [Calculation and timezones](PRAYER_CALCULATION.md)

## Alerts

Only Fajr, Dhuhr, Asr, Maghrib and Isha generate alerts. A boundary is eligible during its first 60 seconds; afterwards it is stale and never replayed. Before dispatch, the controller commits a monotonic `(date, prayer)` key to NVS. A key at or below the stored high-water mark is not delivered again, which prevents repeats after a restart or a backward clock change. If the ledger cannot be read or written, scheduled delivery stops and the UI shows a storage error. A discontinuous wall-clock change of more than 2 s cancels playback and the visual notice.

Known trade-offs: a power cut between the ledger commit and playback loses that alert; a clock mistakenly set into the future suppresses earlier alerts until the clock passes that point again or the user performs a factory reset.

## Partition layout

| Name | Type | Offset | Size | Purpose |
| --- | --- | --- | --- | --- |
| nvs | data/nvs | 0x9000 | 24 KiB | Preferences, alert ledger, PHY calibration |
| phy_init | data/phy | 0xF000 | 4 KiB | PHY init data |
| factory | app/factory | 0x10000 | 16,256 KiB | Firmware image |
| coredump | data/coredump | 0xFF0000 | 64 KiB | Crash core dump (ELF) |

The layout assumes 16 MiB flash. There is no OTA slot or internal media filesystem; firmware is installed over the USB serial bridge. Adding over-the-air updates later requires a new partition table, which must be written over serial once. [Partition table](../partitions.csv)

## Proposed resource budgets

These are design targets derived from the configuration and SDK documentation. Apart from the image sizes reported by the firmware build, they have not been measured on hardware.

| Resource | Allocation or target |
| --- | --- |
| Flash | Application image target below 6 MiB. Built images are 2.24 MB (UNKNOWN, RELAY) and 2.53 MB (AUDIO). They include the 20 px, 28 px and 96 px generated fonts, LVGL Montserrat 20/28 and the recording catalog (about 32 KB of tables and strings). The AUDIO image also includes the MP3 decoder. |
| PSRAM | 460,800 B RGB framebuffer and 30,720 B LVGL draw buffer (32 lines). |
| Internal DMA RAM | Two 4,800-pixel bounce buffers (19,200 B) plus LCD descriptors; SDSPI and I²S DMA buffers (I²S: 6 × 480 stereo 16-bit frames, 11,520 B, about 65 ms at 44.1 kHz to absorb network jitter). Internal DMA memory cannot be substituted by PSRAM. |
| Task stacks | Main/UI 12 KiB, controller 8 KiB, media 20 KiB (AUDIO only; Espressif's guidance for a decoding task, shared with TLS), storage manager 5 KiB (priority 2, core 1), default event loop 2.3 KiB (created by the storage manager or Wi-Fi). Keep at least 1 KiB headroom per task. |
| Heap | Keep at least 48 KiB free internal heap during Wi-Fi plus HTTPS media. Allow about 96 KiB transient heap for one TLS connection. The HTTP client uses 1 KiB receive and 2 KiB transmit buffers; signed asset redirect URLs are about 900 bytes. During MP3 playback the decoder holds about 28 KB of state plus a 2 KiB input buffer and a 4.5–16 KiB PCM buffer. Internal allocations below 4 KiB stay internal; 48 KiB internal is reserved from PSRAM malloc. |
| UI | Target below 256 KiB transient LVGL objects. Screens are rebuilt on navigation; the previous tree is deleted asynchronously. The 250 ms refresh changes labels and styles only when values change. |
| CPU and timing | Touch feedback below 100 ms; alert dispatch within 1 s of the boundary; LVGL loop yields every 2–25 ms. |

Diagnostics: the boot log reports free internal RAM and PSRAM. The controller logs free and minimum internal heap, largest internal DMA block, PSRAM usage and stack headroom for the controller, UI, media and storage tasks at boot and every hour. Core dumps are written to the coredump partition on panic. [RGB LCD driver](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-reference/peripherals/lcd/rgb_lcd.html) · [Task watchdog](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-reference/system/wdts.html)
