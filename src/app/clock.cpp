#include "clock.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace nuros {

// The catalog is generated from the IANA tz database (tools/generate_zones.py).
// UTC comes first and is the fallback when no zone is known. Zones are stored
// by name, so a regenerated catalog may add, reorder or drop entries.
const Zone zones[] = {
    {"UTC", "UTC0", NAN, NAN, "", false},
#define ZONE(name, rule, latitude, longitude, country, irregular) {name, rule, latitude, longitude, country, irregular},
#define OMITTED(name)
#include "zones.inc"
#undef OMITTED
#undef ZONE
};
const unsigned zone_count = sizeof(zones) / sizeof(zones[0]);

namespace {

const char *const omitted_zones[] = {
#define ZONE(name, rule, latitude, longitude, country, irregular)
#define OMITTED(name) name,
#include "zones.inc"
#undef OMITTED
#undef ZONE
    nullptr,
};

constexpr double kEarthRadiusKm = 6371.0;
constexpr double kPi = 3.14159265358979323846;

char fold(char c)
{
    if (c == '_') return ' ';
    return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
}

// Case-insensitive prefix comparison with '_' and ' ' as equals.
bool starts_with(const char *text, const char *prefix)
{
    for (; *prefix; ++text, ++prefix) {
        if (!*text || fold(*text) != fold(*prefix)) return false;
    }
    return true;
}

bool contains(const char *text, const char *query)
{
    for (; *text; ++text) {
        if (starts_with(text, query)) return true;
    }
    return false;
}

const char *city_part(const char *name)
{
    const char *slash = std::strrchr(name, '/');
    return slash ? slash + 1 : name;
}

bool abbreviation(const char *&s)
{
    const char *begin = s;
    while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) ++s;
    return s - begin >= 3 && s - begin <= 10;
}

bool digits(const char *&s, int low, int high, int &value)
{
    if (*s < '0' || *s > '9') return false;
    value = 0;
    for (int count = 0; count < 3 && *s >= '0' && *s <= '9'; ++count) value = value * 10 + *s++ - '0';
    return (*s < '0' || *s > '9') && value >= low && value <= high;
}

bool hours(const char *&s, int max_hour, int &minutes)
{
    int hour = 0;
    int minute = 0;
    if (!digits(s, 0, max_hour, hour)) return false;
    if (*s == ':') {
        ++s;
        if (!digits(s, 0, 59, minute)) return false;
    }
    minutes = hour * 60 + minute;
    return minutes <= max_hour * 60;
}

// POSIX offsets are west-positive: "CET-1" is UTC+01:00.
bool offset(const char *&s, int &posix_minutes)
{
    const int sign = *s == '-' ? -1 : 1;
    if (*s == '+' || *s == '-') ++s;
    if (!hours(s, 14, posix_minutes)) return false;
    posix_minutes *= sign;
    return posix_minutes >= -14 * 60 && posix_minutes <= 12 * 60;
}

bool take(const char *&s, char expected)
{
    if (*s != expected) return false;
    ++s;
    return true;
}

// Mm.w.d[/time]: month 1-12, week 1-5 (5 = last), weekday 0-6 (0 = Sunday).
bool transition(const char *&s)
{
    int part = 0;
    if (!take(s, 'M') || !digits(s, 1, 12, part) || !take(s, '.') ||
        !digits(s, 1, 5, part) || !take(s, '.') || !digits(s, 0, 6, part)) {
        return false;
    }
    if (*s != '/') return true;
    ++s;
    return hours(s, 167, part);
}

}  // namespace

double distance_km(double lat1, double lon1, double lat2, double lon2)
{
    const double to_radians = kPi / 180.0;
    const double p1 = lat1 * to_radians;
    const double p2 = lat2 * to_radians;
    const double dp = p2 - p1;
    const double dl = (lon2 - lon1) * to_radians;
    const double h = std::sin(dp / 2) * std::sin(dp / 2) +
                     std::cos(p1) * std::cos(p2) * std::sin(dl / 2) * std::sin(dl / 2);
    return 2 * kEarthRadiusKm * std::asin(std::sqrt(std::fmin(1.0, h)));
}

const Zone *zone_find(const char *name)
{
    if (!name || !*name) return nullptr;
    for (unsigned i = 0; i < zone_count; ++i) {
        if (std::strcmp(zones[i].name, name) == 0) return &zones[i];
    }
    return nullptr;
}

