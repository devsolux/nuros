// Civil time, timezone rules, the UTC schedule and alert eligibility.

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "app/clock.h"
#include "app/schedule.h"
#include "harness.h"

namespace {

using namespace nuros;

constexpr char kBerlin[] = "CET-1CEST,M3.5.0,M10.5.0/3";

void use_zone(const char *rule)
{
    setenv("TZ", rule, 1);
    tzset();
}

int zone_index(const char *name)
{
    for (unsigned i = 0; i < zone_count; ++i) {
        if (std::strcmp(zones[i].name, name) == 0) return static_cast<int>(i);
    }
    return -1;
}

PrayerSettings berlin()
{
    PrayerSettings settings{};
    settings.latitude = 52.52;
    settings.longitude = 13.405;
    return settings;
}

int local_hour(time_t instant)
{
    tm local{};
    localtime_r(&instant, &local);
    return local.tm_hour;
}

time_t at(const PrayerDate &date, int hour, int minute)
{
    time_t value = 0;
    CHECK(manual_instant(date, hour, minute, value));
    return value;
}

}  // namespace

TEST_CASE(catalog_rules_are_valid_and_names_unique)
{
    for (unsigned i = 0; i < zone_count; ++i) {
        CHECK(valid_zone_rule(zones[i].rule, std::strlen(zones[i].rule) + 1));
        CHECK(std::strlen(zones[i].rule) < kZoneRuleCapacity);
        CHECK(std::strlen(zones[i].name) < kZoneNameCapacity);
        for (unsigned j = i + 1; j < zone_count; ++j) CHECK(std::strcmp(zones[i].name, zones[j].name) != 0);
        if (i == 0) continue;
        // Every catalog zone has a reference city and an ISO country code.
        CHECK(std::isfinite(zones[i].latitude) && std::isfinite(zones[i].longitude));
        CHECK(std::strlen(zones[i].country) == 2);
    }
    CHECK(std::strcmp(zones[0].name, "UTC") == 0);
    CHECK(zone_count > 400 && zone_count < 0xFFFF);  // Indices are stored as uint16_t
}

TEST_CASE(custom_rule_validation)
{
    CHECK(valid_zone_rule("IST-5:30", 64));
    CHECK(valid_zone_rule("NPT-5:45", 64));
    CHECK(valid_zone_rule(kBerlin, 64));
    CHECK(valid_zone_rule("EET-2EEST,M4.5.5/0,M10.5.4/24", 64));
    CHECK(!valid_zone_rule("", 64));
    CHECK(!valid_zone_rule("UTC", 64));
    CHECK(!valid_zone_rule("AB-1", 64));
    CHECK(!valid_zone_rule("CET-15", 64));
    CHECK(!valid_zone_rule("CET-1CEST", 64));
    CHECK(!valid_zone_rule("CET-1CEST,M13.5.0,M10.5.0", 64));
    // Transition times beyond 24 h follow RFC 8536 (Jerusalem, Gaza).
    CHECK(valid_zone_rule("IST-2IDT,M3.4.4/26,M10.5.0", 64));
    CHECK(valid_zone_rule("EET-2EEST,M3.4.4/50,M10.4.4/50", 64));
    CHECK(!valid_zone_rule("CET-1CEST,M3.5.0,M10.5.0/168", 64));
    CHECK(!valid_zone_rule("CET-1CEST,M3.5.0,M10.5.0/2:60", 64));
    CHECK(!valid_zone_rule("CET-1CEST,M3.5.0,M10.5.0 ", 64));
    const char unterminated[3] = {'C', 'E', 'T'};
    CHECK(!valid_zone_rule(unterminated, sizeof(unterminated)));
    CHECK(!valid_zone_rule(nullptr, 64));
}

TEST_CASE(zone_lookup_by_name)
{
    CHECK(zone_find("Europe/Berlin") == &zones[zone_index("Europe/Berlin")]);
    CHECK(zone_find("UTC") == &zones[0]);
    CHECK(zone_find("Europe/berlin") == nullptr);
    CHECK(zone_find("Mars/Olympus") == nullptr);
    CHECK(zone_find("") == nullptr);
    CHECK(zone_find(nullptr) == nullptr);
    // Left out because the C library cannot apply their rules.
    CHECK(zone_find("America/Nuuk") == nullptr);
    CHECK(zone_omitted("America/Nuuk"));
    CHECK(zone_omitted("America/Godthab"));  // Link to America/Nuuk
    CHECK(!zone_omitted("Europe/Berlin"));
    CHECK(!zone_omitted(""));
    CHECK(!zone_omitted(nullptr));
}

