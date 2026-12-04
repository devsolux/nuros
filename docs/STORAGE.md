# microSD storage manager

The microSD card is an optional, hot-swappable secondary volume for media, logs and backups. Preferences, the alert ledger, the clock and the prayer schedule live in NVS and internal logic; inserting, removing or corrupting a card never affects them. One storage manager owns the card's lifecycle. Other tasks access files only through leases. [Source](../src/storage/sd_card.h) · [Decision rules](../src/storage/sd_policy.h) · [Architecture](ARCHITECTURE.md)

## States

| State | Meaning | Leaves on |
| --- | --- | --- |
| `NoCard` | Nothing mounted | Insertion edge, rescan, boot with a card present, a card answering the insertion check |
| `Debouncing` | Waiting for the card-detect contacts to settle. A mounted volume keeps serving. | Sample after the debounce interval |
| `Mounting` | SPI-mode initialization and FAT mount in progress | Mount result |
| `Ready` | Volume mounted at `/sd` and accepting leases | Removal, swap, failed status probe |
| `Error` | Card present but unusable (see fault) | Removal, explicit rescan, confirmed format, a different card found by the insertion check |
| `Formatting` | User-confirmed format in progress | Format result, then a new mount attempt |

Faults: `NoFilesystem` (unformatted, exFAT or NTFS), `Corrupt`, `CardInit`, `Io` (stopped responding while mounted), `Bus` (shared bus unavailable), `NoMemory` and `FormatFailed`. The firmware formats a card only through the confirmed flow described under format recovery. A failed mount is not retried automatically. Only an explicit rescan, a physical removal followed by reinsertion, or a different card found by the insertion check starts another attempt, so a defective card cannot cause a retry loop.

Transitions between stable states are posted on the default ESP-IDF event loop as `NUROS_STORAGE_EVENT` with `SD_STATE_READY`, `SD_STATE_REMOVED` or `SD_STATE_ERROR` and a `StorageInfo` payload. The UI does not subscribe to these events, because only the main task may call LVGL. It reads the card state from the controller snapshot every 250 ms.

## Card detection

| Board | Insertion | Removal |
| --- | --- | --- |
| With a card-detect switch (`NUROS_SD_CD_GPIO` ≥ 0) | Any-edge interrupt | Any-edge interrupt |
| Reference Guition 4848S040 (no switch) | Boot, an insertion check every `NUROS_SD_INSERT_POLL_MS` (3 s) while nothing is mounted, **Settings → Device → Rescan card**, or an alert on the AUDIO profile | CMD13 status probe every `NUROS_SD_PROBE_INTERVAL_MS` (2 s) while mounted, and immediately after a failed file operation |

The reference socket has no card-detect line and every module GPIO already has an owner. A board revision that wires the switch must list the line as spare in the pin map. Then select it under **menuconfig → NurOS microSD**, together with its polarity. The polarity also selects the internal pull-up or pull-down resistor. An optional supply switch (`NUROS_SD_POWER_GPIO`) lets the manager power-cycle the card after a removal or failure. Without it, the interface reset removes the SDSPI device, parks CS high, and the next mount restarts from CMD0. Before it removes the device, the reset releases the CS output reservation that the SDSPI driver takes, so repeated initializations do not log GPIO conflicts. [Pin map](../src/board/pins.h) · [Hardware](HARDWARE.md)

Without a card-detect line, the insertion check initializes the card while the stable state is `NoCard` or `Error`; `NUROS_SD_INSERT_POLL_MS` set to 0 turns it off. The check does not publish `Mounting` and does not change the card token. An empty socket does not answer, the state stays unchanged and nothing is logged; another initialization error is logged only when it differs from the previous one. A busy bus or low memory is inconclusive, and the next check tries again.

| Stable state | Card answers | Result |
| --- | --- | --- |
| `NoCard` | No | Stays `NoCard`. |
| `NoCard` | Yes | Mounted like an inserted card: `Ready`, or `Error` with the format offer for an unreadable volume. |
| `Error` | No | Removal: `NoCard`. |
| `Error` | Yes, the card whose volume failed (same CID) | Stays `Error`; the format offer is not repeated. |
| `Error` | Yes, a different card | The new card is evaluated. |
| `Error` | Yes, but no CID was recorded (bus or memory fault) | Stays `Error` until a rescan. |

