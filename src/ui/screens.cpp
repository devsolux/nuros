#include "screens.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "app/clock.h"
#include "app/controller.h"
#include "board/display.h"
#include "lvgl.h"
#include "strings.h"

LV_FONT_DECLARE(nuros_font);

namespace nuros {
namespace {

// ---------------------------------------------------------------------------
// Theme: one place for colors, spacing and fonts.
// ---------------------------------------------------------------------------
constexpr uint32_t kColorPrimary = 0x195d55;
constexpr uint32_t kColorBackground = 0xf4f3ec;
constexpr uint32_t kColorHighlight = 0xd5ebe4;
constexpr uint32_t kColorMuted = 0x5b6b68;
constexpr uint32_t kRefreshMs = 250;
constexpr unsigned kDimmedBrightness = 10;
constexpr int kKeyboardHeight = 182;

lv_font_t font;  // Embedded multilingual subset with LVGL symbol fallback
lv_style_t style_screen, style_button, style_card, style_highlight;

// Large digit fonts come from LVGL's built-in Montserrat set (ASCII only).
const lv_font_t *clock_font()
{
#if LV_FONT_MONTSERRAT_48
    return &lv_font_montserrat_48;
#else
    return &font;
#endif
}

const lv_font_t *countdown_font()
{
#if LV_FONT_MONTSERRAT_28
    return &lv_font_montserrat_28;
#else
    return &font;
#endif
}

void init_theme()
{
    font = nuros_font;
    font.fallback = LV_FONT_DEFAULT;

    lv_style_init(&style_screen);
    lv_style_set_bg_color(&style_screen, lv_color_hex(kColorBackground));
    lv_style_set_text_font(&style_screen, &font);
    lv_style_set_pad_all(&style_screen, 10);
    lv_style_set_pad_row(&style_screen, 4);

    lv_style_init(&style_button);
    lv_style_set_bg_color(&style_button, lv_color_hex(kColorPrimary));
    lv_style_set_text_color(&style_button, lv_color_white());
    lv_style_set_radius(&style_button, 8);

    lv_style_init(&style_card);
    lv_style_set_bg_color(&style_card, lv_color_white());
    lv_style_set_border_width(&style_card, 0);
    lv_style_set_radius(&style_card, 10);
    lv_style_set_pad_all(&style_card, 8);

    lv_style_init(&style_highlight);
    lv_style_set_bg_color(&style_highlight, lv_color_hex(kColorHighlight));
    lv_style_set_bg_opa(&style_highlight, LV_OPA_COVER);
}

// ---------------------------------------------------------------------------
// Shell state. Only this task touches LVGL objects.
// ---------------------------------------------------------------------------
enum class Page { Home, Settings, Location, Prayer, Display, Audio, Wifi, Reset };
Page page;
Snapshot state{};
Command draft{};  // Settings being edited; committed only by Save
bool initialized, pending, location_confirmed;
unsigned sent_at, brightness;
Text message = Text::Count;
lv_obj_t *screen, *bar, *body, *status, *keyboard, *heading, *notice, *wake_shield;

struct Fields {
    lv_obj_t *lat, *lon, *zone, *rule_text, *manual, *date, *time, *period;
    lv_obj_t *method, *asr, *rule, *fajr, *isha, *interval, *offset[kPrayerAdjustmentCount], *qiyam;
    lv_obj_t *format, *bright, *idle, *wifi, *ssid, *pass;
    lv_obj_t *muted, *volume, *stream, *download, *alert[kAlertCount];
    lv_obj_t *media_status;
} f{};

const Text slots[kPrayerTimeSlotCount] = {Text::Fajr, Text::Sunrise, Text::Dhuhr, Text::Asr,
                                          Text::Maghrib, Text::Isha, Text::Qiyam};

const char *t(Text key) { return tr(draft.prefs.locale, key); }
void show(Page next);

// ---------------------------------------------------------------------------
// Widget helpers
// ---------------------------------------------------------------------------
void set_text(lv_obj_t *label, const char *value)
{
    if (strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}

void feedback(Text value)
{
    message = value;
    if (!status) return;
    lv_label_set_text(status, value == Text::Count ? "" : t(value));
    if (value == Text::Count) lv_obj_add_flag(status, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(status, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t *label(lv_obj_t *parent, const char *value)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, value);
    if (parent == body) lv_obj_set_width(obj, lv_pct(100));
    return obj;
}

void button(lv_obj_t *parent, Text key, lv_event_cb_t action, intptr_t argument = 0)
{
    lv_obj_t *obj = lv_button_create(parent);
    lv_obj_add_style(obj, &style_button, LV_PART_MAIN);
    if (parent == body) lv_obj_set_width(obj, lv_pct(100));
    label(obj, t(key));
    lv_obj_add_event_cb(obj, action, LV_EVENT_CLICKED, reinterpret_cast<void *>(argument));
}

lv_obj_t *choice(Text key, const char *items, unsigned selected)
{
    label(body, t(key));
    lv_obj_t *obj = lv_dropdown_create(body);
    lv_dropdown_set_options(obj, items);
    lv_dropdown_set_selected(obj, selected);
    lv_obj_set_width(obj, lv_pct(100));
    lv_obj_set_style_text_font(lv_dropdown_get_list(obj), &font, 0);
    return obj;
}

lv_obj_t *toggle(Text key, bool on)
{
    lv_obj_t *obj = lv_checkbox_create(body);
    lv_checkbox_set_text(obj, t(key));
    lv_obj_set_style_pad_ver(obj, 5, 0);
    if (on) lv_obj_add_state(obj, LV_STATE_CHECKED);
    return obj;
}

bool checked(lv_obj_t *obj) { return lv_obj_has_state(obj, LV_STATE_CHECKED); }

void begin_edit(lv_event_t *event)
{
    lv_obj_t *field = lv_event_get_target_obj(event);
    const bool numeric = lv_event_get_user_data(event) != nullptr;
    lv_keyboard_set_mode(keyboard, numeric ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(keyboard, field);
    lv_obj_remove_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_scroll_to_view(field, LV_ANIM_OFF);
}

lv_obj_t *entry(const char *caption, const char *initial, unsigned max, bool numeric = true)
{
    label(body, caption);
    lv_obj_t *field = lv_textarea_create(body);
    lv_textarea_set_one_line(field, true);
    lv_textarea_set_max_length(field, max);
    lv_textarea_set_text(field, initial);
    lv_obj_set_width(field, lv_pct(100));
    lv_obj_add_event_cb(field, begin_edit, LV_EVENT_CLICKED, reinterpret_cast<void *>(intptr_t(numeric)));
    return field;
}

lv_obj_t *integer_entry(Text key, int value)
{
    char buffer[12];
    snprintf(buffer, sizeof(buffer), "%d", value);
    return entry(t(key), buffer, 5);
}

bool number(lv_obj_t *field, double low, double high, double &out)
{
    const char *s = lv_textarea_get_text(field);
    char *end = nullptr;
    errno = 0;
    const double v = strtod(s, &end);
    if (errno || end == s || *end || !std::isfinite(v) || v < low || v > high) return false;
    out = v;
    return true;
}

template <class T>
bool integer(lv_obj_t *field, int low, int high, T &out)
{
    double v = 0;
    if (!number(field, low, high, v) || std::trunc(v) != v) return false;
    out = static_cast<T>(v);
    return true;
}

const char *time_source_text(TimeSource source)
{
    switch (source) {
    case TimeSource::Manual: return t(Text::TimeManual);
    case TimeSource::Network: return t(Text::TimeNetwork);
    case TimeSource::Retained: return t(Text::TimeRetained);
    case TimeSource::None: break;
    }
    return t(Text::NeedClock);
}

// ---------------------------------------------------------------------------
// Draft lifecycle and commands
// ---------------------------------------------------------------------------
void edit()
{
    draft = {};
    draft.prefs = state.prefs;
    location_confirmed = state.prefs.configured;
    message = state.storage_error ? Text::StorageError : Text::Count;
}

bool send(Request request)
{
    if (pending) return false;
    draft.request = request;
    Command action{};
    action.request = request;
    if (!controller_send(request == Request::Save ? draft : action)) {
        feedback(Text::Failed);
        return false;
    }
    pending = true;
    sent_at = state.completed;
    lv_obj_add_state(body, LV_STATE_DISABLED);
    return true;
}

void media_action(lv_event_t *event)
{
    send(static_cast<Request>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
}

void open_page(lv_event_t *event)
{
    if (pending) return;
    if (page == Page::Home) edit();
    message = Text::Count;
    show(static_cast<Page>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
}

void nav(lv_obj_t *parent, Text key, Page target)
{
    button(parent, key, open_page, static_cast<intptr_t>(target));
}

void discard(lv_event_t *)
{
    if (pending) return;
    edit();
    show(state.prefs.configured ? Page::Home : Page::Settings);
}

bool read_manual()
{
    draft.manual = checked(f.manual);
    if (!draft.manual) return true;
    int y = 0, m = 0, d = 0, h = 0, min = 0;
    char extra = 0;
    if (sscanf(lv_textarea_get_text(f.date), "%4d-%2d-%2d%c", &y, &m, &d, &extra) != 3 ||
        sscanf(lv_textarea_get_text(f.time), "%2d:%2d%c", &h, &min, &extra) != 2 ||
        y < kMinimumYear || y > kMaximumYear || m < 1 || m > 12 || d < 1 || d > 31 || min < 0 || min > 59) {
        return false;
    }
    if (draft.prefs.twelve_hour) {
        if (h < 1 || h > 12) return false;
        h = h % 12 + 12 * int(lv_dropdown_get_selected(f.period));
    }
    draft.manual_date = {uint16_t(y), uint8_t(m), uint8_t(d)};
    draft.hour = h;
    draft.minute = min;
    return h >= 0 && h < 24 && prayer_date_valid(draft.manual_date);
}

// Copies the visible page into the draft. Returns false for invalid input.
bool collect()
{
    auto &p = draft.prefs;
    auto &prayer = p.prayer;
    switch (page) {
    case Page::Location:
        if (!number(f.lat, -90, 90, prayer.latitude) || !number(f.lon, -180, 180, prayer.longitude) ||
            !lv_dropdown_get_selected(f.zone) || !read_manual()) {
            return false;
        }
        p.zone = uint8_t(lv_dropdown_get_selected(f.zone) - 1);
        if (p.zone == zone_count) {
            const char *rule = lv_textarea_get_text(f.rule_text);
            if (strlen(rule) >= sizeof(p.zone_rule) || !valid_zone_rule(rule, sizeof(p.zone_rule))) return false;
            p.zone = custom_zone;
            snprintf(p.zone_rule, sizeof(p.zone_rule), "%s", rule);
        } else {
            memset(p.zone_rule, 0, sizeof(p.zone_rule));
        }
        location_confirmed = true;
        break;
    case Page::Prayer: {
        const auto *method = prayer_method_at(lv_dropdown_get_selected(f.method));
        if (!method) return false;
        prayer.calculation_method = method->id;
        prayer.asr_school = checked(f.asr) ? AsrSchool::Hanafi : AsrSchool::Standard;
        prayer.high_latitude_rule = static_cast<HighLatitudeRule>(lv_dropdown_get_selected(f.rule));
        p.qiyam = checked(f.qiyam);
        if (!integer(f.fajr, kMinimumTwilightAngleTenths, kMaximumTwilightAngleTenths, prayer.custom_fajr_angle_tenths) ||
            !integer(f.isha, kMinimumTwilightAngleTenths, kMaximumTwilightAngleTenths, prayer.custom_isha_angle_tenths) ||
            !integer(f.interval, kMinimumIshaIntervalMinutes, kMaximumIshaIntervalMinutes,
                     prayer.custom_isha_interval_minutes)) {
            return false;
        }
        for (unsigned i = 0; i < kPrayerAdjustmentCount; ++i) {
            if (!integer(f.offset[i], -kMaximumAdjustmentMinutes, kMaximumAdjustmentMinutes, prayer.adjustments[i])) {
                return false;
            }
        }
        break;
    }
    case Page::Display:
        p.twelve_hour = checked(f.format);
        if (!integer(f.bright, kMinimumBrightness, 100, p.brightness) ||
            !integer(f.idle, 0, kMaximumIdleMinutes, p.idle_minutes)) {
            return false;
        }
        break;
    case Page::Audio:
        p.alerts = 0;
        for (unsigned i = 0; i < kAlertCount; ++i) {
            if (checked(f.alert[i])) p.alerts |= uint8_t(1u << i);
        }
#ifdef NUROS_BOARD_AUDIO
        p.muted = checked(f.muted);
        p.streaming = checked(f.stream);
        p.downloads = checked(f.download);
        if (!integer(f.volume, 0, 100, p.volume)) return false;
#endif
        break;
    case Page::Wifi: {
        p.wifi = checked(f.wifi);
        const char *ssid = lv_textarea_get_text(f.ssid);
        const char *password = lv_textarea_get_text(f.pass);
        if (strlen(ssid) > 32 || strlen(password) > 63 || (p.wifi && password[0] && strlen(password) < 8)) {
            return false;
        }
        snprintf(draft.credentials.ssid, sizeof(draft.credentials.ssid), "%s", ssid);
        snprintf(draft.credentials.password, sizeof(draft.credentials.password), "%s", password);
        break;
    }
    default: break;
    }
    return true;
}

void back(lv_event_t *)
{
    if (pending) return;
    if (!collect()) {
        feedback(Text::Invalid);
        return;
    }
    message = Text::Count;
    show(Page::Settings);
}

// ---------------------------------------------------------------------------
// Settings pages
// ---------------------------------------------------------------------------
void settings_page()
{
    auto *language = choice(Text::Language, language_names, draft.prefs.locale);
    lv_obj_add_event_cb(language, [](lv_event_t *e) {
        draft.prefs.locale = uint8_t(lv_dropdown_get_selected(lv_event_get_target_obj(e)));
        show(Page::Settings);  // Rebuild immediately in the previewed language.
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    nav(body, Text::Location, Page::Location);
    nav(body, Text::PrayerSettings, Page::Prayer);
    nav(body, Text::Display, Page::Display);
    nav(body, Text::Wifi, Page::Wifi);
    nav(body, Text::Audio, Page::Audio);
    button(body, Text::Save, [](lv_event_t *) {
        if (!location_confirmed) {
            message = Text::ChooseZone;
            show(Page::Location);
            return;
        }
        draft.prefs.configured = 1;
        send(Request::Save);
    });
    button(body, Text::Cancel, discard);
    nav(body, Text::Reset, Page::Reset);
}

void location_page()
{
    char s[96]{};
    if (location_confirmed) snprintf(s, sizeof(s), "%.5f", draft.prefs.prayer.latitude);
    f.lat = entry(t(Text::Latitude), s, 12);
    if (location_confirmed) snprintf(s, sizeof(s), "%.5f", draft.prefs.prayer.longitude);
    f.lon = entry(t(Text::Longitude), s, 12);

    static char options[2048];
    snprintf(options, sizeof(options), "%s", t(Text::ChooseZone));
    for (unsigned i = 0; i < zone_count; ++i) {
        const size_t used = strlen(options);
        snprintf(options + used, sizeof(options) - used, "\n%s", zones[i].name);
    }
    const size_t used = strlen(options);
    snprintf(options + used, sizeof(options) - used, "\n%s", t(Text::CustomZone));
    const unsigned selected = draft.prefs.zone == custom_zone ? zone_count : draft.prefs.zone;
    f.zone = choice(Text::Zone, options, location_confirmed ? selected + 1 : 0);
    // A suggestion only preselects the dropdown; the user confirms with Save.
    button(body, Text::Suggest, [](lv_event_t *) {
        double lat = 0, lon = 0;
        int index = -1;
        if (number(f.lat, -90, 90, lat) && number(f.lon, -180, 180, lon)) index = suggested_zone(lat, lon);
        if (index >= 0) {
            lv_dropdown_set_selected(f.zone, unsigned(index) + 1);
            feedback(Text::Count);
        } else {
            feedback(Text::ChooseZone);
        }
    });
    f.rule_text = entry(t(Text::CustomZone), draft.prefs.zone == custom_zone ? draft.prefs.zone_rule : "",
                        sizeof(draft.prefs.zone_rule) - 1, false);
    lv_textarea_set_placeholder_text(f.rule_text, "CET-1CEST,M3.5.0,M10.5.0/3");

    label(body, time_source_text(state.time_source));
    f.manual = toggle(Text::Manual, draft.manual);
    const PrayerDate date = draft.manual ? draft.manual_date : state.date;
    s[0] = 0;
    if (prayer_date_valid(date)) snprintf(s, sizeof(s), "%04u-%02u-%02u", date.year, date.month, date.day);
    f.date = entry(t(Text::Date), s, 10, false);
    const int h = draft.manual ? draft.hour : state.minute / 60;
    const int m = draft.manual ? draft.minute : state.minute % 60;
    snprintf(s, sizeof(s), "%02d:%02d", draft.prefs.twelve_hour ? (h % 12 ? h % 12 : 12) : h, m);
    f.time = entry(t(Text::Time), s, 5, false);
    if (draft.prefs.twelve_hour) {
        snprintf(s, sizeof(s), "%s\n%s", t(Text::AM), t(Text::PM));
        f.period = choice(Text::Time, s, h >= 12);
    }
}

void prayer_page()
{
    static char options[512];
    options[0] = 0;
    unsigned selected = 0;
    const auto &p = draft.prefs.prayer;
    for (size_t i = 0; i < prayer_method_count(); ++i) {
        const auto *method = prayer_method_at(i);
        if (method->id == p.calculation_method) selected = unsigned(i);
        const char *name = method->id == kCalculationMethodCustomAngles     ? t(Text::CustomAngles)
                           : method->id == kCalculationMethodCustomInterval ? t(Text::CustomInterval)
                                                                            : method->short_name;
        const size_t used = strlen(options);
        snprintf(options + used, sizeof(options) - used, "%s%s", i ? "\n" : "", name);
    }
    f.method = choice(Text::Method, options, selected);
    f.asr = toggle(Text::Hanafi, p.asr_school == AsrSchool::Hanafi);
    snprintf(options, sizeof(options), "%s\n%s\n%s", t(Text::Angle), t(Text::Seventh), t(Text::Half));
    f.rule = choice(Text::HighLat, options, static_cast<unsigned>(p.high_latitude_rule));
    label(body, t(Text::Angles));
    f.fajr = integer_entry(Text::Fajr, p.custom_fajr_angle_tenths);
    f.isha = integer_entry(Text::Isha, p.custom_isha_angle_tenths);
    f.interval = integer_entry(Text::Interval, p.custom_isha_interval_minutes);
    label(body, t(Text::Offsets));
    for (unsigned i = 0; i < kPrayerAdjustmentCount; ++i) f.offset[i] = integer_entry(slots[i], p.adjustments[i]);
    f.qiyam = toggle(Text::Qiyam, draft.prefs.qiyam);
}

void display_page()
{
    f.format = toggle(Text::Format, draft.prefs.twelve_hour);
    f.bright = integer_entry(Text::Brightness, draft.prefs.brightness);
    f.idle = integer_entry(Text::Idle, draft.prefs.idle_minutes);
}

void wifi_page()
{
    label(body, t(state.online ? Text::Online : Text::Offline));
    label(body, time_source_text(state.time_source));
    f.wifi = toggle(Text::Wifi, draft.prefs.wifi);
    f.ssid = entry(t(Text::SSID), draft.credentials.ssid, 32, false);
    f.pass = entry(t(Text::Password), draft.credentials.password, 63, false);
    lv_textarea_set_password_mode(f.pass, true);
    lv_textarea_set_password_show_time(f.pass, 0);
}

void media_refresh()
{
    const Text names[] = {Text::Audio, Text::NoCard, Text::Ready, Text::Playing,
                          Text::Downloading, Text::Failed, Text::NoSource};
    char s[240];
    snprintf(s, sizeof(s), "%s\n%s  %llu / %llu MiB", t(names[unsigned(state.media.state)]), t(Text::Free),
             (unsigned long long)(state.media.free >> 20), (unsigned long long)(state.media.total >> 20));
#ifdef NUROS_BOARD_AUDIO
    if (CONFIG_NUROS_ADHAN_URL[0] == 0) {
        const size_t used = strlen(s);
        snprintf(s + used, sizeof(s) - used, "\n%s", t(Text::NoSource));
    }
#endif
    set_text(f.media_status, s);
}

void audio_page()
{
    f.media_status = label(body, "");
    button(body, Text::Rescan, media_action, int(Request::Rescan));
    label(body, t(Text::Alerts));
    for (unsigned i = 0; i < kAlertCount; ++i) {
        const int slot = i ? int(i) + 1 : 0;  // Skip Sunrise
        f.alert[i] = toggle(slots[slot], draft.prefs.alerts & (1u << i));
    }
#ifdef NUROS_BOARD_AUDIO
    f.muted = toggle(Text::Mute, draft.prefs.muted);
    f.volume = integer_entry(Text::Volume, draft.prefs.volume);
    f.stream = toggle(Text::Streaming, draft.prefs.streaming);
    f.download = toggle(Text::Downloads, draft.prefs.downloads);
    if (state.prefs.downloads) button(body, Text::Download, media_action, int(Request::Download));
    button(body, Text::Stop, media_action, int(Request::Stop));
#endif
    media_refresh();
}

void reset_page()
{
    label(body, t(Text::Confirm));
    button(body, Text::Reset, [](lv_event_t *) { send(Request::Reset); });
    nav(body, Text::Cancel, Page::Settings);
}

// ---------------------------------------------------------------------------
// Prayer widget (home module)
// ---------------------------------------------------------------------------
struct PrayerWidget {
    lv_obj_t *clock, *period, *date, *next, *countdown, *window;
    lv_obj_t *rows[kPrayerTimeSlotCount], *names[kPrayerTimeSlotCount], *times[kPrayerTimeSlotCount];
} home{};

lv_obj_t *card(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_add_style(obj, &style_card, LV_PART_MAIN);
    lv_obj_set_size(obj, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

lv_obj_t *row(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_set_size(obj, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_hor(obj, 6, 0);
    lv_obj_set_style_pad_ver(obj, 2, 0);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

void prayer_mount()
{
    home = {};
    lv_obj_t *top = card(body);
    lv_obj_t *clock_row = row(top);
    lv_obj_set_flex_align(clock_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(clock_row, 8, 0);
    home.clock = lv_label_create(clock_row);
    lv_obj_set_style_text_font(home.clock, clock_font(), 0);
    home.period = lv_label_create(clock_row);
    home.date = lv_label_create(top);
    lv_obj_set_style_text_color(home.date, lv_color_hex(kColorMuted), 0);

    lv_obj_t *next = card(body);
    home.next = lv_label_create(next);
    home.countdown = lv_label_create(next);
    lv_obj_set_style_text_font(home.countdown, countdown_font(), 0);
    lv_obj_set_style_text_color(home.countdown, lv_color_hex(kColorPrimary), 0);
    home.window = lv_label_create(next);
    lv_obj_set_style_text_color(home.window, lv_color_hex(kColorMuted), 0);

    lv_obj_t *table = card(body);
    lv_obj_set_style_pad_row(table, 0, 0);
    for (unsigned i = 0; i < kPrayerTimeSlotCount; ++i) {
        home.rows[i] = row(table);
        home.names[i] = lv_label_create(home.rows[i]);
        home.times[i] = lv_label_create(home.rows[i]);
    }
}

void prayer_refresh()
{
    const unsigned locale = state.prefs.locale;
    const bool twelve = state.prefs.twelve_hour;
    char text[160];

    if (!state.clock_ok) {
        set_text(home.clock, "--:--");
        set_text(home.period, "");
        set_text(home.date, tr(locale, Text::NeedClock));
    } else {
        const int hour = state.minute / 60;
        snprintf(text, sizeof(text), twelve ? "%d:%02d" : "%02d:%02d",
                 twelve ? (hour % 12 ? hour % 12 : 12) : hour, state.minute % 60);
        set_text(home.clock, text);
        set_text(home.period, twelve ? tr(locale, hour < 12 ? Text::AM : Text::PM) : "");
        char date[48];
        format_date(date, sizeof(date), locale, state.date.year, state.date.month, state.date.day);
        if (state.schedule_ok) {
            char hijri[48];
            format_date(hijri, sizeof(hijri), locale, state.hijri.year, state.hijri.month, state.hijri.day);
            snprintf(text, sizeof(text), "%s    %s %s", date, tr(locale, Text::Hijri), hijri);
            set_text(home.date, text);
        } else {
            set_text(home.date, date);
        }
    }

    if (state.schedule_ok && state.next_slot >= 0) {
        snprintf(text, sizeof(text), "%s: %s", tr(locale, Text::Next), tr(locale, slots[state.next_slot]));
        set_text(home.next, text);
        const long long r = state.remaining;
        snprintf(text, sizeof(text), "%02lld:%02lld:%02lld", r / 3600, (r / 60) % 60, r % 60);
        set_text(home.countdown, text);
    } else {
        set_text(home.next, state.clock_ok ? tr(locale, Text::Unavailable) : "");
        set_text(home.countdown, "");
    }

    text[0] = 0;
    if (state.schedule_ok && state.window >= 0) {
        const bool qiyam = state.qiyam_active && state.prefs.qiyam;
        snprintf(text, sizeof(text), "%s: %s%s%s", tr(locale, Text::Now), tr(locale, slots[state.window]),
                 qiyam ? "  /  " : "", qiyam ? tr(locale, Text::Qiyam) : "");
    }
    set_text(home.window, text);

    for (unsigned i = 0; i < kPrayerTimeSlotCount; ++i) {
        const bool visible = state.schedule_ok && (i != unsigned(PrayerTimeSlot::Qiyam) || state.prefs.qiyam);
        if (!visible) {
            lv_obj_add_flag(home.rows[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(home.rows[i], LV_OBJ_FLAG_HIDDEN);
        format_time(text, sizeof(text), locale, twelve, state.times[i]);
        set_text(home.names[i], tr(locale, slots[i]));
        set_text(home.times[i], text);
        if (int(i) == state.next_slot) lv_obj_add_style(home.rows[i], &style_highlight, LV_PART_MAIN);
        else lv_obj_remove_style(home.rows[i], &style_highlight, LV_PART_MAIN);
    }
}

// Widget registry. A module mounts children under the shell's body container
// and refreshes them from the latest snapshot. LVGL deletes the subtree on
// navigation, so a module must not keep non-LVGL resources across screens.
struct Widget {
    Text title;
    void (*mount)();
    void (*refresh)();
};
constexpr Widget widgets[] = {{Text::Prayers, prayer_mount, prayer_refresh}};
constexpr unsigned active_widget = 0;

// ---------------------------------------------------------------------------
// Shell
// ---------------------------------------------------------------------------
void close_keyboard(lv_event_t *)
{
    lv_keyboard_set_textarea(keyboard, nullptr);
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
}

void show(Page next)
{
    page = next;
    lv_obj_t *previous = screen;
    screen = lv_obj_create(nullptr);
    f = {};
    lv_obj_add_style(screen, &style_screen, LV_PART_MAIN);
    lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_base_dir(screen, locale_rtl(draft.prefs.locale) ? LV_BASE_DIR_RTL : LV_BASE_DIR_LTR, 0);

    bar = lv_obj_create(screen);
    lv_obj_set_size(bar, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(bar, 5, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    const Text titles[] = {widgets[active_widget].title, state.prefs.configured ? Text::Settings : Text::Setup,
                           Text::Location, Text::PrayerSettings, Text::Display, Text::Audio, Text::Wifi, Text::Reset};
    heading = label(bar, t(titles[int(page)]));
    lv_obj_set_flex_grow(heading, 1);
    if (page == Page::Home) nav(bar, Text::Settings, Page::Settings);
    else if (page != Page::Settings) button(bar, Text::Back, back);
    else if (state.prefs.configured) button(bar, Text::Cancel, discard);

    status = label(screen, "");
    lv_obj_set_width(status, lv_pct(100));
    feedback(message);

    body = lv_obj_create(screen);
    lv_obj_set_width(body, lv_pct(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, 5, 0);
    if (page == Page::Home) {
        lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(body, 0, 0);
        lv_obj_set_style_pad_all(body, 0, 0);
    }

    keyboard = lv_keyboard_create(screen);
    lv_obj_set_size(keyboard, lv_pct(100), kKeyboardHeight);
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(keyboard, close_keyboard, LV_EVENT_READY, nullptr);
    lv_obj_add_event_cb(keyboard, close_keyboard, LV_EVENT_CANCEL, nullptr);

    switch (page) {
    case Page::Home:
        widgets[active_widget].mount();
        widgets[active_widget].refresh();
        break;
    case Page::Settings: settings_page(); break;
    case Page::Location: location_page(); break;
    case Page::Prayer: prayer_page(); break;
    case Page::Display: display_page(); break;
    case Page::Wifi: wifi_page(); break;
    case Page::Audio: audio_page(); break;
    case Page::Reset: reset_page(); break;
    }
    if (page != Page::Home && page != Page::Settings && page != Page::Reset) {
        button(body, Text::Back, back);
        button(body, Text::Cancel, discard);
    }
    lv_screen_load(screen);
    // Deferred deletion: the triggering event is still being dispatched.
    if (previous) lv_obj_delete_async(previous);
}

// While the backlight is dimmed, a transparent layer absorbs the waking tap so
// that it cannot activate the control underneath.
void update_backlight()
{
    unsigned level = state.prefs.brightness;
    const bool idle = state.alert < 0 && state.prefs.idle_minutes &&
                      lv_display_get_inactive_time(nullptr) > state.prefs.idle_minutes * 60000u;
    if (idle) level = std::min(level, kDimmedBrightness);
    if (level != brightness) {
        board_brightness(level);
        brightness = level;
    }
    if (idle && !wake_shield) {
        wake_shield = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(wake_shield);
        lv_obj_set_size(wake_shield, lv_pct(100), lv_pct(100));
        lv_obj_add_flag(wake_shield, LV_OBJ_FLAG_CLICKABLE);
    } else if (!idle && wake_shield) {
        lv_obj_delete_async(wake_shield);
        wake_shield = nullptr;
    }
}

void refresh(lv_timer_t *)
{
    if (!controller_read(state)) return;
    if (!initialized) {
        initialized = true;
        edit();
        show(state.prefs.configured ? Page::Home : Page::Settings);
    }
    if (pending && sent_at != state.completed) {
        pending = false;
        lv_obj_remove_state(body, LV_STATE_DISABLED);
        if (draft.request == Request::Save && (state.result == Result::Ok || state.result == Result::Wifi)) {
            edit();
            message = state.result == Result::Wifi ? Text::WifiError : Text::Count;
            show(Page::Home);
        } else if (state.result != Result::Ok) {
            const Text errors[] = {Text::Count, Text::Invalid, Text::ClockError, Text::StorageError, Text::WifiError};
            feedback(errors[int(state.result)]);
        }
    }
    if (state.storage_error && message == Text::Count) feedback(Text::StorageError);
    if (page == Page::Home) widgets[active_widget].refresh();
    if (page == Page::Audio) media_refresh();
    if (state.alert >= 0) {
        set_text(notice, tr(state.prefs.locale, slots[state.alert]));
        lv_obj_remove_flag(notice, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(notice, LV_OBJ_FLAG_HIDDEN);
    }
    update_backlight();
}

}  // namespace

void ui_start()
{
    init_theme();
    notice = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(notice, &font, 0);
    lv_obj_set_style_bg_opa(notice, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(notice, lv_color_hex(kColorPrimary), 0);
    lv_obj_set_style_text_color(notice, lv_color_white(), 0);
    lv_obj_set_style_pad_all(notice, 16, 0);
    lv_obj_set_style_radius(notice, 10, 0);
    lv_obj_align(notice, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_add_flag(notice, LV_OBJ_FLAG_HIDDEN);
    screen = lv_screen_active();
    lv_timer_create(refresh, kRefreshMs, nullptr);
}

}  // namespace nuros