TEST_CASE(nearest_zone_prefers_the_country)
{
    CHECK(zone_nearest(52.52, 13.40, "DE", 1500) == zone_index("Europe/Berlin"));
    CHECK(zone_nearest(-6.2, 106.8, nullptr, 1500) == zone_index("Asia/Jakarta"));
    // Strasbourg is nearer to Busingen than to Paris, but France keeps Paris.
    CHECK(zone_nearest(48.57, 7.75, "FR", 1500) == zone_index("Europe/Paris"));
    CHECK(zone_nearest(48.57, 7.75, nullptr, 1500) != zone_index("Europe/Paris"));
    CHECK(zone_nearest(-50.0, -140.0, nullptr, 1500) == -1);  // South Pacific
    CHECK(zone_nearest(52.52, 13.40, "XX", 1500) == -1);
    CHECK(zone_nearest(NAN, 13.0, nullptr, 1500) == -1);
}

TEST_CASE(zone_search_ranks_city_prefixes_first)
{
    uint16_t found[8]{};
    size_t n = zone_search("berl", found, 8);
    CHECK(n >= 1);
    CHECK(found[0] == zone_index("Europe/Berlin"));
    n = zone_search("st johns", found, 8);  // '_' and ' ' compare equal
    CHECK(n >= 1);
    CHECK(found[0] == zone_index("America/St_Johns"));
    n = zone_search("york", found, 8);  // Substring of the name
    CHECK(n == 1);
    CHECK(found[0] == zone_index("America/New_York"));
    n = zone_search("NEW", found, 8);
    CHECK(n >= 1);
    char city[kZoneNameCapacity];
    zone_city(zones[found[0]].name, city, sizeof(city));
    CHECK(std::strncmp(city, "New", 3) == 0);
    n = zone_search("tr", found, 8);  // Country code
    bool istanbul = false;
    for (size_t i = 0; i < n && i < 8; ++i) istanbul |= found[i] == zone_index("Europe/Istanbul");
    CHECK(istanbul);
    // The count is complete even when only `capacity` indices are written.
    uint16_t few[3] = {0xFFFF, 0xFFFF, 0xFFFF};
    n = zone_search("a", few, 2);
    CHECK(n > 2);
    CHECK(few[2] == 0xFFFF);
    CHECK(zone_search("", found, 8) == 0);
    CHECK(zone_search("   ", found, 8) == 0);
    CHECK(zone_search(nullptr, found, 8) == 0);
    CHECK(zone_search("xyzzy", found, 8) == 0);
}

TEST_CASE(zone_city_label)
{
    char city[16];
    zone_city("America/Argentina/Buenos_Aires", city, sizeof(city));
    CHECK(std::strcmp(city, "Buenos Aires") == 0);
    zone_city("UTC", city, sizeof(city));
    CHECK(std::strcmp(city, "UTC") == 0);
    zone_city("America/St_Johns", city, 4);
    CHECK(std::strcmp(city, "St ") == 0);
    zone_city(nullptr, city, sizeof(city));
    CHECK(city[0] == 0);
}

TEST_CASE(activate_zone_rejects_invalid_selection)
{
    CHECK(activate_zone("UTC", nullptr));
    CHECK(activate_zone("Asia/Kolkata", nullptr));
    CHECK(local_hour(0) == 5);
    CHECK(!activate_zone("Mars/Olympus", nullptr));
    CHECK(!activate_zone(nullptr, "IST-5:30"));
    CHECK(!activate_zone("", "bogus"));
    CHECK(activate_zone("", "NPT-5:45"));
    CHECK(local_hour(0) == 5);
    // A catalog name wins over a custom rule.
    CHECK(activate_zone("Europe/Berlin", "NPT-5:45"));
    CHECK(local_hour(0) == 1);
}

TEST_CASE(manual_time_conversion)
{
    use_zone(kBerlin);
    time_t value = 0;
    CHECK(manual_instant({2026U, 7U, 1U}, 12, 0, value) && value == 1782900000);
    CHECK(!manual_instant({2026U, 3U, 29U}, 2, 30, value));   // Spring gap
    CHECK(!manual_instant({2026U, 10U, 25U}, 2, 30, value));  // Autumn fold
    CHECK(manual_instant({2026U, 10U, 25U}, 3, 30, value));
    CHECK(manual_instant({2028U, 2U, 29U}, 0, 0, value));      // Leap day
    CHECK(!manual_instant({2026U, 2U, 29U}, 0, 0, value));
    CHECK(!manual_instant({2026U, 1U, 1U}, 24, 0, value));
    CHECK(!manual_instant({2026U, 1U, 1U}, 0, 60, value));

    use_zone("IST-5:30");
    CHECK(manual_instant({2026U, 1U, 1U}, 0, 0, value) && value == 1767205800);
}

