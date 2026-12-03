#pragma once

#include "prayer_settings.h"
#include "prayer_time.h"

constexpr int kMinimumUtcOffsetMinutes = -12 * 60;
constexpr int kMaximumUtcOffsetMinutes = 14 * 60;

// Calculates the six daily boundaries and Qiyam for one civil date.
//
// The result is expressed in minutes after local midnight of a fixed-offset
// frame (UTC + utc_offset_minutes). Callers convert those minutes to instants
// and apply daylight-saving rules per event. Isha (at high latitudes) and
// Qiyam may exceed 1439 because they can fall after midnight. Returns false when a boundary does not exist, the
// result is not strictly ordered, or an input is out of range.
bool prayer_calculate_day(const PrayerSettings &settings,
                          const PrayerDate &date,
                          int utc_offset_minutes,
                          PrayerDay &day);
