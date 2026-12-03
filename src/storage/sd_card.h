#pragma once

// Storage manager: the single owner of the optional, hot-swappable microSD
// volume. A dedicated low-priority task detects insertion and removal,
// initializes the card on the shared SPI bus, mounts the FAT volume at
// kStorageRoot and tears it down again. Core features (clock, prayer schedule,
// preferences in NVS) never depend on it.
//
// File access from other tasks follows one pattern: hold a StorageLease (or an
// SdFile, which holds one) for the whole time any descriptor on the volume is
// open, check the result of every call and close the file before releasing the
// lease. On removal the manager closes the I/O gate, so pending and later calls
// fail fast with EIO instead of blocking; it then waits for leases to drain,
// unmounts and resets the card interface. Never use /sd without a lease.
//
// Integration guide: docs/STORAGE.md

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include "esp_err.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "sd_policy.h"

// Posted on the default event loop with a StorageInfo payload. Handlers run
// on the event task: copy what they need, post to their owner and return.
ESP_EVENT_DECLARE_BASE(NUROS_STORAGE_EVENT);

namespace nuros {

enum StorageEventId : int32_t {
    SD_STATE_READY,    // A volume was mounted; the payload carries its capacity
    SD_STATE_REMOVED,  // The volume is gone (removal, swap or failed probe)
    SD_STATE_ERROR,    // Card present but unusable; see StorageInfo::fault
};

constexpr char kStorageRoot[] = "/sd";
// Free space every writer must leave on the card.
constexpr uint64_t kStorageReserveBytes = 1024 * 1024;
constexpr size_t kStoragePathMax = 128;

// Starts the storage manager task. Call once, after the first state snapshot
// has been published, so that setup screens never wait for the card. With
// display_ready false the panel still owns the shared lines and SD access
// stays disabled. Returns false only when the task cannot be created.
bool storage_start(bool display_ready);

// Non-blocking, callable from any task (not from ISRs).
StorageInfo storage_info();
bool storage_ready();
// Cached capacity of the mounted volume; false when no volume is ready.
bool storage_capacity(uint64_t &total, uint64_t &free);
// Asks the manager to re-evaluate the socket. With card detect this re-reads
// the switch; without it, this is how a newly inserted card is found.
void storage_rescan();
// storage_rescan() followed by a bounded wait for the manager to finish.
// Blocks the caller: worker tasks only, never the UI, controller or event loop.
bool storage_rescan_wait(TickType_t timeout);
// Recomputes the cached free space after large writes.
void storage_refresh_capacity();
// Erases the card in the socket and creates a FAT32 volume (FAT16 up to
// 2 GB). Only for an explicit, confirmed user request. `card_token` is the
// StorageInfo::card_token the user saw; the request is rejected when the card
// is not eligible (sd_can_format), was re-evaluated since, or when the card
// in the socket has a different CID than the one that failed to mount.
// Non-blocking; completion increments StorageInfo::formats, and the card is
// mounted again with the usual events.
bool storage_format(uint32_t card_token);
// Minimum free stack of the manager task in bytes, or 0 without a task.
unsigned storage_stack_headroom();
// Builds kStorageRoot + "/" + relative. Rejects absolute paths, empty
// segments, backslashes and ".." segments.
bool storage_path(char *out, size_t size, const char *relative);

// Reference on the currently mounted volume. While any lease is held, the
// manager does not unregister the volume, so open descriptors never dangle.
// Leases must be short-lived relative to user expectations: release them when
// an operation completes. The manager task itself never takes a lease.
class StorageLease {
public:
    StorageLease() = default;  // Empty; holds nothing
    // Waits up to `wait` for a ready volume. Check the result with operator bool.
    static StorageLease acquire(TickType_t wait = 0);
    ~StorageLease() { release(); }
    StorageLease(StorageLease &&other) noexcept;
    StorageLease &operator=(StorageLease &&other) noexcept;
    StorageLease(const StorageLease &) = delete;
    StorageLease &operator=(const StorageLease &) = delete;

    explicit operator bool() const { return held_; }
    // False once the volume was revoked (card removed or swapped). Long
    // operations check this between steps and abort early.
    bool valid() const;
    uint32_t generation() const { return generation_; }
    // Live capacity query; also refreshes the cached values.
    esp_err_t capacity(uint64_t &total, uint64_t &free) const;
    void release();

private:
    bool held_ = false;
    uint32_t generation_ = 0;
};

enum class Durability : uint8_t {
    Buffered,  // Data may stay in RAM until sync() or close()
    Sync,      // fflush() and fsync() before write() returns
};

// One open file on the volume plus the lease that keeps the volume alive.
// Errors: ESP_ERR_INVALID_STATE (no volume, or the card was removed; close
// and retry after SD_STATE_READY), ESP_ERR_INVALID_ARG, ESP_ERR_NOT_FOUND,
// ESP_ERR_NO_MEM (no descriptor slot), ESP_FAIL (I/O error; errno is set).
class SdFile {
public:
    SdFile() = default;
    ~SdFile() { close(); }
    SdFile(const SdFile &) = delete;
    SdFile &operator=(const SdFile &) = delete;

    esp_err_t open(const char *relative, const char *mode, TickType_t wait = 0);
    // `done` receives the byte count; a short read without error is EOF.
    esp_err_t read(void *data, size_t size, size_t &done);
    // Critical records use the default Durability::Sync so that a sudden
    // removal cannot leave them only in a RAM buffer.
    esp_err_t write(const void *data, size_t size, Durability durability = Durability::Sync);
    esp_err_t sync();
    esp_err_t seek(long offset, int whence);
    // Always releases the descriptor and the lease, also after a removal.
    esp_err_t close();
    bool is_open() const { return file_ != nullptr; }
    // For stdio calls not wrapped here; valid only while open.
    FILE *stream() const { return file_; }

private:
    esp_err_t usable() const;
    StorageLease lease_;
    FILE *file_ = nullptr;
};

}  // namespace nuros
