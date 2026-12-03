#pragma once

// Civil time helpers. Wall-clock instants are UTC (time_t); the active POSIX TZ
// rule converts them to local dates. These functions use only the C library so
// that they remain independent of the SDK, the display and storage.

#include <cstddef>
#include <cstdint>
#include <ctime>
#include "prayer_time.h"

namespace nuros {

struct Zone {
    const char *name;  // IANA identifier shown to the user
    const char *rule;  // Contemporary recurring POSIX TZ rule
    float latitude;    // Reference city of the zone (NAN for UTC)
    float longitude;
    char country[3];   // ISO 3166-1 alpha-2 code, empty for UTC
    bool irregular;    // Upcoming changes do not follow the rule; check the clock
};

// Generated from the IANA tz database. zones[0] is UTC, the fallback. Zones
// are persisted by name: a newer catalog may add, reorder or drop entries.
extern const Zone zones[];
extern const unsigned zone_count;
constexpr size_t kZoneNameCapacity = 32;
constexpr size_t kZoneRuleCapacity = 64;

// Catalog entry with this exact IANA name, or nullptr.
const Zone *zone_find(const char *name);
// True for an IANA zone (or a link to one) left out of the catalog because the
// C library cannot apply its rule, such as America/Nuuk.
bool zone_omitted(const char *name);

// Index of the zone whose reference city is nearest to the position, or -1
// when none is within max_km. A non-empty country code restricts the search to
// zones of that country.
int zone_nearest(double latitude, double longitude, const char *country, double max_km);

// Case-insensitive search over zone names; '_' matches a space, and a
// two-letter query also matches the country code. Zones whose city starts with
// the query, or whose country code equals it, come first. Writes at most `capacity` catalog indices and returns
// the total number of matches. An empty query matches nothing.
size_t zone_search(const char *query, uint16_t *out, size_t capacity);

// City part of a zone name for display: "America/New_York" -> "New York".
void zone_city(const char *name, char *out, size_t size);

// Great-circle distance in kilometres.
double distance_km(double lat1, double lon1, double lat2, double lon2);

// Validates the bounded POSIX subset accepted for a custom rule:
// STDoffset[DST[offset],Mm.w.d[/time],Mm.w.d[/time]] with times of 0 to 167
// hours (RFC 8536).
bool valid_zone_rule(const char *text, size_t capacity);

// Applies the catalog zone `name`, or the validated custom rule when `name` is
// empty, through TZ and tzset().
bool activate_zone(const char *name, const char *custom_rule);

PrayerDate civil_date(const tm &local);

// Converts a local wall-clock minute in the active zone to UTC. Rejects an
// invalid date, a minute inside a DST gap and an ambiguous minute in a fold.
bool manual_instant(const PrayerDate &date, int hour, int minute, time_t &result);

}  // namespace nuros
