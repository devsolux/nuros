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
static_assert(static_cast<int>(Text::Sunday) - static_cast<int>(Text::Monday) == 6, "Weekday keys are contiguous");
static_assert(static_cast<int>(Text::DhuHijjah) - static_cast<int>(Text::Muharram) == 11, "Month keys are contiguous");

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

void format_clock(char *out, size_t size, bool twelve, int minutes)
{
    if (minutes < 0 || minutes >= 24 * 60) minutes = 0;
    const int hour = minutes / 60;
    if (twelve) snprintf(out, size, "%d:%02d", hour % 12 ? hour % 12 : 12, minutes % 60);
    else snprintf(out, size, "%02d:%02d", hour, minutes % 60);
}

const char *period_text(unsigned locale, bool twelve, int minutes)
{
    if (!twelve) return "";
    return tr(locale, (minutes % (24 * 60)) < 12 * 60 ? Text::AM : Text::PM);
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

int weekday(int year, int month, int day)
{
    // Sakamoto's algorithm yields 0 = Sunday; convert to 0 = Monday.
    static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (month < 1 || month > 12) return 0;
    if (month < 3) year -= 1;
    const int sunday_based = (year + year / 4 - year / 100 + year / 400 + offsets[month - 1] + day) % 7;
    return (sunday_based + 6) % 7;
}

const char *weekday_name(unsigned locale, int year, int month, int day)
{
    return tr(locale, static_cast<Text>(static_cast<int>(Text::Monday) + weekday(year, month, day)));
}

void format_hijri(char *out, size_t size, unsigned locale, int year, int month, int day)
{
    if (month < 1 || month > 12) {
        snprintf(out, size, "%d/%d/%d", day, month, year);
        return;
    }
    const char *name = tr(locale, static_cast<Text>(static_cast<int>(Text::Muharram) + month - 1));
    if (locale_of(locale) == Locale::ChineseSimplified) snprintf(out, size, "%d年 %s %d日", year, name, day);
    else snprintf(out, size, "%d %s %d", day, name, year);
}

}  // namespace nuros