With card detect, the interrupt handler only disables its own interrupt and sends a task notification. The task waits `NUROS_SD_DEBOUNCE_MS` (75 ms, range 50–100), re-enables the interrupt and samples the pin. The interrupt is re-armed before the sample, so an edge after that point queues another pass and the manager always settles on the final level. The handler is placed in IRAM (`CONFIG_GPIO_CTRL_FUNC_IN_IRAM`). The boot evaluation arms the interrupt and samples the pin before the first wait, so a card present at power-on is mounted.

| Rapid sequence | Result |
| --- | --- |
| Insert and pull within the debounce interval | Final sample is absent; nothing is mounted. |
| Pull and reinsert while mounted | Final sample is present. CMD13 fails because the new card is not initialized for SPI mode, so the manager reports removal and mounts the new card once. |
| Contact bounce on a seated card | CMD13 succeeds; the volume stays mounted. |
| Reinsert into a socket in `Error` within the debounce interval | Stays `Error`; use Rescan. |

## Format recovery

FatFs in this ESP-IDF build creates FAT12, FAT16 and FAT32 volumes (`FF_USE_MKFS 1`). It cannot read or create exFAT (`FF_FS_EXFAT 0`), and it has no in-place conversion. Making an exFAT, NTFS, unformatted or damaged card usable therefore means formatting it, which erases every file. FreeRTOS provides no file system of its own; formatting runs on the storage manager task like any other card operation.

| Step | Behavior |
| --- | --- |
| Offer | When the card initialized but its volume cannot be mounted (`NoFilesystem`, `Corrupt` or `FormatFailed`), a dialog offers **Format card** or **Not now**. **Not now** applies to that evaluation; reinsertion or rescan offers it again. The dialog is not shown during first-run setup, and the prayer alert stays on top. **Settings → Device** offers the same action. |
| Confirm | The confirmation page shows the card size and the fault, and warns that all files will be erased. It sends `Request::FormatCard` with the `card_token` of the evaluation it displays. |
| Guard | `storage_format()` rejects the request unless the stable state is still formattable and the token is unchanged. The manager re-initializes the card and compares its CID (manufacturer, product, serial) with the card whose mount failed. A different card is never formatted; it is evaluated normally instead. |
| Format | `f_mkfs` with FAT32 for cards of 2 GiB and more and FAT16 below, two FATs, an MBR partition and the data area aligned to the card's allocation unit (typically 4 MiB). It uses an 8 KiB internal DMA work buffer, or 4 KiB if memory is low. While formatting, every sector transfer re-checks the card-detect switch, so a removal aborts at the next sector. |
| Result | The manager mounts the card again (`SD_STATE_READY` on success) and increments `StorageInfo::formats`. The page shows a progress spinner, blocks back navigation and automatic return to the home screen, then reports **Card formatted** or **Formatting failed**. |

If power fails during formatting, the card is left without a readable volume, and the next insertion offers to format it again.

## Bus arbitration

SCK 48 and MOSI 47 first carry the ST7701S panel commands. The panel driver deletes its command interface during the display start; only then does the board hand the lines to the SPI2 host. All users take one board-level mutex: the panel during its command batch, the manager during card initialization, interface reset and probes, and each sector transfer. A device-specific mutex does not protect the shared lines. Every wait is bounded: 1 s per sector transfer, 2 s for initialization and 100 ms for a probe. A probe that cannot obtain the bus is inconclusive and leaves the volume mounted. If the display fails, the handoff never happens and SD access stays disabled. [Bus API](../src/board/spi_bus.h)

A future peripheral on these lines (external flash, sensor) attaches to `NUROS_SPI_HOST` after `board_spi_bus_attach()` succeeds and wraps each transaction sequence in `board_spi_bus_take()` / `board_spi_bus_give()`.

## Removal while files are open

FatFs reaches the card through a gated disk driver instead of the SDK's default SD driver.

1. On removal, swap or a failed probe, the manager closes the gate and stops accepting leases. An in-flight sector transfer completes or fails; every later FatFs call returns `FR_NOT_READY` (errno `EIO`) without touching the bus.
2. It waits up to 2 s for lease holders to close their files and release their leases.
3. It unmounts FatFs and unregisters `/sd` from the VFS, removes the SDSPI device, parks CS and switches the supply off if possible.

