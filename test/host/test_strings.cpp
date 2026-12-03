// Localization tables and locale-aware formatting.

#include <cstring>
#include "harness.h"
#include "ui/strings.h"

using namespace nuros;

namespace {
bool equals(const char *a, const char *b) { return std::strcmp(a, b) == 0; }
}  // namespace

TEST_CASE(every_key_has_every_locale)
{
    for (unsigned key = 0; key < static_cast<unsigned>(Text::Count); ++key) {
        for (unsigned locale = 0; locale < kLocaleCount; ++locale) {
            const char *value = tr(locale, static_cast<Text>(key));
            CHECK(value != nullptr && value[0] != 0);
        }
    }
    CHECK(equals(tr(kLocaleCount, Text::Save), "Save"));  // English fallback
    CHECK(equals(tr(static_cast<unsigned>(Locale::German), Text::Save), "Speichern"));
}

TEST_CASE(locale_metadata)
{
    CHECK(equals(locale_tags[static_cast<unsigned>(Locale::English)], "en"));
    CHECK(equals(locale_tags[static_cast<unsigned>(Locale::ChineseSimplified)], "zh-CN"));
    CHECK(locale_rtl(static_cast<unsigned>(Locale::Arabic)));
    CHECK(!locale_rtl(static_cast<unsigned>(Locale::Turkish)));
    unsigned names = 1;
    for (const char *p = language_names; *p; ++p) names += *p == '\n';
    CHECK(names == kLocaleCount);
}

TEST_CASE(time_format_24_and_12_hour)
{
    char out[32];
    const unsigned en = static_cast<unsigned>(Locale::English);
    format_time(out, sizeof(out), en, false, 0);
    CHECK(equals(out, "00:00"));
    format_time(out, sizeof(out), en, false, 23 * 60 + 59);
    CHECK(equals(out, "23:59"));
    format_time(out, sizeof(out), en, true, 0);
    CHECK(equals(out, "12:00 AM"));   // Midnight
    format_time(out, sizeof(out), en, true, 12 * 60);
    CHECK(equals(out, "12:00 PM"));   // Noon
    format_time(out, sizeof(out), en, true, 12 * 60 + 59);
    CHECK(equals(out, "12:59 PM"));
    format_time(out, sizeof(out), en, true, 13 * 60 + 5);
    CHECK(equals(out, "1:05 PM"));
    format_time(out, sizeof(out), static_cast<unsigned>(Locale::Turkish), true, 9 * 60);
    CHECK(equals(out, "9:00 ÖÖ"));
}

TEST_CASE(date_format_per_locale)
{
    char out[32];
    format_date(out, sizeof(out), static_cast<unsigned>(Locale::English), 2026, 3, 9);
    CHECK(equals(out, "2026-03-09"));
    format_date(out, sizeof(out), static_cast<unsigned>(Locale::German), 2026, 3, 9);
    CHECK(equals(out, "09.03.2026"));
    format_date(out, sizeof(out), static_cast<unsigned>(Locale::Dutch), 2026, 3, 9);
    CHECK(equals(out, "09-03-2026"));
    format_date(out, sizeof(out), static_cast<unsigned>(Locale::French), 2026, 3, 9);
    CHECK(equals(out, "09/03/2026"));
    format_date(out, sizeof(out), static_cast<unsigned>(Locale::ChineseSimplified), 2026, 3, 9);
    CHECK(equals(out, "2026年3月9日"));
}

TEST_CASE(weekday_and_clock_helpers)
{
    CHECK(weekday(2026, 12, 3) == 3);   // Thursday
    CHECK(weekday(2000, 1, 1) == 5);    // Saturday
    CHECK(weekday(2028, 2, 29) == 1);   // Tuesday
    CHECK(equals(weekday_name(static_cast<unsigned>(Locale::German), 2026, 12, 3), "Donnerstag"));

    char out[32];
    format_clock(out, sizeof(out), false, 9 * 60 + 5);
    CHECK(equals(out, "09:05"));
    format_clock(out, sizeof(out), true, 0);
    CHECK(equals(out, "12:00"));
    format_clock(out, sizeof(out), true, 13 * 60 + 52);
    CHECK(equals(out, "1:52"));
    CHECK(equals(period_text(0, false, 600), ""));
    CHECK(equals(period_text(0, true, 0), "AM"));
    CHECK(equals(period_text(0, true, 12 * 60), "PM"));
}

TEST_CASE(hijri_format)
{
    char out[64];
    format_hijri(out, sizeof(out), static_cast<unsigned>(Locale::English), 1448, 6, 12);
    CHECK(equals(out, "12 Jumada al-Akhirah 1448"));
    format_hijri(out, sizeof(out), static_cast<unsigned>(Locale::Turkish), 1447, 9, 1);
    CHECK(equals(out, "1 Ramazan 1447"));
    format_hijri(out, sizeof(out), static_cast<unsigned>(Locale::English), 1448, 13, 1);
    CHECK(equals(out, "1/13/1448"));
}
