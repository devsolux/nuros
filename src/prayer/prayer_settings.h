#pragma once

// Prayer calculation inputs. This header is platform independent and is
// shared by the calculator, the schedule and the persisted preferences.

#include <cstddef>
#include <cstdint>

constexpr size_t kPrayerAdjustmentCount = 7U;
constexpr int kMaximumAdjustmentMinutes = 30;
constexpr uint8_t kCalculationMethodCustomAngles = 99U;
constexpr uint8_t kCalculationMethodCustomInterval = 100U;
constexpr uint8_t kDefaultCalculationMethod = 3U;  // Muslim World League
constexpr uint16_t kMinimumTwilightAngleTenths = 10U;
constexpr uint16_t kMaximumTwilightAngleTenths = 300U;
constexpr uint16_t kMinimumIshaIntervalMinutes = 1U;
constexpr uint16_t kMaximumIshaIntervalMinutes = 240U;

// Indices into PrayerSettings::adjustments. The order matches PrayerTimeSlot.
enum class PrayerAdjustment : uint8_t {
    Fajr,
    Sunrise,
    Dhuhr,
    Asr,
    Maghrib,
    Isha,
    Qiyam,
    Count,
};

enum class AsrSchool : uint8_t {
    Standard,  // Shadow factor 1 (Shafi'i, Maliki, Hanbali)
    Hanafi,    // Shadow factor 2
    Count,
};

// Limits Fajr and Isha twilight to a fraction of the night when the requested
// depression angle is not reached or would produce an extreme result.
enum class HighLatitudeRule : uint8_t {
    AngleBased,   // Fraction = angle / 60
    OneSeventh,
    MiddleOfNight,
    Count,
};

struct CalculationMethodDefinition {
    uint8_t id = kDefaultCalculationMethod;
    const char *short_name = "MWL";
    uint16_t fajr_angle_tenths = 180U;
    uint16_t isha_angle_tenths = 170U;
    uint16_t isha_interval_minutes = 0U;
    uint16_t maghrib_angle_tenths = 0U;
    int8_t maghrib_offset_minutes = 0;
    bool seasonal_twilight = false;
};

// Persisted as part of the preference blob; keep it trivially copyable.
struct PrayerSettings {
    double latitude = 0.0;
    double longitude = 0.0;
    uint8_t calculation_method = kDefaultCalculationMethod;
    AsrSchool asr_school = AsrSchool::Standard;
    HighLatitudeRule high_latitude_rule = HighLatitudeRule::AngleBased;
    int8_t adjustments[kPrayerAdjustmentCount] = {};
    uint16_t custom_fajr_angle_tenths = 180U;
    uint16_t custom_isha_angle_tenths = 170U;
    uint16_t custom_isha_interval_minutes = 90U;
};

struct RegionalConvention {
    uint8_t method = kDefaultCalculationMethod;
    AsrSchool asr = AsrSchool::Standard;
};

// Calculation method and Asr school customary in a country (ISO 3166-1
// alpha-2, case-insensitive), or Muslim World League with the standard Asr for
// an unknown or empty code. The user can change both in the settings.
RegionalConvention prayer_convention_for_country(const char *country);

bool prayer_settings_valid(const PrayerSettings &settings);
size_t prayer_method_count();
const CalculationMethodDefinition *prayer_method_at(size_t index);
const CalculationMethodDefinition *prayer_method_by_id(uint8_t method);
