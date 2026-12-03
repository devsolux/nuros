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

## Regional conventions

When location detection reports a country during first-run setup, the calculation method and the Asr rule follow the convention customary there, unless the user already changed them on the prayer page. In **Settings**, detection never changes them.

| Countries | Method | Asr |
| --- | --- | --- |
| AF, BD, IN, PK | University of Islamic Sciences, Karachi | Hanafi |
| AE | Dubai | Standard |
| BH, OM | Gulf region | Standard |
| CA, US | ISNA | Standard |
| DZ | Algeria | Standard |
| EG | Egyptian General Authority of Survey | Standard |
| FR | UOIF | Standard |
| ID | KEMENAG | Standard |
| IR | Tehran | Standard |
| JO | Jordan | Standard |
| KW | Kuwait | Standard |
| MA | Morocco | Standard |
| MY | JAKIM | Standard |
| PT | Portugal | Standard |
| QA | Qatar | Standard |
| RU | Russia | Standard |
| SA | Umm al-Qura | Standard |
| SG | MUIS | Standard |
| TN | Tunisia | Standard |
| TR | Diyanet | Standard |
| Others | Muslim World League | Standard |

The table is a starting point for a new device, not a ruling; local mosques may follow another convention. [Convention table](../src/prayer/prayer_settings.cpp)

## Timezone coverage

The catalog holds every geographic zone of the IANA time zone database (417 zones, plus UTC), generated by `tools/generate_zones.py` from tzdata 2026f into `src/app/zones.inc`. Each entry keeps the zone's POSIX rule, its reference city from `zone.tab` and its country code. Preferences store the zone by its IANA name, so a regenerated catalog can add zones without changing stored selections; a stored name that a later catalog no longer lists fails validation and starts setup again.

Choosing a zone:

- **Detected.** After location detection the device uses the zone the service reported if the catalog lists it (the one nearest to the position if several), otherwise the zone of the nearest reference city in the same country, otherwise the nearest one within 1,500 km. Without any match the zone stays UTC. [Location detection](SECURITY.md#location-detection)
- **Searched.** The time zone page searches city names (case-insensitive; a space matches `_`), and a two-letter query also matches the country code. Without a query it suggests the current zone, the nearest zones of the position and UTC.
- **Fallback.** UTC is the default and the result whenever nothing better is known. Location changes never silently replace a zone the user chose on the time zone page.

The rule of each zone is the TZif footer of its compiled tzdata file, the rule for the years after the last listed transition. Transition times of up to 167 hours (RFC 8536, used by Jerusalem and Gaza) are supported. Zones whose compiled transitions in the five years after the release year differ from that rule are marked irregular; the time zone row then warns that the rule may be inaccurate (currently America/Havana). Zones whose rules need negative transition times cannot be applied by the C library: America/Nuuk and America/Scoresbysund (and the link America/Godthab) are omitted, and a detected position there falls back to UTC instead of a neighbour's rule. Numeric abbreviations such as `<+03>` are renamed to `LST`/`LDT` because the C library accepts only alphabetic names; the abbreviation is not shown.

Review IANA changes before each release, regenerate the catalog with `python3 tools/generate_zones.py` on a system whose zoneinfo has the new release (or with `--zoneinfo`), and test gaps, folds and year boundaries. Apply a firmware update when civil rules change. Manual clock input rejects a wall minute that maps to zero or multiple UTC instants. Enter a different minute or use SNTP. The application date range is 2000–2099. [Zone catalog](../src/app/zones.inc) · [IANA timezone releases](https://data.iana.org/time-zones/) · [Alert behavior](ARCHITECTURE.md)

For an unlisted zone choose **Custom POSIX rule** and enter its known civil rule. For example, `IST-5:30` means UTC+05:30 year-round. `CET-1CEST,M3.5.0,M10.5.0/3` means a standard offset of UTC+1 with European summer transitions. The supported syntax uses alphabetic zone abbreviations, a POSIX-signed standard offset, an optional daylight abbreviation and offset, and two explicit month-week-weekday transition specifications (M3.5.0 means the last Sunday in March). A transition may include a time of day. The firmware validates the complete bounded rule before changing the timezone. Only use a rule that represents the location's applicable civil law.
