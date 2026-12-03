#pragma once

// Civil time helpers. Wall-clock instants are UTC (time_t); the active POSIX TZ
// rule converts them to local dates. These functions use only the C library so
// that they remain independent of the SDK, the display and storage.

#include <cstddef>
#include <ctime>
#include "prayer_time.h"

namespace nuros {

struct Zone {
    const char *name;  // IANA identifier shown to the user
    const char *rule;  // Contemporary recurring POSIX TZ rule
    double latitude;   // Reference city used for suggestions
    double longitude;
};

// Catalog indices are persisted. After a release, append entries only.
extern const Zone zones[];
extern const unsigned zone_count;
constexpr unsigned custom_zone = 255;
constexpr size_t kZoneRuleCapacity = 64;

// Returns the catalog index for a nearby reference city, or -1 when no city is
// close enough or a city with a different civil rule is comparably close.
int suggested_zone(double latitude, double longitude);

// Validates the bounded POSIX subset accepted for a custom rule:
// STDoffset[DST[offset],Mm.w.d[/time],Mm.w.d[/time]].
bool valid_zone_rule(const char *text, size_t capacity);

// Applies a catalog zone or a validated custom rule through TZ and tzset().
bool activate_zone(unsigned index, const char *custom_rule);

PrayerDate civil_date(const tm &local);

// Converts a local wall-clock minute in the active zone to UTC. Rejects an
// invalid date, a minute inside a DST gap and an ambiguous minute in a fold.
bool manual_instant(const PrayerDate &date, int hour, int minute, time_t &result);

}  // namespace nuros
