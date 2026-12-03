#include "schedule.h"

#include <initializer_list>
#include "prayer_calculator.h"

namespace nuros {
namespace {

constexpr int kObligatory[] = {0, 2, 3, 4, 5};

Events calculate_date(const PrayerSettings &settings, PrayerDate date)
{
    Events events{};
    events.date = date;
    time_t noon = 0;
    if (!manual_instant(date, 12, 0, noon)) return events;
    tm utc{};
    if (!gmtime_r(&noon, &utc)) return events;
    int day_delta = 0;
    if (prayer_date_equal(civil_date(utc), prayer_date_previous(date))) day_delta = 1;
    if (prayer_date_equal(civil_date(utc), prayer_date_next(date))) day_delta = -1;
    const int utc_offset = (12 - utc.tm_hour) * 60 - utc.tm_min + day_delta * 1440;
    PrayerDay day{};
    if (!prayer_calculate_day(settings, date, utc_offset, day)) return events;
    for (unsigned i = 0; i < kPrayerTimeSlotCount; ++i) {
        // Minutes are in the fixed noon offset frame; convert to UTC instants so
        // that a DST transition is applied per event when displayed.
        events.at[i] = noon + (static_cast<int>(day.minutes[i]) - 720) * 60;
    }
    events.hijri = {day.hijri_year, day.hijri_month, day.hijri_day};
    events.available = true;
    return events;
}

}  // namespace

void Agenda::calculate(const PrayerSettings &settings, PrayerDate local)
{
    yesterday = calculate_date(settings, prayer_date_previous(local));
    today = calculate_date(settings, local);
    tomorrow = calculate_date(settings, prayer_date_next(local));
}

Boundary next_prayer(const Agenda &agenda, time_t now)
{
    // Yesterday is included because its Isha can fall after midnight.
    for (const Events *day : {&agenda.yesterday, &agenda.today, &agenda.tomorrow}) {
        if (!day->available) continue;
        for (int i : kObligatory) {
            if (day->at[i] > now) return {day->at[i], i};
        }
    }
    return {};
}

Boundary previous_boundary(const Agenda &agenda, time_t now)
{
    Boundary latest{};
    for (const Events *day : {&agenda.yesterday, &agenda.today}) {
        if (!day->available) continue;
        for (int i = 0; i <= static_cast<int>(PrayerTimeSlot::Isha); ++i) {
            if (day->at[i] <= now && (latest.slot < 0 || day->at[i] >= latest.at)) latest = {day->at[i], i};
        }
    }
    return latest;
}

int current_window(const Agenda &agenda, time_t now)
{
    if (!agenda.today.available) return -1;
    const int slot = previous_boundary(agenda, now).slot;
    return slot == static_cast<int>(PrayerTimeSlot::Sunrise) ? -1 : slot;
}

int alert_bit(int slot)
{
    for (unsigned bit = 0; bit < kAlertCount; ++bit) {
        if (kObligatory[bit] == slot) return static_cast<int>(bit);
    }
    return -1;
}

uint32_t alert_key(const PrayerDate &date, int slot)
{
    return ((uint32_t(date.year) * 13u + date.month) * 32u + date.day) * 8u + uint32_t(slot & 7);
}

DueAlert due_alert(const Agenda &agenda, time_t now, uint8_t mask)
{
    for (const Events *day : {&agenda.today, &agenda.yesterday}) {
        if (!day->available) continue;
        for (int i = static_cast<int>(kAlertCount) - 1; i >= 0; --i) {
            const int slot = kObligatory[i];
            const int64_t age = int64_t(now) - int64_t(day->at[slot]);
            if (age < 0 || age >= kAlertWindowSeconds || !(mask & (1u << i))) continue;
            return {slot, alert_key(day->date, slot), age};
        }
    }
    return {};
}

}  // namespace nuros
