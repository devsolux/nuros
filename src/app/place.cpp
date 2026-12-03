#include "place.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace nuros {
namespace {

bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

const char *skip_space(const char *p, const char *end)
{
    while (p < end && space(*p)) ++p;
    return p;
}

// Returns the position after the closing quote of the string starting at `p`
// (which points at the opening quote), or nullptr when it is not terminated.
const char *string_end(const char *p, const char *end)
{
    for (++p; p < end; ++p) {
        if (*p == '\\') {
            if (++p >= end) return nullptr;  // Never step past the end
        } else if (*p == '"') {
            return p + 1;
        }
    }
    return nullptr;
}

// Start of the value of `key`, or nullptr.
const char *value_of(const char *json, size_t length, const char *key)
{
    const char *end = json + length;
    const size_t key_length = std::strlen(key);
    for (const char *p = json; p < end; ++p) {
        if (*p != '"') continue;
        const char *after = string_end(p, end);
        if (!after) return nullptr;
        const char *colon = skip_space(after, end);
        const size_t token = size_t(after - p) - 2;
        if (colon < end && *colon == ':' && token == key_length && std::memcmp(p + 1, key, key_length) == 0) {
            return skip_space(colon + 1, end);
        }
        p = after - 1;  // Skip the string, so a value never matches as a key.
    }
    return nullptr;
}

int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool hex4(const char *p, const char *end, unsigned &value)
{
    if (end - p < 4) return false;
    value = 0;
    for (int i = 0; i < 4; ++i) {
        const int digit = hex(p[i]);
        if (digit < 0) return false;
        value = value * 16 + unsigned(digit);
    }
    return true;
}

// Appends a code point as UTF-8 when it fits completely.
bool put(char *out, size_t size, size_t &used, unsigned code)
{
    char bytes[4];
    size_t n = 0;
    if (code < 0x80) {
        bytes[n++] = char(code);
    } else if (code < 0x800) {
        bytes[n++] = char(0xC0 | (code >> 6));
        bytes[n++] = char(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        bytes[n++] = char(0xE0 | (code >> 12));
        bytes[n++] = char(0x80 | ((code >> 6) & 0x3F));
        bytes[n++] = char(0x80 | (code & 0x3F));
    } else {
        bytes[n++] = char(0xF0 | (code >> 18));
        bytes[n++] = char(0x80 | ((code >> 12) & 0x3F));
        bytes[n++] = char(0x80 | ((code >> 6) & 0x3F));
        bytes[n++] = char(0x80 | (code & 0x3F));
    }
    if (used + n >= size) return false;
    std::memcpy(out + used, bytes, n);
    used += n;
    return true;
}

// Length of the UTF-8 sequence that starts with `lead`, or 0 when invalid.
size_t sequence_length(unsigned char lead)
{
    if (lead < 0x80) return 1;
    if (lead >= 0xC2 && lead <= 0xDF) return 2;
    if (lead >= 0xE0 && lead <= 0xEF) return 3;
    if (lead >= 0xF0 && lead <= 0xF4) return 4;
    return 0;
}

// Decodes the string at `p` (opening quote) into `out`; may leave a partial
// result behind on failure (see decode()).
bool decode_into(const char *p, const char *end, char *out, size_t size)
{
    if (!size || p >= end || *p != '"') return false;
    size_t used = 0;
    bool full = false;
    for (++p; p < end && *p != '"';) {
        unsigned code = 0;
        size_t raw = 0;  // Bytes to copy verbatim
        if (*p == '\\') {
            if (++p >= end) return false;
            const char e = *p++;
            if (e == 'u') {
                if (!hex4(p, end, code)) return false;
                p += 4;
                if (code >= 0xD800 && code <= 0xDBFF) {
                    unsigned low = 0;
                    if (end - p >= 6 && p[0] == '\\' && p[1] == 'u' && hex4(p + 2, end, low) && low >= 0xDC00 &&
                        low <= 0xDFFF) {
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        p += 6;
                    } else {
                        code = '?';
                    }
                } else if (code >= 0xDC00 && code <= 0xDFFF) {
                    code = '?';
                }
            } else {
                code = e == '"' || e == '\\' || e == '/' ? unsigned(e) : ' ';
            }
            if (code < 0x20) code = ' ';
        } else {
            raw = sequence_length(static_cast<unsigned char>(*p));
            if (!raw || size_t(end - p) < raw) return false;
            for (size_t i = 1; i < raw; ++i) {
                if ((static_cast<unsigned char>(p[i]) & 0xC0) != 0x80) return false;
            }
            if (raw == 1 && static_cast<unsigned char>(*p) < 0x20) {
                code = ' ';
                raw = 0;
                ++p;
            }
        }
        if (full) {
            p += raw;
            continue;
        }
        if (raw) {
            if (used + raw >= size) {
                full = true;
            } else {
                std::memcpy(out + used, p, raw);
                used += raw;
            }
            p += raw;
        } else if (!put(out, size, used, code)) {
            full = true;
        }
    }
    if (p >= end) return false;
    out[used] = 0;
    return true;
}

// Decodes the string at `p` (opening quote); `out` is empty on failure.
bool decode(const char *p, const char *end, char *out, size_t size)
{
    if (decode_into(p, end, out, size)) return true;
    if (size) out[0] = 0;
    return false;
}

bool valid_position(double latitude, double longitude)
{
    return std::isfinite(latitude) && std::isfinite(longitude) && latitude >= -90.0 && latitude <= 90.0 &&
           longitude >= -180.0 && longitude <= 180.0 && (latitude != 0.0 || longitude != 0.0);
}

bool parse_double(const char *text, double &out)
{
    char *end = nullptr;
    errno = 0;
    const double value = std::strtod(text, &end);
    if (errno || end == text) return false;
    while (space(*end)) ++end;
    if (*end) return false;
    out = value;
    return true;
}

bool country_code(const char *text, char *out)
{
    if (std::strlen(text) != 2) return false;
    char code[3]{};
    for (int i = 0; i < 2; ++i) {
        char c = text[i];
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if (c < 'A' || c > 'Z') return false;
        code[i] = c;
    }
    std::memcpy(out, code, sizeof(code));
    return true;
}

}  // namespace

bool json_string(const char *json, size_t length, const char *key, unsigned index, char *out, size_t size)
{
    if (!json || !key || !out || !size) return false;
    const char *end = json + length;
    const char *p = value_of(json, length, key);
    if (!p || p >= end) return false;
    if (*p == '"') return index == 0 && decode(p, end, out, size);
    if (*p != '[') return false;
    p = skip_space(p + 1, end);
    for (unsigned i = 0; p < end && *p == '"'; ++i) {
        if (i == index) return decode(p, end, out, size);
        p = string_end(p, end);
        if (!p) return false;
        p = skip_space(p, end);
        if (p >= end || *p != ',') return false;
        p = skip_space(p + 1, end);
    }
    return false;
}

bool json_number(const char *json, size_t length, const char *key, double &out)
{
    if (!json || !key) return false;
    const char *end = json + length;
    const char *p = value_of(json, length, key);
    if (!p || p >= end) return false;
    char text[32];
    if (*p == '"') return json_string(json, length, key, 0, text, sizeof(text)) && parse_double(text, out);
    size_t n = 0;
    while (p + n < end && n + 1 < sizeof(text) &&
           ((p[n] && std::strchr("+-.eE", p[n])) || (p[n] >= '0' && p[n] <= '9'))) {
        text[n] = p[n];
        ++n;
    }
    text[n] = 0;
    return n > 0 && parse_double(text, out);
}

bool parse_place(const char *json, size_t length, Place &out)
{
    Place place{};
    double latitude = NAN;
    double longitude = NAN;
    char text[48];
    if (!json_number(json, length, "latitude", latitude) || !json_number(json, length, "longitude", longitude)) {
        latitude = longitude = NAN;
        if (json_string(json, length, "loc", 0, text, sizeof(text))) {
            char *comma = std::strchr(text, ',');
            if (comma) {
                *comma = 0;
                if (!parse_double(text, latitude) || !parse_double(comma + 1, longitude)) latitude = longitude = NAN;
            }
        }
    }
    if (!valid_position(latitude, longitude)) return false;
    place.latitude = latitude;
    place.longitude = longitude;

    if (!json_string(json, length, "city", 0, place.city, sizeof(place.city))) {
        json_string(json, length, "cityName", 0, place.city, sizeof(place.city));
    }
    for (const char *key : {"country_code", "countryCode", "country"}) {
        if (json_string(json, length, key, 0, text, sizeof(text)) && country_code(text, place.country)) break;
    }
    unsigned count = 0;
    for (const char *key : {"timezone", "time_zone", "timeZones"}) {
        for (unsigned i = 0; count < kZoneCandidates; ++i) {
            if (!json_string(json, length, key, i, text, sizeof(text))) break;
            if (std::strlen(text) < kZoneNameCapacity) std::memcpy(place.zones[count++], text, kZoneNameCapacity);
        }
    }
    out = place;
    return true;
}

unsigned resolve_zone(const Place &place)
{
    const bool located = valid_position(place.latitude, place.longitude);
    int best = -1;
    double best_distance = 0;
    bool omitted = false;
    for (const char *name : place.zones) {
        omitted |= zone_omitted(name);
        const Zone *zone = zone_find(name);
        if (!zone || zone == &zones[0]) continue;
        const double d = located && std::isfinite(zone->latitude)
                             ? distance_km(place.latitude, place.longitude, zone->latitude, zone->longitude)
                             : 0.0;
        if (best < 0 || d < best_distance) {
            best = int(zone - zones);
            best_distance = d;
        }
    }
    if (best >= 0) return unsigned(best);
    // A neighbouring zone would apply another offset: UTC asks the user instead.
    if (omitted || !located) return 0;
    if (place.country[0]) best = zone_nearest(place.latitude, place.longitude, place.country, kMaximumZoneDistanceKm);
    if (best < 0) best = zone_nearest(place.latitude, place.longitude, nullptr, kMaximumZoneDistanceKm);
    return best >= 0 ? unsigned(best) : 0u;
}

}  // namespace nuros
