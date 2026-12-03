#include "prayer_calculator.h"

#include <cmath>

// Solar position uses the NOAA Fourier-series approximations for the equation
// of time and declination. Results are deterministic and rounded to minutes.

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMinutesPerDay = 1440.0;

struct CalculationProfile {
    double fajr_angle = 18.0;
    double isha_angle = 17.0;
    uint16_t isha_interval_minutes = 0U;
    double maghrib_angle = 0.0;
    int8_t maghrib_offset_minutes = 0;
    bool seasonal_twilight = false;
};

struct SolarParameters {
    double equation_of_time_minutes = 0.0;
    double declination_radians = 0.0;
};

double radians(double degrees)
{
    return degrees * kPi / 180.0;
}

double degrees(double radians_value)
{
    return radians_value * 180.0 / kPi;
}

double normalized_minutes(double value)
{
    value = std::fmod(value, kMinutesPerDay);
    return value < 0.0 ? value + kMinutesPerDay : value;
}

bool rounded_clock_minutes(double value, uint16_t &minutes)
{
    if (!std::isfinite(value)) {
        return false;
    }
    const long rounded = std::lround(normalized_minutes(value));
    minutes = static_cast<uint16_t>(rounded == 1440L ? 0L : rounded);
    return true;
}

uint16_t day_of_year(const PrayerDate &date)
{
    constexpr uint16_t kCumulativeDays[] = {
        0U, 31U, 59U, 90U, 120U, 151U,
        181U, 212U, 243U, 273U, 304U, 334U,
    };
    const bool leap = (date.year % 4U == 0U && date.year % 100U != 0U) ||
                      date.year % 400U == 0U;
    return static_cast<uint16_t>(
        kCumulativeDays[date.month - 1U] + date.day +
        (leap && date.month > 2U ? 1U : 0U));
}

SolarParameters solar_parameters(const PrayerDate &date)
{
    const double gamma = 2.0 * kPi / 365.0 *
                         (static_cast<double>(day_of_year(date)) - 1.0);
    SolarParameters value = {};
    value.equation_of_time_minutes = 229.18 *
        (0.000075 + 0.001868 * std::cos(gamma) -
         0.032077 * std::sin(gamma) -
         0.014615 * std::cos(2.0 * gamma) -
         0.040849 * std::sin(2.0 * gamma));
    value.declination_radians =
        0.006918 - 0.399912 * std::cos(gamma) +
        0.070257 * std::sin(gamma) -
        0.006758 * std::cos(2.0 * gamma) +
        0.000907 * std::sin(2.0 * gamma) -
        0.002697 * std::cos(3.0 * gamma) +
        0.00148 * std::sin(3.0 * gamma);
    return value;
}

double hour_angle_degrees(double latitude,
                          double declination,
                          double solar_elevation_degrees)
{
    const double latitude_radians = radians(latitude);
    const double numerator =
        std::sin(radians(solar_elevation_degrees)) -
        std::sin(latitude_radians) * std::sin(declination);
    const double denominator =
        std::cos(latitude_radians) * std::cos(declination);
    if (std::fabs(denominator) < 1.0e-12) {
        return NAN;
    }
    const double cosine = numerator / denominator;
    if (cosine < -1.0 || cosine > 1.0) {
        return NAN;
    }
    return degrees(std::acos(cosine));
}

// Resolves one preset or custom selection into the solar parameters in use.
CalculationProfile calculation_profile(const PrayerSettings &settings)
{
    if (settings.calculation_method == kCalculationMethodCustomAngles) {
        return {
            settings.custom_fajr_angle_tenths / 10.0,
            settings.custom_isha_angle_tenths / 10.0,
            0U,
            0.0,
            0,
            false,
        };
    }
    if (settings.calculation_method == kCalculationMethodCustomInterval) {
        return {
            settings.custom_fajr_angle_tenths / 10.0,
            0.0,
            settings.custom_isha_interval_minutes,
            0.0,
            0,
            false,
        };
    }
    const CalculationMethodDefinition *definition =
        prayer_method_by_id(settings.calculation_method);
    if (definition == nullptr) {
        definition = prayer_method_by_id(kDefaultCalculationMethod);
    }
    return {
        definition->fajr_angle_tenths / 10.0,
        definition->isha_angle_tenths / 10.0,
        definition->isha_interval_minutes,
        definition->maghrib_angle_tenths / 10.0,
        definition->maghrib_offset_minutes,
        definition->seasonal_twilight,
    };
}

bool leap_year(uint16_t year)
{
    return (year % 4U == 0U && year % 100U != 0U) ||
           year % 400U == 0U;
}

uint16_t days_since_solstice(const PrayerDate &date, double latitude)
{
    const uint16_t days_in_year = leap_year(date.year) ? 366U : 365U;
    int value = day_of_year(date);
    if (latitude >= 0.0) {
        value += 10;
        if (value >= days_in_year) {
            value -= days_in_year;
        }
    } else {
        value -= leap_year(date.year) ? 173 : 172;
        if (value < 0) {
            value += days_in_year;
        }
    }
    return static_cast<uint16_t>(value);
}

