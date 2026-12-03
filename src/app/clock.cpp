#include "clock.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace nuros {

// Contemporary recurring civil rules referenced against IANA tzdb 2026f.
// Zones with irregular rules (for example, Morocco during Ramadan) are omitted;
// users can enter a custom rule instead. Abbreviations are alphabetic labels
// accepted by valid_zone_rule() and are never displayed.
const Zone zones[] = {
    {"UTC", "UTC0", NAN, NAN},
    {"Africa/Algiers", "CET-1", 36.754, 3.059},
    {"Africa/Cairo", "EET-2EEST,M4.5.5/0,M10.5.4/24", 30.044, 31.236},
    {"Africa/Dakar", "GMT0", 14.693, -17.447},
    {"Africa/Johannesburg", "SAST-2", -26.204, 28.047},
    {"Africa/Khartoum", "CAT-2", 15.501, 32.560},
    {"Africa/Lagos", "WAT-1", 6.524, 3.379},
    {"Africa/Nairobi", "EAT-3", -1.286, 36.817},
    {"Africa/Tunis", "CET-1", 36.807, 10.182},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0", 41.878, -87.630},
    {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0", 34.052, -118.244},
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0", 40.713, -74.006},
    {"America/Toronto", "EST5EDT,M3.2.0,M11.1.0", 43.653, -79.383},
    {"Asia/Almaty", "ALMT-5", 43.238, 76.946},
    {"Asia/Amman", "AST-3", 31.954, 35.911},
    {"Asia/Baghdad", "AST-3", 33.315, 44.366},
    {"Asia/Baku", "AZT-4", 40.409, 49.867},
    {"Asia/Dhaka", "BST-6", 23.810, 90.413},
    {"Asia/Dubai", "GST-4", 25.205, 55.271},
    {"Asia/Jakarta", "WIB-7", -6.209, 106.845},
    {"Asia/Jayapura", "WIT-9", -2.533, 140.718},
    {"Asia/Kabul", "AFT-4:30", 34.556, 69.208},
    {"Asia/Karachi", "PKT-5", 24.861, 67.010},
    {"Asia/Kathmandu", "NPT-5:45", 27.717, 85.324},
    {"Asia/Kolkata", "IST-5:30", 22.573, 88.364},
    {"Asia/Kuala_Lumpur", "MYT-8", 3.139, 101.687},
    {"Asia/Makassar", "WITA-8", -5.148, 119.433},
    {"Asia/Manila", "PHT-8", 14.600, 120.984},
    {"Asia/Qatar", "AST-3", 25.286, 51.531},
    {"Asia/Riyadh", "AST-3", 24.714, 46.675},
    {"Asia/Shanghai", "CST-8", 31.230, 121.474},
    {"Asia/Singapore", "SGT-8", 1.352, 103.820},
    {"Asia/Tashkent", "UZT-5", 41.300, 69.240},
    {"Asia/Tehran", "IRST-3:30", 35.689, 51.389},
    {"Asia/Tokyo", "JST-9", 35.676, 139.650},
    {"Australia/Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3", -34.929, 138.601},
    {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3", -33.869, 151.209},
    {"Europe/Amsterdam", "CET-1CEST,M3.5.0,M10.5.0/3", 52.368, 4.904},
    {"Europe/Berlin", "CET-1CEST,M3.5.0,M10.5.0/3", 52.520, 13.405},
    {"Europe/Brussels", "CET-1CEST,M3.5.0,M10.5.0/3", 50.850, 4.352},
    {"Europe/Istanbul", "TRT-3", 41.009, 28.978},
    {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0", 51.507, -0.128},
    {"Europe/Madrid", "CET-1CEST,M3.5.0,M10.5.0/3", 40.417, -3.704},
    {"Europe/Moscow", "MSK-3", 55.756, 37.617},
    {"Europe/Paris", "CET-1CEST,M3.5.0,M10.5.0/3", 48.857, 2.352},
    {"Europe/Rome", "CET-1CEST,M3.5.0,M10.5.0/3", 41.903, 12.496},
    {"Europe/Sarajevo", "CET-1CEST,M3.5.0,M10.5.0/3", 43.856, 18.413},
    {"Europe/Stockholm", "CET-1CEST,M3.5.0,M10.5.0/3", 59.329, 18.069},
    {"Europe/Vienna", "CET-1CEST,M3.5.0,M10.5.0/3", 48.208, 16.374},
    {"Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3", -36.849, 174.763},
};
const unsigned zone_count = sizeof(zones) / sizeof(zones[0]);

namespace {

constexpr double kSuggestionRadiusKm = 100.0;
constexpr double kAmbiguityFactor = 1.5;
constexpr double kEarthRadiusKm = 6371.0;
constexpr double kPi = 3.14159265358979323846;

// Equirectangular approximation; adequate for the short suggestion radius.
double distance_km(double lat1, double lon1, double lat2, double lon2)
{
    const double to_radians = kPi / 180.0;
    double dlon = std::fabs(lon2 - lon1);
    if (dlon > 180.0) dlon = 360.0 - dlon;
    const double x = dlon * to_radians * std::cos((lat1 + lat2) * 0.5 * to_radians);
    const double y = (lat2 - lat1) * to_radians;
    return kEarthRadiusKm * std::sqrt(x * x + y * y);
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
    value = *s++ - '0';
    if (*s >= '0' && *s <= '9') value = value * 10 + *s++ - '0';
    return value >= low && value <= high;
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
    return hours(s, 24, part);
}

}  // namespace

int suggested_zone(double latitude, double longitude)
{
    if (!std::isfinite(latitude) || !std::isfinite(longitude)) return -1;
    int best = -1;
    double best_distance = kSuggestionRadiusKm;
    for (unsigned i = 0; i < zone_count; ++i) {
        if (!std::isfinite(zones[i].latitude)) continue;
        const double d = distance_km(latitude, longitude, zones[i].latitude, zones[i].longitude);
        if (d <= best_distance) {
            best = static_cast<int>(i);
            best_distance = d;
        }
    }
    if (best < 0) return -1;
    // Refuse a suggestion near a boundary between different civil rules.
    for (unsigned i = 0; i < zone_count; ++i) {
        if (!std::isfinite(zones[i].latitude) || std::strcmp(zones[i].rule, zones[best].rule) == 0) continue;
        const double d = distance_km(latitude, longitude, zones[i].latitude, zones[i].longitude);
        if (d <= best_distance * kAmbiguityFactor) return -1;
    }
    return best;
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

bool activate_zone(unsigned index, const char *custom_rule)
{
    const char *rule = index < zone_count ? zones[index].rule : nullptr;
    if (index == custom_zone && valid_zone_rule(custom_rule, kZoneRuleCapacity)) rule = custom_rule;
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
