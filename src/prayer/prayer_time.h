#pragma once

#include <cstddef>
#include <cstdint>

// Civil calendar date. The application supports the Gregorian years below.
constexpr uint16_t kMinimumYear = 2000U;
constexpr uint16_t kMaximumYear = 2099U;

struct PrayerDate {
    uint16_t year = 0U;
    uint8_t month = 0U;
    uint8_t day = 0U;
};

enum class PrayerTimeSlot : uint8_t {
    Fajr,
    Sunrise,
    Dhuhr,
    Asr,
    Maghrib,
    Isha,
    Qiyam,
    Count,
};

constexpr size_t kPrayerTimeSlotCount =
    static_cast<size_t>(PrayerTimeSlot::Count);

struct PrayerDay {
    PrayerDate date = {};
    // Minutes after local midnight. Isha and Qiyam may exceed 1439.
    uint16_t minutes[kPrayerTimeSlotCount] = {};
    uint16_t hijri_year = 0U;
    uint8_t hijri_month = 0U;
    uint8_t hijri_day = 0U;
};

// True when Fajr through Maghrib are strictly ordered within the day, Isha and
// Qiyam follow Maghrib (possibly after midnight, up to 2879 minutes) and the
// Hijri date is plausible.
bool prayer_day_valid(const PrayerDay &day);
bool prayer_date_valid(const PrayerDate &date);
bool prayer_date_equal(const PrayerDate &left, const PrayerDate &right);
PrayerDate prayer_date_next(const PrayerDate &date);
PrayerDate prayer_date_previous(const PrayerDate &date);
