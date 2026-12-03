// Location replies of IP geolocation services, their time zone resolution and
// the regional calculation conventions applied after detection.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "app/place.h"
#include "harness.h"
#include "prayer_settings.h"

namespace {

using namespace nuros;

bool parse(const char *json, Place &place) { return parse_place(json, std::strlen(json), place); }

unsigned zone_index(const char *name)
{
    const Zone *zone = zone_find(name);
    return zone ? unsigned(zone - zones) : 0xFFFFu;
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

Place at(double latitude, double longitude, const char *country)
{
    Place place{};
    place.latitude = latitude;
    place.longitude = longitude;
    std::strncpy(place.country, country, sizeof(place.country) - 1);
    return place;
}

}  // namespace

TEST_CASE(place_from_array_time_zones)
{
    // Field names of the primary service; the address is not read.
    const char *json =
        R"({"ipVersion":4,"ipAddress":"203.0.113.7","latitude":41.0082,"longitude":28.9784,)"
        R"("countryName":"Türkiye","countryCode":"TR","timeZones":["Europe/Istanbul"],)"
        R"("zipCode":"34122","cityName":"Istanbul","regionName":"Istanbul","isProxy":false})";
    Place place;
    CHECK(parse(json, place));
    CHECK(near(place.latitude, 41.0082) && near(place.longitude, 28.9784));
    CHECK(std::strcmp(place.city, "Istanbul") == 0);
    CHECK(std::strcmp(place.country, "TR") == 0);
    CHECK(std::strcmp(place.zones[0], "Europe/Istanbul") == 0);
    CHECK(place.zones[1][0] == 0);
    CHECK(resolve_zone(place) == zone_index("Europe/Istanbul"));
}

TEST_CASE(place_from_combined_coordinates)
{
    // Field names of the secondary service.
    const char *json =
        "{\n  \"ip\": \"198.51.100.4\",\n  \"city\": \"Berlin\",\n  \"region\": \"Berlin\",\n"
        "  \"country\": \"DE\",\n  \"loc\": \"52.5244,13.4105\",\n  \"postal\": \"10178\",\n"
        "  \"timezone\": \"Europe/Berlin\"\n}";
    Place place;
    CHECK(parse(json, place));
    CHECK(near(place.latitude, 52.5244) && near(place.longitude, 13.4105));
    CHECK(std::strcmp(place.city, "Berlin") == 0);
    CHECK(std::strcmp(place.country, "DE") == 0);
    CHECK(std::strcmp(place.zones[0], "Europe/Berlin") == 0);
    CHECK(resolve_zone(place) == zone_index("Europe/Berlin"));
}

TEST_CASE(place_from_snake_case_fields)
{
    const char *json =
        R"({"ip":"192.0.2.1","city":"Jakarta","country":"ID","country_name":"Indonesia","country_code":"id",)"
        R"("latitude":"-6.2146","longitude":"106.8451","timezone":"Asia/Jakarta","utc_offset":"+0700"})";
    Place place;
    CHECK(parse(json, place));
    CHECK(near(place.latitude, -6.2146) && near(place.longitude, 106.8451));
    CHECK(std::strcmp(place.country, "ID") == 0);
    CHECK(resolve_zone(place) == zone_index("Asia/Jakarta"));
}

TEST_CASE(place_rejects_unusable_replies)
{
    Place place;
    CHECK(!parse("", place));
    CHECK(!parse("{}", place));
    CHECK(!parse(R"({"latitude":0,"longitude":0,"timezone":"UTC"})", place));  // Unknown position
    CHECK(!parse(R"({"latitude":91,"longitude":10})", place));
    CHECK(!parse(R"({"latitude":10,"longitude":-181})", place));
    CHECK(!parse(R"({"latitude":null,"longitude":10})", place));
    CHECK(!parse(R"({"latitude":"north","longitude":10})", place));
    CHECK(!parse(R"({"latitude":1e999,"longitude":10})", place));
    CHECK(!parse(R"({"loc":"52.5"})", place));
    CHECK(!parse(R"({"loc":"52.5,x"})", place));
    CHECK(!parse(R"({"error":true,"reason":"RateLimited"})", place));
    // Truncated in the middle of the reply.
    CHECK(!parse(R"({"loc":"52.5,13.4)", place));
    const char partial[] = R"({"latitude":52.5,"longitude":13.4})";
    CHECK(!parse_place(partial, 14, place));
}

TEST_CASE(place_keys_never_match_values)
{
    Place place;
    CHECK(parse(R"({"note":"latitude","x":"\"latitude\":5","latitude":10.5,"longitude":20.25})", place));
    CHECK(near(place.latitude, 10.5) && near(place.longitude, 20.25));
    CHECK(place.city[0] == 0 && place.country[0] == 0 && place.zones[0][0] == 0);
}

TEST_CASE(place_decodes_escapes_to_utf8)
{
    Place place;
    CHECK(parse(R"({"latitude":-23.55,"longitude":-46.63,"city":"São \"Paulo\"\\\/\n"})", place));
    CHECK(std::strcmp(place.city, "S\xC3\xA3o \"Paulo\"\\/ ") == 0);
    CHECK(parse(R"({"latitude":1,"longitude":1,"city":"🕌 \ud800 x"})", place));
    CHECK(std::strcmp(place.city, "\xF0\x9F\x95\x8C ? x") == 0);  // Pair decoded, lone surrogate replaced
    CHECK(parse("{\"latitude\":1,\"longitude\":1,\"city\":\"\xD8\xA7\xD9\x84\xD9\x82\xD8\xAF\xD8\xB3\"}", place));
    CHECK(std::strcmp(place.city, "\xD8\xA7\xD9\x84\xD9\x82\xD8\xAF\xD8\xB3") == 0);
    // Invalid UTF-8 rejects the field, not the position.
    CHECK(parse("{\"latitude\":1,\"longitude\":1,\"city\":\"\xC3\x28\"}", place));
    CHECK(place.city[0] == 0);
}

TEST_CASE(place_truncates_at_character_boundary)
{
    // 38 ASCII bytes leave room for one more byte only: the two-byte letter is dropped.
    char json[160];
    std::snprintf(json, sizeof(json), R"({"latitude":1,"longitude":1,"city":"%sétail"})",
                  "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    Place place;
    CHECK(parse(json, place));
    CHECK(std::strlen(place.city) == 38);
    std::snprintf(json, sizeof(json), "{\"latitude\":1,\"longitude\":1,\"city\":\"%s\xC3\xA9tail\"}",
                  "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    CHECK(parse(json, place));
    CHECK(std::strlen(place.city) == 38);
    // An overlong zone name is skipped instead of being cut.
    CHECK(parse(R"({"latitude":1,"longitude":1,"timezone":"America/Argentina/ComodRivadavia_Extra_Long"})", place));
    CHECK(place.zones[0][0] == 0);
}

TEST_CASE(place_country_code_must_be_two_letters)
{
    Place place;
    CHECK(parse(R"({"latitude":1,"longitude":1,"country":"D1"})", place));
    CHECK(place.country[0] == 0);
    CHECK(parse(R"({"latitude":1,"longitude":1,"country":"Germany","country_code":"DEU","countryCode":"de"})",
                place));
    CHECK(std::strcmp(place.country, "DE") == 0);
}

TEST_CASE(json_arrays_by_index)
{
    const char *json = R"({"timeZones": [ "Europe/Paris" , "Europe/Berlin" ], "n": [1]})";
    const size_t length = std::strlen(json);
    char out[32];
    CHECK(json_string(json, length, "timeZones", 0, out, sizeof(out)) && std::strcmp(out, "Europe/Paris") == 0);
    CHECK(json_string(json, length, "timeZones", 1, out, sizeof(out)) && std::strcmp(out, "Europe/Berlin") == 0);
    CHECK(!json_string(json, length, "timeZones", 2, out, sizeof(out)));
    CHECK(!json_string(json, length, "n", 0, out, sizeof(out)));
    CHECK(!json_string(json, length, "missing", 0, out, sizeof(out)));
    CHECK(!json_string(json, length, "timeZones", 0, out, 0));
    double value = 0;
    CHECK(!json_number(json, length, "timeZones", value));
}

TEST_CASE(resolve_zone_fallbacks)
{
    // Several reported names: the one nearest to the position wins.
    Place place = at(52.52, 13.40, "DE");
    std::strcpy(place.zones[0], "Europe/Paris");
    std::strcpy(place.zones[1], "Europe/Berlin");
    CHECK(resolve_zone(place) == zone_index("Europe/Berlin"));
    // A reported name outside the catalog, or UTC, falls back to the country.
    place = at(48.57, 7.75, "FR");
    std::strcpy(place.zones[0], "Mars/Olympus");
    std::strcpy(place.zones[1], "UTC");
    CHECK(resolve_zone(place) == zone_index("Europe/Paris"));
    // Without a country, the nearest reference city.
    place = at(-6.3, 106.9, "");
    CHECK(resolve_zone(place) == zone_index("Asia/Jakarta"));
    // A country without a nearby reference city uses any nearby city.
    place = at(52.52, 13.40, "XX");
    CHECK(resolve_zone(place) == zone_index("Europe/Berlin"));
    // A zone the catalog cannot represent never borrows a neighbour's rule.
    place = at(64.18, -51.72, "GL");
    std::strcpy(place.zones[0], "America/Nuuk");
    CHECK(resolve_zone(place) == 0);
    // Far from every reference city: UTC.
    place = at(-50.0, -140.0, "");
    CHECK(resolve_zone(place) == 0);
    // A name alone is enough; nothing at all is UTC.
    place = Place{};
    std::strcpy(place.zones[0], "Asia/Kolkata");
    CHECK(resolve_zone(place) == zone_index("Asia/Kolkata"));
    CHECK(resolve_zone(Place{}) == 0);
}

TEST_CASE(regional_conventions)
{
    RegionalConvention c = prayer_convention_for_country("TR");
    CHECK(c.method == 13U && c.asr == AsrSchool::Standard);
    c = prayer_convention_for_country("pk");
    CHECK(c.method == 1U && c.asr == AsrSchool::Hanafi);
    c = prayer_convention_for_country("SA");
    CHECK(c.method == 4U);
    c = prayer_convention_for_country("US");
    CHECK(c.method == 2U);
    c = prayer_convention_for_country("DE");
    CHECK(c.method == kDefaultCalculationMethod && c.asr == AsrSchool::Standard);
    c = prayer_convention_for_country("");
    CHECK(c.method == kDefaultCalculationMethod);
    c = prayer_convention_for_country(nullptr);
    CHECK(c.method == kDefaultCalculationMethod);
    c = prayer_convention_for_country("TUR");
    CHECK(c.method == kDefaultCalculationMethod);
    // Every convention names a method the calculator knows.
    for (const char *country : {"AE", "AF", "BD", "BH", "CA", "DZ", "EG", "FR", "ID", "IN", "IR", "JO", "KW", "MA",
                                "MY", "OM", "PK", "PT", "QA", "RU", "SA", "SG", "TN", "TR", "US"}) {
        CHECK(prayer_method_by_id(prayer_convention_for_country(country).method) != nullptr);
    }
}