double seasonal_interpolation(double a,
                              double b,
                              double c,
                              double d,
                              uint16_t day)
{
    if (day < 91U) return a + (b - a) / 91.0 * day;
    if (day < 137U) return b + (c - b) / 46.0 * (day - 91U);
    if (day < 183U) return c + (d - c) / 46.0 * (day - 137U);
    if (day < 229U) return d + (c - d) / 46.0 * (day - 183U);
    if (day < 275U) return c + (b - c) / 46.0 * (day - 229U);
    return b + (a - b) / 91.0 * (day - 275U);
}

double seasonal_morning_twilight_minutes(const PrayerDate &date,
                                          double latitude)
{
    const double absolute_latitude = std::fabs(latitude);
    return seasonal_interpolation(
        75.0 + 28.65 / 55.0 * absolute_latitude,
        75.0 + 19.44 / 55.0 * absolute_latitude,
        75.0 + 32.74 / 55.0 * absolute_latitude,
        75.0 + 48.10 / 55.0 * absolute_latitude,
        days_since_solstice(date, latitude));
}

double seasonal_evening_twilight_minutes(const PrayerDate &date,
                                          double latitude)
{
    const double absolute_latitude = std::fabs(latitude);
    return seasonal_interpolation(
        75.0 + 25.60 / 55.0 * absolute_latitude,
        75.0 + 2.050 / 55.0 * absolute_latitude,
        75.0 - 9.210 / 55.0 * absolute_latitude,
        75.0 + 6.140 / 55.0 * absolute_latitude,
        days_since_solstice(date, latitude));
}

double high_latitude_fraction(HighLatitudeRule rule, double angle)
{
    if (rule == HighLatitudeRule::OneSeventh) return 1.0 / 7.0;
    if (rule == HighLatitudeRule::MiddleOfNight) return 0.5;
    return std::fmin(0.5, angle / 60.0);
}

bool calculate_six_times(const PrayerSettings &settings,
                         const PrayerDate &date,
                         int utc_offset_minutes,
                         uint16_t output[6])
{
    const SolarParameters solar = solar_parameters(date);
    const CalculationProfile profile = calculation_profile(settings);
    const double noon = 720.0 - 4.0 * settings.longitude -
                        solar.equation_of_time_minutes +
                        utc_offset_minutes;
    const double latitude = settings.latitude;
    const double sunrise_hour_angle = hour_angle_degrees(
        latitude, solar.declination_radians, -0.833);
    if (!std::isfinite(sunrise_hour_angle)) {
        return false;
    }
    const double sunrise = noon - 4.0 * sunrise_hour_angle;
    const double sunset = noon + 4.0 * sunrise_hour_angle;
    const double maghrib_hour_angle = profile.maghrib_angle > 0.0
                                          ? hour_angle_degrees(
                                                latitude,
                                                solar.declination_radians,
                                                -profile.maghrib_angle)
                                          : 0.0;
    if (profile.maghrib_angle > 0.0 &&
        !std::isfinite(maghrib_hour_angle)) {
        return false;
    }
    const double maghrib = profile.maghrib_angle > 0.0
                               ? noon + 4.0 * maghrib_hour_angle
                               : sunset + profile.maghrib_offset_minutes;

    double fajr_hour_angle = hour_angle_degrees(
        latitude, solar.declination_radians, -profile.fajr_angle);
    double isha_hour_angle = profile.isha_interval_minutes == 0U
                                 ? hour_angle_degrees(
                                       latitude,
                                       solar.declination_radians,
                                       -profile.isha_angle)
                                 : 0.0;
    double fajr = std::isfinite(fajr_hour_angle)
                      ? noon - 4.0 * fajr_hour_angle
                      : NAN;
    double isha = profile.isha_interval_minutes != 0U
                      ? maghrib + profile.isha_interval_minutes
                      : (std::isfinite(isha_hour_angle)
                             ? noon + 4.0 * isha_hour_angle
                             : NAN);

    // Caps twilight spans to an angle-based fraction of the night.
    const double night_length = kMinutesPerDay - (sunset - sunrise);
    if (profile.seasonal_twilight) {
        if (std::fabs(latitude) >= 55.0) {
            fajr = sunrise - night_length / 7.0;
            isha = sunset + night_length / 7.0;
        }
        const double safe_fajr = sunrise -
            seasonal_morning_twilight_minutes(date, latitude);
        const double safe_isha = sunset +
            seasonal_evening_twilight_minutes(date, latitude);
        if (!std::isfinite(fajr) || fajr < safe_fajr) {
            fajr = safe_fajr;
        }
        if (!std::isfinite(isha) || isha > safe_isha) {
            isha = safe_isha;
        }
    } else {
        const double fajr_limit = high_latitude_fraction(settings.high_latitude_rule,
                                      profile.fajr_angle) *
                                  night_length;
        if (!std::isfinite(fajr) || sunrise - fajr > fajr_limit) {
            fajr = sunrise - fajr_limit;
        }
    }
    if (!profile.seasonal_twilight &&
        profile.isha_interval_minutes == 0U) {
        const double isha_limit = high_latitude_fraction(settings.high_latitude_rule, profile.isha_angle) *
                                  night_length;
        if (!std::isfinite(isha) || isha - sunset > isha_limit) {
            isha = sunset + isha_limit;
        }
    }

    const double latitude_radians = radians(latitude);
    const double shadow_factor = settings.asr_school == AsrSchool::Hanafi ? 2.0 : 1.0;
    const double noon_shadow = std::tan(std::fabs(
        latitude_radians - solar.declination_radians));
    const double asr_elevation = degrees(std::atan(
        1.0 / (shadow_factor + noon_shadow)));
    const double asr_hour_angle = hour_angle_degrees(
        latitude, solar.declination_radians, asr_elevation);
    if (!std::isfinite(asr_hour_angle)) {
        return false;
    }

    const double values[] = {
        fajr,
        sunrise,
        noon,
        noon + 4.0 * asr_hour_angle,
        maghrib,
        isha,
    };
    for (size_t index = 0U; index < 6U; ++index) {
        const int adjustment = settings.adjustments[index];
        if (!rounded_clock_minutes(values[index] + adjustment,
                                   output[index])) {
            return false;
        }
    }
    // At high latitudes Isha can fall after local midnight. Keep it after
    // Maghrib on a continuous scale (1440..2879) instead of wrapping it.
    constexpr size_t kMaghrib = static_cast<size_t>(PrayerTimeSlot::Maghrib);
    constexpr size_t kIsha = static_cast<size_t>(PrayerTimeSlot::Isha);
    if (output[kIsha] <= output[kMaghrib]) {
        output[kIsha] = static_cast<uint16_t>(output[kIsha] + 1440U);
    }
    return true;
}

