#pragma once

// On the AUDIO profile, the single playback and provisioning owner. All file,
// network and I2S work runs on the media task under a storage lease; these
// entry points only post bounded jobs and never block the caller. The card
// itself is mounted and reported by the storage manager (storage/sd_card.h).
//
// Sources at a prayer boundary, first match wins: the user's adhan.mp3 or
// adhan.wav at the card root (at Fajr, adhan-fajr.mp3 or adhan-fajr.wav
// before them), the selected catalog recording stored on the card (the Fajr
// selection at Fajr), the same recording streamed from its GitHub release, the
// chime. Once a source is audible, a failure ends playback instead of starting
// the next. Scenario table: docs/AUDIO.md

#include <cstdint>
#include "preferences.h"

namespace nuros {

enum class MediaState : uint8_t { Idle, NoCard, Ready, Playing, Downloading, Failed, NoSource };

struct MediaInfo {
    MediaState state;
    uint64_t total, free;  // Card capacity in bytes; zero when unknown
    uint8_t percent;       // Download progress while Downloading
    bool stored;           // The selected recording is on the mounted card
    bool fajr_stored;      // The recording for Fajr is on the mounted card
    bool previewing;       // The current job is a one-time preview
    bool preview_failed;   // The latest finished preview could not play
    uint8_t previews;      // Finished previews (wraps); a change reports a result
    bool card_full;        // A download of the latest sync did not fit on the mounted card
};

void media_start();
// Copies consent, volume and the selected recordings; cancels current work.
void media_configure(const Preferences &p);
// Prayer alert; `fajr` selects the Fajr recording and user file.
void media_alert(bool fajr);
// Looks for the selected recordings (the Adhan, then a different Fajr Adhan)
// on the mounted card, verifies each once per mount and, with `fetch`
// (download consent, connectivity and a valid clock), downloads the missing
// ones. Runs after any playback in progress.
void media_sync(bool fetch);
void media_stop();
// Plays a recording once from the picker: `file` is an asset name, or empty for
// the chime. Uses the verified card copy or, when connected, a stream; it is an
// explicit request, so mute and the streaming switch do not apply. Ignored while
// a prayer alert is queued or playing; replaces an earlier preview.
void media_preview(const char *file, uint8_t volume);
// Stops a preview that is still the latest request; never a prayer alert.
void media_stop_preview();
// Playback activity, or the storage manager's card state while idle.
MediaInfo media_info();
// Minimum free stack of the media worker in bytes, or 0 without a worker.
unsigned media_stack_headroom();

}  // namespace nuros
