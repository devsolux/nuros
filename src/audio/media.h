#pragma once

// On the AUDIO profile, the single playback and provisioning owner. All file,
// network and I2S work runs on the media task under a storage lease; these
// entry points only post bounded jobs and never block the caller. The card
// itself is mounted and reported by the storage manager (storage/sd_card.h).

#include <cstdint>
#include "preferences.h"

namespace nuros {

enum class MediaState : uint8_t { Idle, NoCard, Ready, Playing, Downloading, Failed, NoSource };

struct MediaInfo {
    MediaState state;
    uint64_t total, free;  // Card capacity in bytes; zero when unknown
};

void media_start();
void media_configure(const Preferences &p);
void media_alert();
// Returns false when the request could not be queued and should be retried.
bool media_download();
void media_stop();
// Playback activity, or the storage manager's card state while idle.
MediaInfo media_info();
// Minimum free stack of the media worker in bytes, or 0 without a worker.
unsigned media_stack_headroom();

}  // namespace nuros