int64_t gregorian_julian_day(const PrayerDate &date)
{
    const int64_t a = (14 - date.month) / 12;
    const int64_t y = static_cast<int64_t>(date.year) + 4800 - a;
    const int64_t m = static_cast<int64_t>(date.month) + 12 * a - 3;
    return date.day + (153 * m + 2) / 5 + 365 * y + y / 4 -
           y / 100 + y / 400 - 32045;
}

void calculate_hijri_date(const PrayerDate &date, PrayerDay &day)
{
    const int64_t julian_day = gregorian_julian_day(date);
    int64_t value = julian_day - 1948440 + 10632;
    const int64_t cycle = (value - 1) / 10631;
    value = value - 10631 * cycle + 354;
    const int64_t correction =
        ((10985 - value) / 5316) * ((50 * value) / 17719) +
        (value / 5670) * ((43 * value) / 15238);
    value = value - ((30 - correction) / 15) *
                        ((17719 * correction) / 50) -
            (correction / 16) * ((15238 * correction) / 43) + 29;
    const int64_t month = (24 * value) / 709;
    const int64_t hijri_day = value - (709 * month) / 24;
    const int64_t hijri_year = 30 * cycle + correction - 30;
    day.hijri_year = static_cast<uint16_t>(hijri_year);
    day.hijri_month = static_cast<uint8_t>(month);
    day.hijri_day = static_cast<uint8_t>(hijri_day);
}

}  // namespace

bool prayer_calculate_day(const PrayerSettings &settings,
                          const PrayerDate &date,
                          int utc_offset_minutes,
                          PrayerDay &day)
{
    if (!prayer_settings_valid(settings) || !prayer_date_valid(date) ||
        utc_offset_minutes < kMinimumUtcOffsetMinutes ||
        utc_offset_minutes > kMaximumUtcOffsetMinutes) {
        return false;
    }
    day = {};
    day.date = date;
    uint16_t today[6] = {};
    uint16_t tomorrow[6] = {};
    if (!calculate_six_times(settings, date, utc_offset_minutes, today) ||
        !calculate_six_times(settings, prayer_date_next(date),
                             utc_offset_minutes, tomorrow)) {
        return false;
    }
    for (size_t index = 0U; index < 6U; ++index) {
        day.minutes[index] = today[index];
    }

    const uint16_t maghrib = today[
        static_cast<size_t>(PrayerTimeSlot::Maghrib)];
    const uint16_t next_fajr = tomorrow[
        static_cast<size_t>(PrayerTimeSlot::Fajr)];
    const uint16_t night_length = static_cast<uint16_t>(
        24U * 60U + next_fajr - maghrib);
    const int qiyam_adjustment = settings.adjustments[
        static_cast<size_t>(PrayerAdjustment::Qiyam)];
    const int qiyam = static_cast<int>(maghrib) +
                      static_cast<int>((2U * night_length + 1U) / 3U) +
                      qiyam_adjustment;
    if (qiyam < 0 || qiyam >= 2 * 24 * 60) {
        return false;
    }
    day.minutes[static_cast<size_t>(PrayerTimeSlot::Qiyam)] =
        static_cast<uint16_t>(qiyam);
    calculate_hijri_date(date, day);
    return prayer_day_valid(day);
}
