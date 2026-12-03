#pragma once

// The authoritative prayer schedule: UTC instants for the local date and its
// neighbours, the active window, the next boundary and alert eligibility.
// Independent of storage, networking, audio and the UI.

#include <cstdint>
#include <ctime>
#include "clock.h"
#include "prayer_settings.h"

namespace nuros {

constexpr int kAlertWindowSeconds = 60;
constexpr unsigned kAlertCount = 5;          // Fajr, Dhuhr, Asr, Maghrib, Isha
constexpr uint8_t kAllAlerts = (1u << kAlertCount) - 1u;

struct Events {
    PrayerDate date{}, hijri{};
    time_t at[kPrayerTimeSlotCount]{};
    bool available = false;
};

struct Agenda {
    Events yesterday, today, tomorrow;
    // Uses the active TZ rule. Each date is calculated in the fixed UTC offset
    // that applies at its local noon; instants are then exact UTC values.
    void calculate(const PrayerSettings &settings, PrayerDate local);
};

struct Boundary {
    time_t at{};
    int slot = -1;
};

struct DueAlert {
    int slot = -1;      // PrayerTimeSlot index, or -1
    uint32_t key = 0;   // Monotonic ledger key for (date, slot)
    int64_t age = 0;    // Seconds since the boundary
};

// The next obligatory boundary strictly after now. Yesterday is considered
// because a high-latitude Isha can fall after midnight.
Boundary next_prayer(const Agenda &agenda, time_t now);

// The latest boundary (Fajr through Isha, including Sunrise) at or before now,
// across yesterday and today.
Boundary previous_boundary(const Agenda &agenda, time_t now);

// The slot whose window contains now (Isha continues until Fajr), or -1
// between Sunrise and Dhuhr, before the first known boundary or when today's
// schedule is unavailable.
int current_window(const Agenda &agenda, time_t now);

// Maps an obligatory PrayerTimeSlot to its alert-mask bit, or -1.
int alert_bit(int slot);

// Keys increase with date and slot, matching chronological order (a post-
// midnight Isha keeps its own date). One stored high-water mark suppresses both
// repeats and older boundaries after a restart or backward clock change.
uint32_t alert_key(const PrayerDate &date, int slot);

// The enabled obligatory boundary whose first kAlertWindowSeconds contain now.
// A boundary further in the past is stale and never becomes due.
DueAlert due_alert(const Agenda &agenda, time_t now, uint8_t mask);

}  // namespace nuros
