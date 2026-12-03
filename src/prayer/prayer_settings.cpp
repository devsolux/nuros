#include "prayer_settings.h"

#include <cmath>

namespace {

// Stable identifiers are persisted. ID 6 is intentionally unused.
constexpr CalculationMethodDefinition kCalculationMethods[] = {
    {0U, "JAFARI", 160U, 140U, 0U, 40U, 0},
    {1U, "KARACHI", 180U, 180U, 0U},
    {2U, "ISNA", 150U, 150U, 0U},
    {3U, "MWL", 180U, 170U, 0U},
    {4U, "UMM AL-QURA", 185U, 0U, 90U},
    {5U, "EGYPT", 195U, 175U, 0U},
    {7U, "TEHRAN", 177U, 140U, 0U, 45U, 0},
    {8U, "GULF", 195U, 0U, 90U},
    {9U, "KUWAIT", 180U, 175U, 0U},
    {10U, "QATAR", 180U, 0U, 90U},
    {11U, "MUIS", 200U, 180U, 0U},
    {12U, "UOIF", 120U, 120U, 0U},
    {13U, "D\u0130B", 180U, 170U, 0U},
    {14U, "RUSSIA", 160U, 150U, 0U},
    {15U, "MOONSIGHTING", 180U, 180U, 0U, 0U, 0, true},
    {16U, "DUBAI", 182U, 182U, 0U},
    {17U, "JAKIM", 200U, 180U, 0U},
    {18U, "TUNISIA", 180U, 180U, 0U},
    {19U, "ALGERIA", 180U, 170U, 0U},
    {20U, "KEMENAG", 200U, 180U, 0U},
    {21U, "MOROCCO", 190U, 170U, 0U},
    {22U, "PORTUGAL", 180U, 0U, 77U, 0U, 3},
    {23U, "JORDAN", 180U, 180U, 0U, 0U, 5},
    {kCalculationMethodCustomAngles, "CUSTOM ANGLES", 180U, 170U, 0U},
    {kCalculationMethodCustomInterval, "CUSTOM INTERVAL", 180U, 0U, 90U},
};

bool in_range(uint16_t value, uint16_t low, uint16_t high)
{
    return value >= low && value <= high;
}

}  // namespace

bool prayer_settings_valid(const PrayerSettings &settings)
{
    for (const int8_t adjustment : settings.adjustments) {
        if (adjustment < -kMaximumAdjustmentMinutes ||
            adjustment > kMaximumAdjustmentMinutes) {
            return false;
        }
    }
    return std::isfinite(settings.latitude) &&
           std::isfinite(settings.longitude) &&
           settings.latitude >= -90.0 && settings.latitude <= 90.0 &&
           settings.longitude >= -180.0 && settings.longitude <= 180.0 &&
           prayer_method_by_id(settings.calculation_method) != nullptr &&
           settings.asr_school < AsrSchool::Count &&
           settings.high_latitude_rule < HighLatitudeRule::Count &&
           in_range(settings.custom_fajr_angle_tenths,
                    kMinimumTwilightAngleTenths, kMaximumTwilightAngleTenths) &&
           in_range(settings.custom_isha_angle_tenths,
                    kMinimumTwilightAngleTenths, kMaximumTwilightAngleTenths) &&
           in_range(settings.custom_isha_interval_minutes,
                    kMinimumIshaIntervalMinutes, kMaximumIshaIntervalMinutes);
}

size_t prayer_method_count()
{
    return sizeof(kCalculationMethods) / sizeof(kCalculationMethods[0]);
}

const CalculationMethodDefinition *prayer_method_at(size_t index)
{
    return index < prayer_method_count() ? &kCalculationMethods[index] : nullptr;
}

const CalculationMethodDefinition *prayer_method_by_id(uint8_t method)
{
    for (const CalculationMethodDefinition &definition : kCalculationMethods) {
        if (definition.id == method) {
            return &definition;
        }
    }
    return nullptr;
}
