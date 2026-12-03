# Prayer calculation

The device calculates boundaries from the configured civil date, coordinates, timezone, twilight profile, high-latitude rule, Standard or Hanafi shadow rule and per-time adjustments. Only a configured location and a valid clock can produce a schedule.

## Boundaries and windows

| Boundary | Meaning in NurOS | Window that ends there |
| --- | --- | --- |
| Fajr | Dawn boundary selected by the calculation profile | Previous night's Isha |
| Sunrise | Sun center corrected to approximately −0.833° | Fajr |
| Dhuhr | Local solar noon | Between-prayer daytime period |
| Asr | Afternoon shadow boundary | Dhuhr |
| Maghrib | Sunset or a profile-specific Maghrib boundary | Asr |
| Isha | Evening twilight angle or a fixed interval after Maghrib | Maghrib |
| Qiyam | Start of the final third of the night | Displayed as an overlapping voluntary period |

Isha remains active until the next Fajr. When Qiyam display is enabled, Qiyam is shown as an additional night marker rather than replacing or shortening Isha.

## Calculation profiles

The short names used on the device match widely recognized names from the [AlAdhan calculation method catalogue](https://api.aladhan.com/v1/methods). Angles below are solar depression angles.

| Device name | Profile | Fajr | Isha | Additional rule |
| --- | --- | ---: | ---: | --- |
| `JAFARI` | Shia Ithna-Ashari, Leva Institute, Qum | 16° | 14° | Maghrib 4° |
| `KARACHI` | University of Islamic Sciences, Karachi | 18° | 18° | — |
| `ISNA` | Islamic Society of North America | 15° | 15° | — |
| `MWL` | Muslim World League | 18° | 17° | — |
| `UMM AL-QURA` | Umm Al-Qura University, Makkah | 18.5° | — | Isha 90 min after Maghrib |
| `EGYPT` | Egyptian General Authority of Survey | 19.5° | 17.5° | — |
| `TEHRAN` | Institute of Geophysics, University of Tehran | 17.7° | 14° | Maghrib 4.5° |
| `GULF` | Gulf Region | 19.5° | — | Isha 90 min after Maghrib |
| `KUWAIT` | Kuwait | 18° | 17.5° | — |
| `QATAR` | Qatar | 18° | — | Isha 90 min after Maghrib |
| `MUIS` | Majlis Ugama Islam Singapura | 20° | 18° | — |
| `UOIF` | Union des Organisations Islamiques de France | 12° | 12° | — |
| `DİB` | Diyanet İşleri Başkanlığı, Turkey | 18° | 17° | — |
| `RUSSIA` | Spiritual Administration of Muslims of Russia | 16° | 15° | — |
| `MOONSIGHTING` | Moonsighting Committee Worldwide | seasonal | seasonal | Season- and latitude-aware safe twilight |
| `DUBAI` | Dubai | 18.2° | 18.2° | — |
| `JAKIM` | Jabatan Kemajuan Islam Malaysia | 20° | 18° | — |
| `TUNISIA` | Tunisian Ministry of Religious Affairs | 18° | 18° | — |
| `ALGERIA` | Algerian Ministry of Religious Affairs and Wakfs | 18° | 17° | — |
| `KEMENAG` | Kementerian Agama Republik Indonesia | 20° | 18° | — |
| `MOROCCO` | Morocco | 19° | 17° | — |
| `PORTUGAL` | Comunidade Islâmica de Lisboa | 18° | — | Isha 77 min after Maghrib; Maghrib +3 min |
| `JORDAN` | Jordan | 18° | 18° | Maghrib +5 min |
| `CUSTOM ANGLES` | User-defined angles | 1–30° | 1–30° | — |
| `CUSTOM INTERVAL` | User-defined Fajr and Isha interval | 1–30° | — | Isha 1–240 min after Maghrib |

The default is MWL with Standard Asr. The method table in prayer_settings.cpp contains 23 institutional or regional definitions and two custom definitions. Method IDs are persisted; the missing ID 6 is intentional. [Method table](../src/prayer/prayer_settings.cpp)

## Asr rule

NurOS supports two independent Asr choices:

- `STANDARD`: shadow factor 1, used by the Shafi, Maliki, and Hanbali schools.
- `HANAFI`: shadow factor 2, producing a later Asr start.

Changing the Asr school affects only Asr.

## Qiyam

Qiyam is calculated as the beginning of the last third of the night:

```text
night length = next Fajr - current Maghrib
Qiyam = current Maghrib + 2/3 × night length
```

The calculation deliberately uses the next day's Fajr, so the firmware calculates adjacent days together.

## High latitudes

For angle-based profiles, Fajr and Isha are limited to the selected fraction of the available night (angle divided by 60, one seventh or one half) when the requested twilight angle does not occur or would produce an extreme result. The `MOONSIGHTING` profile uses season- and latitude-aware morning and evening safe intervals, with a one-seventh night rule at very high latitudes.

At high latitudes in summer, the limited Isha can fall after local midnight. NurOS keeps such an Isha on the evening it belongs to: the Maghrib window continues past midnight, the countdown and alert use the exact instant, and the home screen shows its clock time. Fajr through Maghrib must be strictly ordered within the civil day; otherwise the schedule is unavailable.

These rules provide a stable mathematical result; local authorities may publish a different high-latitude convention. The independent minute adjustments can align the display with a trusted local timetable.

## Precision and known limits

- Results are rounded to the nearest minute.
- Dhuhr currently uses local solar noon without an automatic post-zawal delay.
- Where sunrise, sunset, Asr or an ordered day cannot be calculated, the UI shows an unavailable schedule. User offsets can also invalidate the order. The tabular Hijri date is approximate.
- Atmospheric and local-horizon conditions can shift observed sunrise and sunset.

For congregational prayer, use the local mosque's timetable and iqamah schedule as the practical reference.

## Timezone coverage

The timezone menu stores an independent, stable geographic selection. Each supported identifier maps to an explicit POSIX rule in clock.cpp. UTC, half-hour and quarter-hour offsets and Northern/Southern Hemisphere DST rules are represented. Suggest zone preselects the catalog zone whose reference city is nearest, if it lies within 100 km and no reference city with a different civil rule lies within 1.5 times that distance. The user must confirm the suggestion; without a match the user selects a zone manually. Location changes never silently replace the saved timezone. Some regions with equivalent civil rules can use a listed zone after manual confirmation.

These are contemporary recurring rules, with IANA tzdb 2026f as the reference. The small catalog omits some geographic zones and historical or politically irregular transitions. Review IANA changes before each release, append new catalog entries after a release (indices are persisted), and test gaps, folds and year boundaries. Apply a firmware update when civil rules change. Manual clock input rejects a wall minute that maps to zero or multiple UTC instants. Enter a different minute or use SNTP. The application date range is 2000–2099. [Zone catalog](../src/app/clock.cpp) · [IANA timezone releases](https://data.iana.org/time-zones/) · [Alert behavior](ARCHITECTURE.md)

For an unlisted zone choose **Custom POSIX rule** and enter its known civil rule. For example, `IST-5:30` means UTC+05:30 year-round. `CET-1CEST,M3.5.0,M10.5.0/3` means a standard offset of UTC+1 with European summer transitions. The supported syntax uses alphabetic zone abbreviations, a POSIX-signed standard offset, an optional daylight abbreviation and offset, and two explicit month-week-weekday transition specifications (M3.5.0 means the last Sunday in March). A transition may include a time of day. The firmware validates the complete bounded rule before changing the timezone. Only use a rule that represents the location's applicable civil law.
