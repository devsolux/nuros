// Prayer calculator, settings and civil date arithmetic.

#include <cstring>
#include "harness.h"
#include "prayer_calculator.h"

namespace {

constexpr size_t slot(PrayerTimeSlot s) { return static_cast<size_t>(s); }

PrayerSettings jakarta()
{
    PrayerSettings settings{};
    settings.latitude = -6.2088;
    settings.longitude = 106.8456;
    return settings;
}

constexpr int kJakartaOffset = 7 * 60;
constexpr PrayerDate kDate{2026U, 8U, 28U};

}  // namespace

TEST_CASE(calculator_produces_ordered_day)
{
    PrayerDay day{};
    CHECK(prayer_calculate_day(jakarta(), kDate, kJakartaOffset, day));
    CHECK(prayer_day_valid(day));
    const uint16_t *m = day.minutes;
    CHECK(m[slot(PrayerTimeSlot::Fajr)] >= 4 * 60 && m[slot(PrayerTimeSlot::Fajr)] <= 6 * 60);
    CHECK(m[slot(PrayerTimeSlot::Sunrise)] < 7 * 60);
    CHECK(m[slot(PrayerTimeSlot::Dhuhr)] >= 11 * 60 && m[slot(PrayerTimeSlot::Dhuhr)] <= 13 * 60);
    CHECK(m[slot(PrayerTimeSlot::Maghrib)] >= 17 * 60 && m[slot(PrayerTimeSlot::Maghrib)] <= 19 * 60);
    CHECK(m[slot(PrayerTimeSlot::Qiyam)] > m[slot(PrayerTimeSlot::Isha)]);
}

TEST_CASE(qiyam_starts_last_third_of_night)
{
    PrayerDay day{}, next{};
    CHECK(prayer_calculate_day(jakarta(), kDate, kJakartaOffset, day));
    CHECK(prayer_calculate_day(jakarta(), prayer_date_next(kDate), kJakartaOffset, next));
    const unsigned maghrib = day.minutes[slot(PrayerTimeSlot::Maghrib)];
    const unsigned night = 24U * 60U + next.minutes[slot(PrayerTimeSlot::Fajr)] - maghrib;
    CHECK(day.minutes[slot(PrayerTimeSlot::Qiyam)] == maghrib + (2U * night + 1U) / 3U);
}

TEST_CASE(hanafi_asr_is_later)
{
    PrayerSettings hanafi = jakarta();
    hanafi.asr_school = AsrSchool::Hanafi;
    PrayerDay standard_day{}, hanafi_day{};
    CHECK(prayer_calculate_day(jakarta(), kDate, kJakartaOffset, standard_day));
    CHECK(prayer_calculate_day(hanafi, kDate, kJakartaOffset, hanafi_day));
    CHECK(hanafi_day.minutes[slot(PrayerTimeSlot::Asr)] > standard_day.minutes[slot(PrayerTimeSlot::Asr)]);
    CHECK(hanafi_day.minutes[slot(PrayerTimeSlot::Dhuhr)] == standard_day.minutes[slot(PrayerTimeSlot::Dhuhr)]);
}

TEST_CASE(adjustments_apply_per_prayer)
{
    PrayerSettings adjusted = jakarta();
    adjusted.adjustments[static_cast<size_t>(PrayerAdjustment::Fajr)] = 3;
    adjusted.adjustments[static_cast<size_t>(PrayerAdjustment::Qiyam)] = -2;
    PrayerDay base{}, day{};
    CHECK(prayer_calculate_day(jakarta(), kDate, kJakartaOffset, base));
    CHECK(prayer_calculate_day(adjusted, kDate, kJakartaOffset, day));
    CHECK(day.minutes[slot(PrayerTimeSlot::Fajr)] == base.minutes[slot(PrayerTimeSlot::Fajr)] + 3U);
    // A 3-minute later next Fajr lengthens the night by 3 minutes, moving
    // Qiyam by exactly 2 minutes, which the -2 adjustment cancels.
    CHECK(day.minutes[slot(PrayerTimeSlot::Qiyam)] == base.minutes[slot(PrayerTimeSlot::Qiyam)]);
}

TEST_CASE(method_catalog)
{
    CHECK(prayer_method_count() == 25U);
    CHECK(std::strcmp(prayer_method_by_id(2U)->short_name, "ISNA") == 0);
    CHECK(std::strcmp(prayer_method_by_id(11U)->short_name, "MUIS") == 0);
    CHECK(std::strcmp(prayer_method_by_id(13U)->short_name, "D\u0130B") == 0);
    CHECK(std::strcmp(prayer_method_by_id(20U)->short_name, "KEMENAG") == 0);
    CHECK(prayer_method_by_id(6U) == nullptr);
    for (size_t i = 0; i < prayer_method_count(); ++i) {
        PrayerSettings settings = jakarta();
        settings.calculation_method = prayer_method_at(i)->id;
        PrayerDay day{};
        CHECK(prayer_calculate_day(settings, kDate, kJakartaOffset, day));
    }
}

