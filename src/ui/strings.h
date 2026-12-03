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
void format_date(char *out, size_t size, unsigned locale, int year, int month, int day);

}  // namespace nuros