bool zone_omitted(const char *name)
{
    if (!name || !*name) return false;
    for (const char *const *omitted = omitted_zones; *omitted; ++omitted) {
        if (std::strcmp(*omitted, name) == 0) return true;
    }
    return false;
}

int zone_nearest(double latitude, double longitude, const char *country, double max_km)
{
    if (!std::isfinite(latitude) || !std::isfinite(longitude)) return -1;
    const bool any_country = !country || !*country;
    int best = -1;
    double best_distance = max_km;
    for (unsigned i = 0; i < zone_count; ++i) {
        const Zone &zone = zones[i];
        if (!std::isfinite(zone.latitude)) continue;
        if (!any_country && std::strncmp(zone.country, country, 2) != 0) continue;
        const double d = distance_km(latitude, longitude, zone.latitude, zone.longitude);
        if (d <= best_distance) {
            best = static_cast<int>(i);
            best_distance = d;
        }
    }
    return best;
}

size_t zone_search(const char *query, uint16_t *out, size_t capacity)
{
    if (!query) return 0;
    while (*query == ' ') ++query;
    if (!*query) return 0;
    const bool code = std::strlen(query) == 2 && query[0] != ' ' && query[1] != ' ';
    size_t total = 0;
    // First the zones whose city starts with the query or whose country code
    // equals it, then the zones whose name contains it.
    for (int pass = 0; pass < 2; ++pass) {
        for (unsigned i = 0; i < zone_count; ++i) {
            const Zone &zone = zones[i];
            const bool first = starts_with(city_part(zone.name), query) ||
                               (code && zone.country[0] && starts_with(zone.country, query));
            const bool match = first || contains(zone.name, query);
            if (!match || first != (pass == 0)) continue;
            if (total < capacity) out[total] = uint16_t(i);
            ++total;
        }
    }
    return total;
}

void zone_city(const char *name, char *out, size_t size)
{
    if (!size) return;
    const char *city = name ? city_part(name) : "";
    size_t n = 0;
    for (; city[n] && n + 1 < size; ++n) out[n] = city[n] == '_' ? ' ' : city[n];
    out[n] = 0;
}

bool valid_zone_rule(const char *s, size_t capacity)
{
    if (!s || capacity == 0 || !std::memchr(s, 0, capacity) || !abbreviation(s)) return false;
    int standard = 0;
    if (!offset(s, standard)) return false;
    if (*s == 0) return true;
    if (!abbreviation(s)) return false;
    int daylight = standard - 60;
    if (*s != ',' && !offset(s, daylight)) return false;
    return daylight >= -14 * 60 && daylight != standard && take(s, ',') && transition(s) &&
           take(s, ',') && transition(s) && *s == 0;
}

bool activate_zone(const char *name, const char *custom_rule)
{
    const Zone *zone = zone_find(name);
    const char *rule = zone ? zone->rule : nullptr;
    if (name && !*name && valid_zone_rule(custom_rule, kZoneRuleCapacity)) rule = custom_rule;
    if (!rule || setenv("TZ", rule, 1) != 0) return false;
    tzset();
    return true;
}

PrayerDate civil_date(const tm &local)
{
    if (local.tm_year + 1900 < 0 || local.tm_year + 1900 > 0xFFFF) return {};
    return {static_cast<uint16_t>(local.tm_year + 1900),
            static_cast<uint8_t>(local.tm_mon + 1), static_cast<uint8_t>(local.tm_mday)};
}

bool manual_instant(const PrayerDate &date, int hour, int minute, time_t &result)
{
    if (!prayer_date_valid(date) || hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;
    bool found = false;
    time_t candidate_result = 0;
    // Each adjacent day supplies a candidate under its own UTC offset. This
    // also finds folds when libc normalizes an ambiguous mktime() input.
    for (int delta : {-1, 0, 1}) {
        tm value{};
        value.tm_year = date.year - 1900;
        value.tm_mon = date.month - 1;
        value.tm_mday = date.day + delta;
        value.tm_hour = hour;
        value.tm_min = minute;
        value.tm_isdst = -1;
        const time_t normalized = mktime(&value);
        if (normalized == static_cast<time_t>(-1)) continue;
        const time_t candidate = normalized - delta * 86400;
        tm back{};
        if (!localtime_r(&candidate, &back) || !prayer_date_equal(date, civil_date(back)) ||
            back.tm_hour != hour || back.tm_min != minute) {
            continue;
        }
        if (found && candidate_result != candidate) return false;
        candidate_result = candidate;
        found = true;
    }
    if (found) result = candidate_result;
    return found;
}

}  // namespace nuros