TEST_CASE(custom_methods_match_equivalent_presets)
{
    PrayerSettings isna = jakarta();
    isna.calculation_method = 2U;
    PrayerSettings angles = jakarta();
    angles.calculation_method = kCalculationMethodCustomAngles;
    angles.custom_fajr_angle_tenths = 150U;
    angles.custom_isha_angle_tenths = 150U;
    PrayerDay a{}, b{};
    CHECK(prayer_calculate_day(isna, kDate, kJakartaOffset, a));
    CHECK(prayer_calculate_day(angles, kDate, kJakartaOffset, b));
    CHECK(a.minutes[slot(PrayerTimeSlot::Fajr)] == b.minutes[slot(PrayerTimeSlot::Fajr)]);
    CHECK(a.minutes[slot(PrayerTimeSlot::Isha)] == b.minutes[slot(PrayerTimeSlot::Isha)]);

    PrayerSettings qatar = jakarta();
    qatar.calculation_method = 10U;
    PrayerSettings interval = jakarta();
    interval.calculation_method = kCalculationMethodCustomInterval;
    interval.custom_fajr_angle_tenths = 180U;
    interval.custom_isha_interval_minutes = 90U;
    CHECK(prayer_calculate_day(qatar, kDate, kJakartaOffset, a));
    CHECK(prayer_calculate_day(interval, kDate, kJakartaOffset, b));
    CHECK(a.minutes[slot(PrayerTimeSlot::Fajr)] == b.minutes[slot(PrayerTimeSlot::Fajr)]);
    CHECK(a.minutes[slot(PrayerTimeSlot::Isha)] == b.minutes[slot(PrayerTimeSlot::Isha)]);
}

TEST_CASE(high_latitude_rules)
{
    PrayerSettings oslo{};
    oslo.latitude = 59.9139;
    oslo.longitude = 10.7522;
    oslo.calculation_method = 15U;  // Moonsighting seasonal twilight
    PrayerDay day{};
    CHECK(prayer_calculate_day(oslo, {2026U, 6U, 15U}, 120, day));
    CHECK(day.minutes[slot(PrayerTimeSlot::Fajr)] < day.minutes[slot(PrayerTimeSlot::Sunrise)]);
    CHECK(day.minutes[slot(PrayerTimeSlot::Maghrib)] < day.minutes[slot(PrayerTimeSlot::Isha)]);

    for (uint8_t rule = 0; rule < static_cast<uint8_t>(HighLatitudeRule::Count); ++rule) {
        PrayerSettings mwl = oslo;
        mwl.calculation_method = kDefaultCalculationMethod;
        mwl.high_latitude_rule = static_cast<HighLatitudeRule>(rule);
        CHECK(prayer_calculate_day(mwl, {2026U, 6U, 15U}, 120, day));
    }

    PrayerSettings polar{};
    polar.latitude = 69.65;  // Tromsø: no sunrise at the December solstice
    polar.longitude = 18.96;
    CHECK(!prayer_calculate_day(polar, {2026U, 12U, 21U}, 60, day));
}

TEST_CASE(settings_validation)
{
    PrayerSettings settings = jakarta();
    CHECK(prayer_settings_valid(settings));
    settings.latitude = 95.0;
    CHECK(!prayer_settings_valid(settings));
    settings = jakarta();
    settings.custom_fajr_angle_tenths = 0U;
    CHECK(!prayer_settings_valid(settings));
    settings = jakarta();
    settings.adjustments[0] = 31;
    CHECK(!prayer_settings_valid(settings));
    settings = jakarta();
    settings.calculation_method = 6U;
    CHECK(!prayer_settings_valid(settings));
    settings = jakarta();
    settings.asr_school = AsrSchool::Count;
    CHECK(!prayer_settings_valid(settings));
    PrayerDay day{};
    CHECK(!prayer_calculate_day(jakarta(), kDate, 15 * 60, day));
    CHECK(!prayer_calculate_day(jakarta(), {2026U, 2U, 29U}, kJakartaOffset, day));
}

TEST_CASE(date_arithmetic)
{
    CHECK(prayer_date_equal(prayer_date_next({2028U, 2U, 28U}), {2028U, 2U, 29U}));
    CHECK(prayer_date_equal(prayer_date_next({2026U, 2U, 28U}), {2026U, 3U, 1U}));
    CHECK(prayer_date_equal(prayer_date_next({2026U, 12U, 31U}), {2027U, 1U, 1U}));
    CHECK(prayer_date_equal(prayer_date_previous({2027U, 1U, 1U}), {2026U, 12U, 31U}));
    CHECK(prayer_date_equal(prayer_date_previous({2028U, 3U, 1U}), {2028U, 2U, 29U}));
    CHECK(prayer_date_valid({2000U, 2U, 29U}));
    CHECK(!prayer_date_valid({2026U, 2U, 29U}));
    CHECK(!prayer_date_valid({1999U, 12U, 31U}));
    CHECK(!prayer_date_valid({2100U, 1U, 1U}));
    CHECK(!prayer_date_valid({2026U, 4U, 31U}));
}

TEST_CASE(hijri_date_is_plausible)
{
    PrayerDay day{};
    CHECK(prayer_calculate_day(jakarta(), kDate, kJakartaOffset, day));
    CHECK(day.hijri_year == 1448U);
    CHECK(day.hijri_month >= 1U && day.hijri_month <= 12U);
}
