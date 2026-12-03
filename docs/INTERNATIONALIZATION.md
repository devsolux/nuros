# Internationalization

NurOS ships ten UI locales. The stored locale ID is the `Locale` enumeration value. [Locale table](../src/app/locale.h)

| ID | Tag | Language | Date format | Direction |
| --- | --- | --- | --- | --- |
| 0 | en | English (default and fallback) | 2026-03-09 | LTR |
| 1 | de | German | 09.03.2026 | LTR |
| 2 | fr | French | 09/03/2026 | LTR |
| 3 | it | Italian | 09/03/2026 | LTR |
| 4 | nl | Dutch | 09-03-2026 | LTR |
| 5 | es | Spanish | 09/03/2026 | LTR |
| 6 | tr | Turkish | 09.03.2026 | LTR |
| 7 | ar | Arabic | 09/03/2026 | RTL |
| 8 | id | Indonesian | 09/03/2026 | LTR |
| 9 | zh-CN | Simplified Chinese | 2026年3月9日 | LTR |

## Resources

Each `MESSAGE(key, ...)` row in `messages.inc` defines one semantic key and exactly ten translations in locale order. A compile-time check rejects a row with a different column count. An empty entry falls back to English. Application logic refers only to keys; formatting of times and dates lives in `strings.cpp`. [Translations](../src/ui/messages.inc) · [Formatting](../src/ui/strings.cpp)

Times use the 24-hour clock by default. The 12-hour option shows 12:xx AM for midnight and 12:xx PM for noon, with localized AM/PM markers. Method abbreviations, IANA zone names, Wi-Fi names, numeric input syntax and SI units keep their interoperable forms. Manual date entry uses the labeled year-month-day format in every locale.

## Runtime behavior

Choosing a language in Settings rebuilds the visible screen immediately as a preview. Save persists it; Discard restores the saved language. Arabic switches the base direction to right-to-left and uses LVGL's bidirectional text and Arabic shaping (`CONFIG_LV_USE_BIDI`, `CONFIG_LV_USE_ARABIC_PERSIAN_CHARS`).

## Fonts

Three generated 4 bpp fonts are embedded:

| Font | Size | Use | Glyphs |
| --- | --- | --- | --- |
| `nuros_font_20` | 20 px | Body text | Roboto (Basic Latin, Latin-1 Supplement, Latin Extended-A incl. Turkish İ/ı, typographic quotes, bullet), Noto Sans Arabic (Arabic and presentation forms), Noto Sans SC (only Han characters used in translations) |
| `nuros_font_28` | 28 px | Headings, prayer names and times | Same set as above |
| `nuros_clock_96` | 96 px | Home clock | Roboto digits, colon, hyphen, space |

LVGL's built-in Montserrat 20 and 28 serve as fallbacks for widget symbols (arrows, Wi-Fi, gear). The generated fonts reserve vertical room for rare stacked Arabic marks; the UI uses tighter line heights (30 px and 42 px) that still fit regular Arabic, accented Latin and Han glyphs. All essential text is available offline without SD or network. Network names entered by the user may contain characters outside the subset. [Font sources, licenses and regeneration](../assets/fonts/README.md)

`tools/check_font_coverage.py` lists any character in the translations that the embedded fonts lack. New Han characters require regenerating the fonts.

## Right-to-left layout

Arabic sets the screen base direction to right-to-left, so flex rows (status bar, menus, the prayer grid, buttons) mirror automatically. Times, dates and countdowns are rendered in separate left-to-right labels, because LVGL's bidirectional algorithm misorders digits and separators inside mixed Arabic labels. The weekday, Gregorian date, Hijri date and Qiyam time are therefore separate labels.

## Adding a locale

1. Append the locale to `Locale` (never reorder), its tag to `locale_tags` and its native name to `language_names`.
2. Add a column to every row of `messages.inc`.
3. Choose its date format in `format_date`, its Hijri format in `format_hijri` and its direction in `locale_rtl`.
4. Regenerate the font if the script needs new glyphs, and run the font coverage check and host tests.

Weekday and Hijri month names are translated for every locale. The host UI preview renders English, German, Turkish, Arabic, Indonesian and Chinese layouts. Native-speaker review of all translations and inspection on the physical panel are still outstanding.
