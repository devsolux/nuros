#pragma once

// Persistent user configuration. One owner (the controller task) reads and
// writes NVS; other components receive validated copies.

#include <cstdint>
#include <type_traits>
#include "app/clock.h"
#include "app/locale.h"
#include "app/schedule.h"
#include "audio/adhan_catalog.h"
#include "esp_err.h"
#include "prayer_settings.h"

namespace nuros {

constexpr uint32_t kPreferencesSchema = 3;
constexpr uint8_t kMinimumBrightness = 10;
constexpr uint8_t kMaximumIdleMinutes = 60;

enum class Theme : uint8_t { Auto, Dark, Light, Count };

// Stored as a single NVS blob. A different schema or size is rejected and the
// device returns to first-run setup; there is no migration of older layouts.
struct Preferences {
    uint32_t schema = kPreferencesSchema;
    PrayerSettings prayer{};
    uint8_t configured = 0;       // First-run setup completed
    uint8_t locale = 0;           // Index into the locale table, 0 = English
    uint8_t zone = 0;             // Catalog index or custom_zone
    uint8_t twelve_hour = 0;      // 0 = 24-hour clock (default)
    char zone_rule[kZoneRuleCapacity]{};  // Custom POSIX rule when zone == custom_zone
    uint8_t qiyam = 1;
    uint8_t brightness = 75;      // Percent
    uint8_t idle_minutes = 3;     // 0 = never dim
    uint8_t wifi = 0;             // User consent for station mode and SNTP
    uint8_t volume = 50;          // Percent
    uint8_t muted = 0;            // Sound on: the Adhan plays at prayer times (AUDIO only)
    uint8_t alerts = kAllAlerts;  // Bit per obligatory prayer
    // Online media is on by default and runs only after the user turns on
    // Wi-Fi; either switch turns it off. docs/AUDIO.md#defaults-and-consent
    uint8_t streaming = 1;        // Stream the selection when no verified card copy exists
    uint8_t downloads = 1;        // Copy the selection to an inserted SD card
    uint8_t theme = 0;            // Theme: Auto (dark from Maghrib to sunrise), Dark, Light
    // Selected catalog recording: its release asset name, or empty for the
    // chime only. A name this firmware does not list also means the chime.
    char adhan[kAdhanFileCapacity] = NUROS_DEFAULT_ADHAN;
    // Recording for Fajr: an asset name, or empty to use `adhan` at Fajr too.
    // A name this firmware does not list also means `adhan`.
    char fajr_adhan[kAdhanFileCapacity] = NUROS_DEFAULT_FAJR_ADHAN;
};
static_assert(std::is_trivially_copyable<Preferences>::value, "stored as a blob");

bool preferences_valid(const Preferences &p);

// Initializes the NVS partition. Failures are reported, never auto-erased.
esp_err_t storage_init();
esp_err_t load_preferences(Preferences &p);
esp_err_t save_preferences(const Preferences &p);
// Deliberate factory reset. Erases the NurOS namespace; when the partition
// itself could not be initialized, erases and reinitializes the partition.
esp_err_t erase_preferences();
esp_err_t load_alert_mark(uint32_t &key);
esp_err_t save_alert_mark(uint32_t key);

}  // namespace nuros
