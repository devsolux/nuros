#include "prayer_time.h"

#include <initializer_list>

namespace {

uint8_t days_in_month(uint16_t year, uint8_t month)
{
    constexpr uint8_t kDays[] = {
        31U, 28U, 31U, 30U, 31U, 30U,
        31U, 31U, 30U, 31U, 30U, 31U,
    };
    if (month < 1U || month > 12U) {
        return 0U;
    }
    const bool leap = (year % 4U == 0U && year % 100U != 0U) ||
                      year % 400U == 0U;
    return month == 2U && leap ? 29U : kDays[month - 1U];
}

}  // namespace

bool prayer_date_valid(const PrayerDate &date)
{
    return date.year >= kMinimumYear && date.year <= kMaximumYear &&
           date.month >= 1U && date.month <= 12U &&
           date.day >= 1U && date.day <= days_in_month(date.year, date.month);
}

bool prayer_day_valid(const PrayerDay &day)
{
    if (!prayer_date_valid(day.date)) {
        return false;
    }
    constexpr uint16_t kDay = 24U * 60U;
    constexpr size_t kMaghrib = static_cast<size_t>(PrayerTimeSlot::Maghrib);
    // Fajr through Maghrib fall within the civil day in strict order.
    for (size_t index = 0U; index <= kMaghrib; ++index) {
        if (day.minutes[index] >= kDay) {
            return false;
        }
        if (index > 0U && day.minutes[index] <= day.minutes[index - 1U]) {
            return false;
        }
    }
    // Isha and Qiyam follow Maghrib and may continue past midnight.
    for (const PrayerTimeSlot night : {PrayerTimeSlot::Isha, PrayerTimeSlot::Qiyam}) {
        const uint16_t value = day.minutes[static_cast<size_t>(night)];
        if (value <= day.minutes[kMaghrib] || value >= 2U * kDay) {
            return false;
        }
    }
    return day.hijri_year >= 1400U && day.hijri_month >= 1U &&
           day.hijri_month <= 12U && day.hijri_day >= 1U &&
           day.hijri_day <= 30U;
}

bool prayer_date_equal(const PrayerDate &left, const PrayerDate &right)
{
    return left.year == right.year && left.month == right.month &&
           left.day == right.day;
}

PrayerDate prayer_date_next(const PrayerDate &date)
{
    PrayerDate next = date;
    if (!prayer_date_valid(date)) {
        return {};
    }
    if (next.day < days_in_month(next.year, next.month)) {
        ++next.day;
        return next;
    }
    next.day = 1U;
    if (next.month < 12U) {
        ++next.month;
    } else {
        next.month = 1U;
        ++next.year;
    }
    return next;
}

PrayerDate prayer_date_previous(const PrayerDate &date)
{
    if (!prayer_date_valid(date)) {
        return {};
    }
    PrayerDate previous = date;
    if (previous.day > 1U) {
        --previous.day;
        return previous;
    }
    if (previous.month > 1U) {
        --previous.month;
    } else {
        previous.month = 12U;
        --previous.year;
    }
    previous.day = days_in_month(previous.year, previous.month);
    return previous;
}
