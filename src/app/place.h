#pragma once

// Location detection helpers: bounded JSON field access for the reply of an IP
// geolocation service and the resolution of the reported place to a catalog
// time zone. Platform independent and covered by host tests.

#include <cmath>
#include <cstddef>
#include "clock.h"

namespace nuros {

constexpr size_t kPlaceCapacity = 40;  // City label in UTF-8, including the terminator
constexpr size_t kZoneCandidates = 4;  // Time zone names kept from one reply
// A position farther than this from every reference city of its country (or,
// without a country, from every reference city) falls back to UTC.
constexpr double kMaximumZoneDistanceKm = 1500.0;

struct Place {
    double latitude = NAN;
    double longitude = NAN;
    char city[kPlaceCapacity]{};
    char country[3]{};  // ISO 3166-1 alpha-2, upper case, or empty
    char zones[kZoneCandidates][kZoneNameCapacity]{};  // Reported IANA names
};

// Reads the string value of `key` (at any depth; keys are compared verbatim).
// For an array value, `index` selects the element; for a string, only index 0
// exists. Escapes are decoded to UTF-8 and control characters become spaces.
// The output is truncated at a character boundary. False when absent.
bool json_string(const char *json, size_t length, const char *key, unsigned index, char *out, size_t size);
// Reads a numeric value, or a string holding only a number.
bool json_number(const char *json, size_t length, const char *key, double &out);

// Accepts the field names of common services: latitude and longitude, or loc
// ("lat,lon"); timezone, time_zone or the array timeZones; city or cityName;
// country_code, countryCode or a two-letter country. Returns false unless the
// reply contains a valid position other than 0,0.
bool parse_place(const char *json, size_t length, Place &out);

// Catalog index of the zone for a place: a reported name found in the catalog
// (the one nearest to the position if several), else the nearest reference
// city in the same country, else the nearest one overall, within
// kMaximumZoneDistanceKm; otherwise 0 (UTC). A reported zone the catalog
// omits (zone_omitted) also gives UTC rather than a neighbour's rule.
unsigned resolve_zone(const Place &place);

}  // namespace nuros
