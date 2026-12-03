#pragma once

// Optional location detection by IP geolocation. A one-shot worker task asks
// the configured HTTPS services once per request; only the controller task
// starts lookups and reads results. docs/SECURITY.md#location-detection

#include <cstdint>
#include "app/place.h"

namespace nuros {

enum class LocateState : uint8_t {
    Idle,
    Busy,
    Done,      // `place` and `zone` hold the result
    Failed,    // No service answered with a usable position
    Disabled,  // Not built in (CONFIG_NUROS_LOCATE)
};

struct LocateInfo {
    LocateState state = LocateState::Idle;
    uint8_t generation{};  // Increments when a lookup finishes
    Place place{};
    uint16_t zone{};       // Catalog index resolved for `place`
};

// Starts a lookup unless one is running. False when disabled or out of memory.
bool locate_start();
void locate_info(LocateInfo &info);

}  // namespace nuros