If a holder does not release in time, the interface is still reset, but VFS unregistration is deferred until the last lease is released. Unregistering earlier could free FatFs objects that a task is still using. No card is mounted until the deferred unmount completes.

## Task placement

The manager runs at priority 2 with a 5 KiB stack and is pinned to core 1. The media worker runs at 3 and the controller at 4, so audio and the clock preempt mounting. The UI task stays on core 0. Card initialization and the first free-space scan run on this task before `Ready` is published. The task performs bounded work and is not subscribed to the task watchdog.

The controller starts the manager after it has published the first snapshot, so first-run setup appears immediately and never waits for a card. The manager does not create, write or delete files; it mounts, probes, unmounts and, on a confirmed request, formats. Defaults and preferences are never written to the card. The format dialog is not shown during first-run setup.

## Integration

### Boot

```cpp
// app_main (src/main.cpp): before the display start
board_spi_bus_init();
board_display_start();            // hands SCK/MOSI to the SPI host on success
controller_start(display_ok);     // controller task:
//   publish first snapshot, then
//   storage_start(display_ok);   // returns immediately
//   media_start();
```

### Reading and writing from a task

```cpp
#include "storage/sd_card.h"

esp_err_t append_log(const char *line, size_t length)
{
    nuros::SdFile file;
    esp_err_t err = file.open("nuros/events.log", "a");   // relative to /sd
    if (err != ESP_OK) return err;                         // no card: skip, never block
    // Durability::Sync (default): fflush + fsync before returning.
    err = file.write(line, length);
    const esp_err_t closed = file.close();
    return err != ESP_OK ? err : closed;
}
```

For POSIX calls such as `stat`, `mkdir`, `rename` or `open`, hold a lease for the whole operation and build paths with `storage_path()`:

```cpp
nuros::StorageLease lease = nuros::StorageLease::acquire();
if (!lease) return;                        // not mounted
char path[nuros::kStoragePathMax];
if (!nuros::storage_path(path, sizeof(path), "backup/settings.bin")) return;
uint64_t total, free;
if (lease.capacity(total, free) != ESP_OK || free < needed + nuros::kStorageReserveBytes) return;
// ... open, write in chunks; check lease.valid() between chunks; fsync; close ...
```

Rules:

- Declare the lease before any `FILE *` or `Reader` that uses the volume, so files close before the lease is released.
- Check every return value. `ESP_ERR_INVALID_STATE` from `SdFile` means the card was removed; close the file and wait for `SD_STATE_READY`.
- After a critical write, call `fsync()` (`SdFile::write` with `Durability::Sync`, or `sync()`) before reporting success.
- Keep `kStorageReserveBytes` (1 MiB) free. Never delete user files. Only the storage manager formats, through `storage_format()`.
- Do not take a lease, wait, or perform file I/O in the UI task, an event handler, a timer callback or an ISR. `storage_rescan_wait()` blocks and is for worker tasks only.

### Subscribing to events

```cpp
void on_storage(void *, esp_event_base_t, int32_t id, void *data)
{
    const auto *info = static_cast<const nuros::StorageInfo *>(data);
    // Runs on the event task: copy and post to the owning task, do not block.
    logger_post_storage_state(id == nuros::SD_STATE_READY, info->generation);
}

esp_event_handler_register(NUROS_STORAGE_EVENT, ESP_EVENT_ANY_ID, on_storage, nullptr);
```

`storage_info()`, `storage_ready()` and `storage_capacity()` are non-blocking and safe from any task. The cached free space is refreshed after a mount, after `StorageLease::capacity()` and on `storage_refresh_capacity()`.

## Verification status

Host tests cover the decision rules (`sd_policy`), including format eligibility and the insertion check. The format dialog and pages were reviewed in the host UI preview (English dark and light, German, French, Arabic RTL). Formatting has not been run on a card. All three firmware environments build without warnings from project sources. The card-detect and supply-switch path was compile-checked once with a temporary configuration that listed GPIO 43 and 44 as spare. A pin owned by another function triggers the expected `#error`. On the reference unit, a FAT card inserted before power-on mounted at boot (7,525 MiB volume). The insertion check, removal during playback and download, debouncing, deferred unmount and supply switching have not been verified on hardware. The reference board can exercise only the path without card detect.
