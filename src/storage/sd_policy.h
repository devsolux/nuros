#pragma once

// Decision rules of the microSD hot-swap manager. Plain C++ without SDK
// dependencies, covered by host tests. The storage manager task samples the
// hardware and executes the returned actions; it never decides on its own.
//
// Stable states are NoCard, Ready and Error. Debouncing, Mounting and
// Formatting are transient states that the task publishes while it works.

#include <cstdint>

namespace nuros {

enum class SdState : uint8_t { NoCard, Debouncing, Mounting, Ready, Error, Formatting };

// Why the volume is in the Error state.
enum class SdFault : uint8_t {
    None,
    NoFilesystem,  // No FAT volume: unformatted, exFAT or NTFS. Never formatted.
    Corrupt,       // FAT structures unreadable or inconsistent
    CardInit,      // Card did not complete SPI-mode initialization
    Io,            // Card stopped responding while mounted
    Bus,           // Shared bus unavailable or handoff missing
    NoMemory,
    FormatFailed,  // A user-requested format did not complete
};

enum class SdTrigger : uint8_t {
    Boot,    // Task start, before the first wait
    Edge,    // Debounced card-detect interrupt
    Rescan,  // Explicit user or service request
    Probe,   // Periodic check without card detect, or a failed I/O operation
    Poll,    // Periodic insertion check without card detect, while not mounted
};

enum class SdAction : uint8_t {
    None,     // Keep the stable state
    Mount,    // Initialize the card and mount the volume
    Unmount,  // Revoke, drain, unmount and reset the interface
    Probe,    // Send CMD13, then ask sd_after_probe()
    Remount,  // Unmount, then mount (card was swapped or lost its session)
    Clear,    // Error -> NoCard after a removal; nothing is mounted
    Check,    // Initialize the card without reporting, then ask sd_after_check()
};

enum class SdMountResult : uint8_t {
    Mounted,
    Absent,            // Card-detect reported removal during the attempt
    CardFailed,        // No valid response to the initialization sequence
    NoFilesystem,      // FR_NO_FILESYSTEM
    FilesystemFailed,  // Other mount failure on an initialized card
    Busy,              // Bus mutex timeout, missing handoff or pending unmount
    NoMemory,
};

enum class SdNotice : uint8_t { None, Ready, Removed, Error };

struct SdOutcome {
    SdState state;
    SdFault fault;
};

// Snapshot of the storage manager, copied into the controller snapshot.
struct StorageInfo {
    SdState state = SdState::NoCard;  // Includes the transient states
    SdFault fault = SdFault::None;
    bool ready = false;            // Mounted and accepting new leases
    bool card_detect = false;      // The board has a card-detect line
    bool format_ok = false;        // Result of the latest format request
    uint32_t generation = 0;       // Incremented on every successful mount
    uint32_t card_token = 0;       // Incremented on every card evaluation
    uint32_t formats = 0;          // Completed format requests
    uint64_t total = 0, free = 0;  // Volume bytes; zero while unknown or not ready
    uint64_t card_bytes = 0;       // Raw card capacity; zero without a card
};

// `stable` is NoCard, Ready or Error. `present` is the debounced card-detect
// level; callers without a card-detect line pass true.
SdAction sd_next_action(SdState stable, SdTrigger trigger, bool present, bool detect_line);

// Follow-up of an SdAction::Check. `init` is the result of the quiet card
// initialization. `identified` tells whether the card that failed to mount
// is known by its CID, and `same_card` whether the initialized card is that
// one. Returns None, Mount or Clear.
SdAction sd_after_check(SdState stable, SdMountResult init, bool identified, bool same_card);

// Follow-up of an SdAction::Probe. Returns None, Remount or Unmount.
SdAction sd_after_probe(SdTrigger trigger, bool responded);

// State after an unmount requested by sd_next_action() or sd_after_probe().
SdOutcome sd_after_unmount(SdTrigger trigger, bool present, bool detect_line);

// State after a mount attempt. Without a card-detect line an unresponsive
// socket cannot be told apart from an empty one and reads as NoCard.
SdOutcome sd_after_mount(SdMountResult result, bool detect_line);

// Event to broadcast for a transition between stable states.
SdNotice sd_notice(SdState from, SdState to);

// Formatting is offered only for a card that initialized correctly but holds
// no readable FAT volume. Hardware and bus faults cannot be fixed by it.
bool sd_can_format(SdState state, SdFault fault);

}  // namespace nuros