TEST_CASE(schedule_handles_dst_per_event)
{
    use_zone(kBerlin);
    Agenda agenda{};
    agenda.calculate(berlin(), {2026U, 3U, 28U});
    CHECK(agenda.today.available && agenda.tomorrow.available && agenda.yesterday.available);
    CHECK(local_hour(agenda.today.at[2]) == 12);     // Dhuhr in CET
    CHECK(local_hour(agenda.tomorrow.at[2]) == 13);  // Dhuhr in CEST after the switch
    for (unsigned i = 1; i < 6; ++i) CHECK(agenda.today.at[i] > agenda.today.at[i - 1]);
    CHECK(agenda.tomorrow.at[0] > agenda.today.at[5]);
}

TEST_CASE(next_prayer_and_window)
{
    use_zone(kBerlin);
    const PrayerDate date{2026U, 1U, 15U};
    Agenda agenda{};
    agenda.calculate(berlin(), date);
    CHECK(agenda.today.available);

    const Events &d = agenda.today;
    Boundary next = next_prayer(agenda, d.at[0] - 1);
    CHECK(next.slot == 0 && next.at == d.at[0]);
    next = next_prayer(agenda, d.at[0]);
    CHECK(next.slot == 2);                            // Sunrise is not a prayer
    next = next_prayer(agenda, d.at[5] + 60);
    CHECK(next.slot == 0 && next.at == agenda.tomorrow.at[0]);

    CHECK(current_window(agenda, d.at[0]) == 0);
    CHECK(current_window(agenda, d.at[1] + 60) == -1);  // Between Sunrise and Dhuhr
    CHECK(current_window(agenda, d.at[3] + 60) == 3);
    CHECK(current_window(agenda, d.at[5] + 60) == 5);
    CHECK(current_window(agenda, at(date, 0, 30)) == 5);  // Isha from yesterday
}

TEST_CASE(post_midnight_isha_at_high_latitude)
{
    use_zone("CET-1CEST,M3.5.0,M10.5.0/3");
    PrayerSettings oslo{};
    oslo.latitude = 59.9139;
    oslo.longitude = 10.7522;  // MWL, angle-based rule: Isha about 00:10 CEST
    Agenda agenda{};
    const PrayerDate date{2026U, 6U, 16U};
    agenda.calculate(oslo, date);
    CHECK(agenda.today.available && agenda.yesterday.available);
    // Yesterday's Isha falls after midnight and precedes today's Fajr.
    CHECK(agenda.yesterday.at[5] > at(date, 0, 0));
    CHECK(agenda.yesterday.at[5] < agenda.today.at[0]);
    const time_t before = agenda.yesterday.at[5] - 60;
    CHECK(current_window(agenda, before) == 4);       // Maghrib continues
    CHECK(next_prayer(agenda, before).slot == 5);
    const DueAlert due = due_alert(agenda, agenda.yesterday.at[5] + 5, kAllAlerts);
    CHECK(due.slot == 5 && due.key == alert_key(agenda.yesterday.date, 5));
    CHECK(due.key < alert_key(date, 0));
}

TEST_CASE(alert_eligibility)
{
    use_zone(kBerlin);
    Agenda agenda{};
    agenda.calculate(berlin(), {2026U, 1U, 15U});
    const Events &d = agenda.today;

    DueAlert due = due_alert(agenda, d.at[2] + 10, kAllAlerts);
    CHECK(due.slot == 2 && due.age == 10 && due.key == alert_key(d.date, 2));
    CHECK(due_alert(agenda, d.at[2] - 1, kAllAlerts).slot == -1);
    CHECK(due_alert(agenda, d.at[2] + kAlertWindowSeconds, kAllAlerts).slot == -1);  // Stale
    CHECK(due_alert(agenda, d.at[1] + 5, kAllAlerts).slot == -1);                     // Sunrise
    CHECK(due_alert(agenda, d.at[2] + 10, kAllAlerts & ~(1u << 1)).slot == -1);       // Dhuhr disabled
    Agenda empty{};
    CHECK(due_alert(empty, d.at[2] + 10, kAllAlerts).slot == -1);

    CHECK(alert_bit(0) == 0 && alert_bit(1) == -1 && alert_bit(2) == 1 && alert_bit(5) == 4 && alert_bit(6) == -1);
}

TEST_CASE(alert_keys_are_chronological)
{
    CHECK(alert_key({2026U, 1U, 15U}, 0) < alert_key({2026U, 1U, 15U}, 5));
    CHECK(alert_key({2026U, 1U, 15U}, 5) < alert_key({2026U, 1U, 16U}, 0));
    CHECK(alert_key({2026U, 1U, 31U}, 5) < alert_key({2026U, 2U, 1U}, 0));
    CHECK(alert_key({2026U, 12U, 31U}, 5) < alert_key({2027U, 1U, 1U}, 0));
    CHECK(alert_key({kMaximumYear, 12U, 31U}, 5) > alert_key({kMinimumYear, 1U, 1U}, 0));
}
