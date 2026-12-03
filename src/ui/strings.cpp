#include "strings.h"

#include <cstdio>

namespace nuros {
namespace {

template <class... Columns>
constexpr size_t column_count(Columns...)
{
    return sizeof...(Columns);
}

// Every message must provide exactly one entry per locale.
#define MESSAGE(key, ...) \
    static_assert(column_count(__VA_ARGS__) == kLocaleCount, "Translation row size: " #key);
#include "messages.inc"
#undef MESSAGE

const char *const messages[][kLocaleCount] = {
#define MESSAGE(key, ...) {__VA_ARGS__},
#include "messages.inc"
#undef MESSAGE
};

static_assert(sizeof(messages) / sizeof(messages[0]) == static_cast<size_t>(Text::Count),
              "One row per key");

Locale locale_of(unsigned locale)
{
    return locale < kLocaleCount ? static_cast<Locale>(locale) : Locale::English;
}

}  // namespace

const char language_names[] =
    "English\nDeutsch\nFrançais\nItaliano\nNederlands\nEspañol\nTürkçe\nالعربية\nBahasa Indonesia\n简体中文";

const char *const locale_tags[kLocaleCount] = {"en", "de", "fr", "it", "nl", "es", "tr", "ar", "id", "zh-CN"};

bool locale_rtl(unsigned locale) { return locale_of(locale) == Locale::Arabic; }

const char *tr(unsigned locale, Text key)
{
    const auto &row = messages[static_cast<unsigned>(key)];
    const char *value = row[static_cast<unsigned>(locale_of(locale))];
    return value && *value ? value : row[0];
}

void format_time(char *out, size_t size, unsigned locale, bool twelve, int minutes)
{
    if (minutes < 0 || minutes >= 24 * 60) minutes = 0;
    const int hour = minutes / 60;
    const int minute = minutes % 60;
    if (twelve) {
        snprintf(out, size, "%d:%02d %s", hour % 12 ? hour % 12 : 12, minute,
                 tr(locale, hour < 12 ? Text::AM : Text::PM));
    } else {
        snprintf(out, size, "%02d:%02d", hour, minute);
    }
}

void format_date(char *out, size_t size, unsigned locale, int year, int month, int day)
{
    switch (locale_of(locale)) {
    case Locale::ChineseSimplified: snprintf(out, size, "%d年%d月%d日", year, month, day); break;
    case Locale::English: snprintf(out, size, "%04d-%02d-%02d", year, month, day); break;
    case Locale::German:
    case Locale::Turkish: snprintf(out, size, "%02d.%02d.%04d", day, month, year); break;
    case Locale::Dutch: snprintf(out, size, "%02d-%02d-%04d", day, month, year); break;
    default: snprintf(out, size, "%02d/%02d/%04d", day, month, year); break;
    }
}

}  // namespace nuros
