#pragma once

// The controller task is the single owner of preferences, the clock authority,
// the prayer schedule and alert dispatch. The UI communicates with it through a
// one-slot command queue and reads the latest state snapshot.

#include <cstdint>
#include "audio/media.h"
#include "network/locate.h"
#include "network/station.h"
#include "preferences.h"
#include "prayer_time.h"
#include "storage/sd_policy.h"

namespace nuros {

// Preview, StopPreview, WifiScan and Locate are fire-and-forget: they leave
// `result` and `completed` untouched, so they never overwrite the outcome of a
// pending Save. Wi-Fi consent (Preferences::wifi) changes only through
// WifiEnable and WifiConnect; Save keeps the current value.
enum class Request : uint8_t {
    Save,
    Reset,
    Rescan,
    Download,
    Stop,
    TestSound,
    FormatCard,
    Preview,
    StopPreview,
    WifiEnable,   // `on`: radio and consent on or off; a saved network reconnects
    WifiScan,     // Also allowed before first-run setup completes with Wi-Fi off
    WifiConnect,  // Join `credentials`; turns Wi-Fi on
    WifiForget,   // Disconnect and erase the saved network
    Locate,       // IP geolocation; the result appears in Snapshot::locate
};

struct Command {
    Request request = Request::Save;
    Preferences prefs{};
    Credentials credentials{};  // WifiConnect only; zeroized after use
    PrayerDate manual_date{};
    int hour{}, minute{};
    bool manual{};
    bool on{};                  // WifiEnable
    uint32_t storage_token{};  // FormatCard: StorageInfo::card_token confirmed by the user
    char preview[kAdhanFileCapacity]{};  // Preview: asset name, or empty for the chime
};

enum class Result : uint8_t { Ok, Invalid, Clock, Storage, Wifi };

// Where the current wall-clock time came from. Only a reliable source makes
// the clock valid; a stored timestamp is never used to restore time.
enum class TimeSource : uint8_t {
    None,      // Cold start without a battery-backed RTC: time unknown
    Manual,    // Entered by the user
    Network,   // SNTP synchronization
    Retained,  // Set earlier in this power session and kept across a warm reset
};

struct Snapshot {
    Preferences prefs{};
    PrayerDate date{}, hijri{};
    int minute{};                  // Local minute of day
    int next_slot = -1, window = -1, alert = -1;
    int64_t remaining{};           // Seconds until next_slot
    int next_minute = -1;          // Local minute of day of the next boundary
    int progress = 0;              // Elapsed share of the current period, 0-1000
    uint16_t times[kPrayerTimeSlotCount]{};  // Local minute of day per slot
    TimeSource time_source = TimeSource::None;
    bool clock_ok{}, schedule_ok{}, online{}, qiyam_active{}, storage_error{};  // online: address obtained
    MediaInfo media{};
    StorageInfo storage{};
    WifiInfo wifi{};
    LocateInfo locate{};
    bool wifi_saved{};             // The joined network is stored (encrypted NVS)
    bool wifi_persistent{};        // This build can store networks (CONFIG_NVS_ENCRYPTION)
    unsigned completed{};          // Incremented after every command
    Result result = Result::Ok;
};

// display_ready gates SD access, because the SD bus is shared with the panel.
bool controller_start(bool display_ready);
bool controller_send(const Command &command);
bool controller_read(Snapshot &snapshot);

}  // namespace nuros
