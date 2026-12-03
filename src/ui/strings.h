#pragma once

// Semantic translation keys and locale-aware formatting. Independent of LVGL.

#include <cstddef>
#include "app/locale.h"

namespace nuros {

enum class Text {
#define MESSAGE(key, ...) key,
#include "messages.inc"
#undef MESSAGE
    Count
};

// Returns the translation, falling back to English for a missing entry or an
// out-of-range locale.
const char *tr(unsigned locale, Text key);

// Newline-separated native language names in Locale order (LVGL dropdown).
extern const char language_names[];
// BCP 47 language tags in Locale order.
extern const char *const locale_tags[kLocaleCount];
bool locale_rtl(unsigned locale);

// minutes is the local minute of day (0-1439). The 12-hour format maps 00:xx
// to 12:xx AM and 12:xx to 12:xx PM.
void format_time(char *out, size_t size, unsigned locale, bool twelve, int minutes);
// Digits only ("13:05" or "1:05"); pair with period_text() for the 12-hour clock.
void format_clock(char *out, size_t size, bool twelve, int minutes);
// Localized AM/PM marker for the 12-hour clock, or "" for the 24-hour clock.
const char *period_text(unsigned locale, bool twelve, int minutes);
void format_date(char *out, size_t size, unsigned locale, int year, int month, int day);
// Localized weekday name for a Gregorian date.
const char *weekday_name(unsigned locale, int year, int month, int day);
// Tabular Hijri date with the localized month name, e.g. "12 Jumada al-Akhirah 1448".
void format_hijri(char *out, size_t size, unsigned locale, int year, int month, int day);
// ISO weekday for a Gregorian date: 0 = Monday ... 6 = Sunday.
int weekday(int year, int month, int day);

}  // namespace nuros
