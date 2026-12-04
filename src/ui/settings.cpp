// Settings menu, editor pages and first-run steps. Each editor page builds its
// widgets from the draft and copies them back in settings_collect().

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "app/clock.h"
#include "audio/adhan_catalog.h"
#include "board/pins.h"
#include "esp_app_desc.h"
#include "ui.h"

namespace nuros::ui {
namespace {

const Text kSlotNames[kPrayerTimeSlotCount] = {Text::Fajr, Text::Sunrise, Text::Dhuhr, Text::Asr,
                                               Text::Maghrib, Text::Isha, Text::Qiyam};
constexpr int kAlertSlots[kAlertCount] = {0, 2, 3, 4, 5};
constexpr uint8_t kIdleChoices[] = {0, 1, 3, 5, 10, 30, 60};
constexpr int kIdleChoiceCount = sizeof(kIdleChoices) / sizeof(kIdleChoices[0]);

// ---------------------------------------------------------------------------
// Stepper: [label]  [-]  value  [+]
// ---------------------------------------------------------------------------
enum class StepKind : uint8_t { SignedMinutes, Tenths, Minutes };

struct Stepper {
    lv_obj_t *value;
    int current, min, max, step;
    StepKind kind;
};

constexpr int kMaxSteppers = 10;
Stepper steppers[kMaxSteppers];
int stepper_count;

struct Widgets {
    lv_obj_t *lat, *lon, *rule;
    lv_obj_t *coords, *place_title, *place_detail, *detect_status, *search, *zone_list, *rule_box;
    lv_obj_t *networks, *wifi_status, *join_status, *join_button;
    lv_obj_t *day, *month, *year, *hour, *minute, *period;
    lv_obj_t *method, *asr, *high_lat, *qiyam;
    Stepper *fajr_angle, *isha_angle, *interval, *offsets[kPrayerAdjustmentCount];
    lv_obj_t *alerts[kAlertCount], *muted, *volume, *stream, *download;
    lv_obj_t *theme, *twelve, *brightness, *idle;
    lv_obj_t *wifi, *ssid, *password;
    lv_obj_t *media, *network, *time_status, *menu_card, *menu_card_size;
    lv_obj_t *adhan_status, *adhan_progress, *region, *recordings;
    lv_obj_t *chosen_row, *preview_status, *preview_stop;
} w;

// Format page state survives rebuilds of the page.
uint32_t format_token;     // Card evaluation the user is asked about
uint32_t format_baseline;  // StorageInfo::formats before the request
bool format_requested;     // Sent and not yet completed
bool format_view_busy;     // The page shows the progress view
bool device_formattable;   // The Device page shows the format action

bool time_dirty;
// Group shown by the Adhan picker, an index into its dropdown; -1 selects the
// group of the current choice. The Fajr picker edits the Fajr selection and
// lists the recordings labelled Fajr as its first group.
int picker_region = -1;
bool picker_fajr;
// One-time preview from the picker. `preview_base` is MediaInfo::previews when
// the request was sent; a later value carries its result.
bool preview_sent, preview_offline;
uint8_t preview_base;

// Persistent maps for button matrices (LVGL keeps the pointer).
const char *asr_map[3];
const char *theme_map[4];

bool checked(lv_obj_t *obj) { return lv_obj_has_state(obj, LV_STATE_CHECKED); }

void format_step(const Stepper &s, char *out, size_t size)
{
    switch (s.kind) {
    case StepKind::SignedMinutes:
        if (s.current == 0) snprintf(out, size, "0 %s", t(Text::MinutesShort));
        else snprintf(out, size, "%+d %s", s.current, t(Text::MinutesShort));
        break;
    case StepKind::Tenths: snprintf(out, size, "%d.%d\u00B0", s.current / 10, s.current % 10); break;
    case StepKind::Minutes: snprintf(out, size, "%d %s", s.current, t(Text::MinutesShort)); break;
    }
}

void step_clicked(lv_event_t *event)
{
    auto *s = static_cast<Stepper *>(lv_event_get_user_data(event));
    lv_obj_t *target = lv_event_get_target_obj(event);
    const int direction = reinterpret_cast<intptr_t>(lv_obj_get_user_data(target)) > 0 ? 1 : -1;
    const int next = s->current + direction * s->step;
    if (next < s->min || next > s->max) return;
    s->current = next;
    char buffer[24];
    format_step(*s, buffer, sizeof(buffer));
    lv_label_set_text(s->value, buffer);
}

lv_obj_t *step_button(lv_obj_t *parent, const char *symbol, int direction, Stepper *s)
{
    lv_obj_t *b = icon_button(parent, symbol, nullptr);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_user_data(b, reinterpret_cast<void *>(intptr_t(direction)));
    lv_obj_add_event_cb(b, step_clicked, LV_EVENT_CLICKED, s);
    lv_obj_add_event_cb(b, step_clicked, LV_EVENT_LONG_PRESSED_REPEAT, s);
    return b;
}

Stepper *stepper(lv_obj_t *parent, const char *title, int value, int min, int max, int step, StepKind kind)
{
    if (stepper_count >= kMaxSteppers) return nullptr;
    Stepper *s = &steppers[stepper_count++];
    *s = {nullptr, value, min, max, step, kind};
    lv_obj_t *box = card(parent);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(box, 8, 0);
    lv_obj_set_style_pad_ver(box, 8, 0);
    lv_obj_t *label = text(box, title);
    lv_obj_set_flex_grow(label, 1);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    step_button(box, LV_SYMBOL_MINUS, -1, s);
    s->value = text(box, "");
    lv_obj_set_width(s->value, 96);
    lv_obj_set_style_text_align(s->value, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_base_dir(s->value, LV_BASE_DIR_LTR, 0);
    step_button(box, LV_SYMBOL_PLUS, 1, s);
    char buffer[24];
    format_step(*s, buffer, sizeof(buffer));
    lv_label_set_text(s->value, buffer);
    return s;
}

// ---------------------------------------------------------------------------
// Common building blocks
// ---------------------------------------------------------------------------
lv_obj_t *section(lv_obj_t *parent, Text title)
{
    lv_obj_t *label = text(parent, t(title), &style_muted);
    lv_obj_set_style_pad_top(label, 4, 0);
    return label;
}

// `detail` receives the subtitle label, for rows whose subtitle changes.
lv_obj_t *list_row(lv_obj_t *parent, const char *icon, const char *title, const char *subtitle,
                   lv_event_cb_t callback, void *user_data, lv_obj_t **detail = nullptr)
{
    lv_obj_t *item = lv_obj_create(parent);
    lv_obj_remove_style_all(item);
    lv_obj_add_style(item, &style_row, LV_PART_MAIN);
    lv_obj_set_style_bg_color(item, palette.surface_alt, LV_STATE_PRESSED);
    lv_obj_set_size(item, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(item, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(item, false);
    lv_obj_add_event_cb(item, callback, LV_EVENT_CLICKED, user_data);
    if (icon) {
        lv_obj_t *symbol = text(item, icon);
        lv_obj_set_style_text_font(symbol, &font_heading, 0);
        lv_obj_set_style_text_color(symbol, palette.accent, 0);
        lv_obj_set_width(symbol, 36);
        lv_obj_set_style_text_align(symbol, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_t *labels = column(item, 0);
    lv_obj_set_flex_grow(labels, 1);
    lv_obj_t *main = text(labels, title);
    lv_obj_set_width(main, lv_pct(100));
    lv_label_set_long_mode(main, LV_LABEL_LONG_MODE_DOTS);
    if (subtitle && *subtitle) {
        lv_obj_t *label = text(labels, subtitle, &style_muted);
        lv_obj_set_width(label, lv_pct(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
        if (detail) *detail = label;
    }
    return item;
}

lv_obj_t *switch_row(lv_obj_t *parent, const char *title, bool on)
{
    lv_obj_t *box = card(parent);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(box, 12, 0);
    lv_obj_t *label = text(box, title);
    lv_obj_set_flex_grow(label, 1);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_t *toggle = lv_switch_create(box);
    lv_obj_set_size(toggle, 64, 34);
    if (on) lv_obj_add_state(toggle, LV_STATE_CHECKED);
    return toggle;
}

void slider_value_changed(lv_event_t *event)
{
    lv_obj_t *slider = lv_event_get_target_obj(event);
    auto *label = static_cast<lv_obj_t *>(lv_event_get_user_data(event));
    lv_label_set_text_fmt(label, "%d%%", int(lv_slider_get_value(slider)));
}

lv_obj_t *slider_card(lv_obj_t *parent, Text title, int min, int max, int value)
{
    lv_obj_t *box = card(parent);
    lv_obj_set_style_pad_row(box, 14, 0);
    lv_obj_t *head = row(box, 8);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    text(head, t(title));
    lv_obj_t *value_label = text(head, "", &style_muted);
    lv_label_set_text_fmt(value_label, "%d%%", value);
    lv_obj_t *slider = lv_slider_create(box);
    lv_obj_set_width(slider, lv_pct(94));
    lv_obj_set_align(slider, LV_ALIGN_CENTER);
    lv_slider_set_range(slider, min, max);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_set_style_pad_bottom(box, 20, 0);
    lv_obj_add_event_cb(slider, slider_value_changed, LV_EVENT_VALUE_CHANGED, value_label);
    return slider;
}

lv_obj_t *segmented(lv_obj_t *parent, const char **map, unsigned selected)
{
    lv_obj_t *matrix = lv_buttonmatrix_create(parent);
    lv_buttonmatrix_set_map(matrix, map);
    // Without CLICK_TRIG the matrix reports a change on press, before it
    // checks the tapped button on release, so a handler would read the old
    // selection.
    lv_buttonmatrix_set_button_ctrl_all(matrix, lv_buttonmatrix_ctrl_t(LV_BUTTONMATRIX_CTRL_CHECKABLE |
                                                                       LV_BUTTONMATRIX_CTRL_CLICK_TRIG));
    lv_buttonmatrix_set_one_checked(matrix, true);
    lv_buttonmatrix_set_button_ctrl(matrix, selected, LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_obj_set_size(matrix, lv_pct(100), 60);
    lv_obj_set_style_pad_all(matrix, 4, 0);
    lv_obj_set_style_radius(matrix, 14, 0);
    return matrix;
}

unsigned segmented_value(lv_obj_t *matrix, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (lv_buttonmatrix_has_button_ctrl(matrix, i, LV_BUTTONMATRIX_CTRL_CHECKED)) return i;
    }
    return 0;
}

lv_obj_t *dropdown(lv_obj_t *parent, const char *options, unsigned selected)
{
    lv_obj_t *menu = lv_dropdown_create(parent);
    lv_dropdown_set_options(menu, options);
    lv_dropdown_set_selected(menu, selected);
    lv_obj_set_width(menu, lv_pct(100));
    lv_obj_add_style(menu, &style_input, LV_PART_MAIN);
    return menu;
}

lv_obj_t *field(lv_obj_t *parent, const char *caption, const char *initial, unsigned max_length, bool numeric,
                const char *placeholder = nullptr)
{
    text(parent, caption, &style_muted);
    lv_obj_t *area = lv_textarea_create(parent);
    lv_textarea_set_one_line(area, true);
    lv_textarea_set_max_length(area, max_length);
    lv_textarea_set_text(area, initial);
    if (placeholder) lv_textarea_set_placeholder_text(area, placeholder);
    if (numeric) lv_textarea_set_accepted_chars(area, "0123456789.-");
    lv_obj_set_width(area, lv_pct(100));
    lv_obj_add_style(area, &style_input, LV_PART_MAIN);
    lv_obj_set_style_border_color(area, palette.accent, LV_STATE_FOCUSED);
    attach_keyboard(area, numeric);
    return area;
}

bool parse_number(lv_obj_t *area, double low, double high, double &out)
{
    const char *s = lv_textarea_get_text(area);
    char *end = nullptr;
    errno = 0;
    const double value = strtod(s, &end);
    if (errno || end == s || *end || !std::isfinite(value) || value < low || value > high) return false;
    out = value;
    return true;
}

void language_name(unsigned index, char *out, size_t size)
{
    const char *p = language_names;
    for (unsigned i = 0; i < index && *p; ++i) {
        p = std::strchr(p, '\n');
        if (!p) break;
        ++p;
    }
    size_t n = 0;
    while (p && p[n] && p[n] != '\n' && n + 1 < size) {
        out[n] = p[n];
        ++n;
    }
    out[n] = 0;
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

const char *method_name(uint8_t id)
{
    if (id == kCalculationMethodCustomAngles) return t(Text::CustomAngles);
    if (id == kCalculationMethodCustomInterval) return t(Text::CustomInterval);
    const CalculationMethodDefinition *method = prayer_method_by_id(id);
    return method ? method->short_name : "";
}

void media_text(char *out, size_t size)
{
    const Text names[] = {Text::SdCard, Text::NoCard, Text::Ready, Text::Playing,
                          Text::Downloading, Text::Failed, Text::NoSource};
    const MediaInfo &m = state.media;
    if (m.total) {
        snprintf(out, size, "%s\n%s: %llu / %llu MiB", t(names[unsigned(m.state)]), t(Text::Free),
                 (unsigned long long)(m.free >> 20), (unsigned long long)(m.total >> 20));
    } else {
        snprintf(out, size, "%s", t(names[unsigned(m.state)]));
    }
}

// Card status: format problems and progress first, then the media summary.
void storage_text(char *out, size_t size)
{
    const StorageInfo &sd = state.storage;
    if (sd.state == SdState::Formatting) {
        snprintf(out, size, "%s", t(Text::Formatting));
        return;
    }
    if (sd_can_format(sd.state, sd.fault)) {
        char bytes[24];
        storage_size_text(bytes, sizeof(bytes), sd.card_bytes);
        snprintf(out, size, bytes[0] ? "%s\n%s" : "%s", t(storage_fault_text(sd)), bytes);
        return;
    }
    media_text(out, size);
}

const char *recording_title(const AdhanRecording &recording);

// One line for the menu: whether the card can be used, or why not. Returns
// false while the manager is debouncing or mounting, so the menu keeps the
// previous line instead of flickering.
bool card_summary(char *out, size_t size)
{
    const StorageInfo &sd = state.storage;
    Text line = Text::NoCard;
    switch (sd.state) {
    case SdState::Ready: line = Text::Ready; break;
    case SdState::Formatting: line = Text::Formatting; break;
    case SdState::Error:
        // Other faults cannot be fixed on the device; the card is unusable.
        if (sd_can_format(sd.state, sd.fault)) line = storage_fault_text(sd);
        break;
    case SdState::Debouncing:
    case SdState::Mounting: snprintf(out, size, "%s", t(Text::SdCard)); return false;
    case SdState::NoCard: break;
    }
    snprintf(out, size, "%s", t(line));
    return true;
}

// Size of the mounted card in its own left-to-right label; empty otherwise.
void card_size(char *out, size_t size)
{
    const StorageInfo &sd = state.storage;
    if (sd.state == SdState::Ready) storage_size_text(out, size, sd.card_bytes);
    else out[0] = 0;
}

// ---------------------------------------------------------------------------
// Menu
// ---------------------------------------------------------------------------
void open_page(lv_event_t *event)
{
    const auto target = static_cast<Page>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (page_is_editor(target)) open_editor(target, Page::Menu);
    else show(target);
}

void build_menu(lv_obj_t *body)
{
    const Preferences &p = state.prefs;
    char language[40];
    language_name(p.locale, language, sizeof(language));
    const char *zone = p.place[0] ? p.place : (p.zone[0] ? p.zone : t(Text::CustomZone));
    const WifiInfo &wifi = state.wifi;
    const char *network = wifi.state == WifiState::Connected ? wifi.ssid : t(Text::NotConnected);
    const Text themes[] = {Text::ThemeAuto, Text::ThemeDark, Text::ThemeLight};
    char card[96];
    card_summary(card, sizeof(card));
    const char *sound = nullptr;
#ifdef NUROS_BOARD_AUDIO
    // The recording that plays at the prayer times; the Fajr choice is on the page.
    const AdhanRecording *adhan = adhan_find(p.adhan);
    sound = adhan ? recording_title(*adhan) : t(Text::AdhanChime);
#endif
    struct Item {
        const char *icon;
        Page target;
        const char *subtitle;
    };
    const Item items[] = {
        {LV_SYMBOL_KEYBOARD, Page::Language, language},
        {LV_SYMBOL_GPS, Page::Location, zone},
        {LV_SYMBOL_LOOP, Page::DateTime, time_source_text(state.time_source)},
        {LV_SYMBOL_LIST, Page::Prayer, method_name(p.prayer.calculation_method)},
        {LV_SYMBOL_BARS, Page::Adjustments, nullptr},
        {LV_SYMBOL_BELL, Page::Alerts, sound},
        {LV_SYMBOL_IMAGE, Page::Display, t(themes[p.theme < 3 ? p.theme : 0])},
        {LV_SYMBOL_WIFI, Page::Wifi, p.wifi ? network : t(Text::Offline)},
        {LV_SYMBOL_SETTINGS, Page::Device, card},
    };
    lv_obj_set_style_pad_row(body, 8, 0);
    const char *chevron = locale_rtl(draft.prefs.locale) ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT;
    for (const Item &item : items) {
        const bool device = item.target == Page::Device;
        lv_obj_t *entry = list_row(body, item.icon, t(page_title(item.target)), item.subtitle, open_page,
                                   reinterpret_cast<void *>(intptr_t(item.target)), device ? &w.menu_card : nullptr);
        if (device) {
            // Card insertion and removal show here without leaving the menu.
            char size[24];
            card_size(size, sizeof(size));
            w.menu_card_size = text(entry, size, &style_muted);
            lv_obj_set_style_base_dir(w.menu_card_size, LV_BASE_DIR_LTR, 0);
            lv_obj_set_hidden(w.menu_card_size, !size[0]);
        }
        text(entry, chevron, &style_muted);
    }
}

void refresh_menu()
{
    char buffer[96];
    if (w.menu_card && card_summary(buffer, sizeof(buffer))) set_text(w.menu_card, buffer);
    if (w.menu_card_size) {
        card_size(buffer, sizeof(buffer));
        set_text(w.menu_card_size, buffer);
        if (lv_obj_is_hidden(w.menu_card_size) != !buffer[0]) lv_obj_set_hidden(w.menu_card_size, !buffer[0]);
    }
}

// ---------------------------------------------------------------------------
// Language
// ---------------------------------------------------------------------------
void language_selected(lv_event_t *event)
{
    draft.prefs.locale = uint8_t(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    show(Page::Language);  // Preview immediately in the selected language.
}

void build_language(lv_obj_t *body)
{
    if (wizard) {
        text(body, t(Text::Welcome), &style_heading);
        wrapped_text(body, t(Text::WelcomeHint), &style_muted);
    }
    lv_obj_set_style_pad_row(body, 8, 0);
    for (unsigned i = 0; i < kLocaleCount; ++i) {
        char name[40];
        language_name(i, name, sizeof(name));
        lv_obj_t *item = list_row(body, nullptr, name, nullptr, language_selected, reinterpret_cast<void *>(intptr_t(i)));
        lv_obj_t *mark = text(item, i == draft.prefs.locale ? LV_SYMBOL_OK : "");
        lv_obj_set_style_text_color(mark, palette.accent, 0);
        if (i == draft.prefs.locale) lv_obj_add_style(item, &style_current, LV_PART_MAIN);
    }
}

// ---------------------------------------------------------------------------
// Location and time zone
// ---------------------------------------------------------------------------
// Where the draft position came from. Detection fills position, place, zone
// and (in setup) the regional calculation method; a zone chosen in setup
// supplies its reference city while nothing better is known.
enum class Source : uint8_t { None, Zone, Detected, Manual };
Source position_source;
bool zone_touched;      // The user picked the zone in this setup
bool method_touched;    // The user confirmed the prayer page in this setup
bool coords_open;       // Coordinate fields are shown
bool detect_requested;  // Waiting for a lookup this page asked for
bool detect_forced;     // The user pressed Detect: the result replaces position and zone
bool detect_failed;
uint8_t detect_base;    // LocateInfo::generation when the lookup was asked for
uint32_t detect_ms;
constexpr uint32_t kDetectTimeoutMs = 30000;
constexpr size_t kZoneRows = 24;  // Bounds the widgets of the zone list

// Copies at most size - 1 bytes without cutting a UTF-8 character.
void copy_text(char *out, size_t size, const char *in)
{
    const size_t length = std::strlen(in);
    size_t n = length < size - 1 ? length : size - 1;
    while (n > 0 && n < length && (static_cast<unsigned char>(in[n]) & 0xC0) == 0x80) --n;
    std::memcpy(out, in, n);
    out[n] = 0;
}

bool position_known()
{
    return draft.prefs.prayer.latitude != 0.0 || draft.prefs.prayer.longitude != 0.0;
}

void coordinates_text(char *out, size_t size)
{
    snprintf(out, size, "%.4f, %.4f", draft.prefs.prayer.latitude, draft.prefs.prayer.longitude);
}

// "Berlin, DE", the coordinates, or "Not set".
void place_text(char *out, size_t size)
{
    if (draft.prefs.place[0]) snprintf(out, size, "%s", draft.prefs.place);
    else if (position_known()) coordinates_text(out, size);
    else snprintf(out, size, "%s", t(Text::NotSet));
}

void set_place(const char *city, const char *country)
{
    char label[kPlaceCapacity + 8];
    snprintf(label, sizeof(label), city[0] && country[0] ? "%s, %s" : "%s%s", city, country);
    copy_text(draft.prefs.place, sizeof(draft.prefs.place), label);
}

void apply_convention(const char *country)
{
    if (!wizard || method_touched || !country[0]) return;
    const RegionalConvention convention = prayer_convention_for_country(country);
    draft.prefs.prayer.calculation_method = convention.method;
    draft.prefs.prayer.asr_school = convention.asr;
}

void select_zone(const Zone &zone)
{
    snprintf(draft.prefs.zone, sizeof(draft.prefs.zone), "%s", zone.name);
    std::memset(draft.prefs.zone_rule, 0, sizeof(draft.prefs.zone_rule));
}

// A detected place sets position, label and zone, and in setup the method.
// Automatic detection in setup keeps what the user entered or picked; a press
// of Detect replaces both. An unknown zone (UTC) never replaces a known one.
void apply_detection(const LocateInfo &found)
{
    if (detect_forced || position_source != Source::Manual) {
        draft.prefs.prayer.latitude = found.place.latitude;
        draft.prefs.prayer.longitude = found.place.longitude;
        const char *country = found.place.country;
        char city[kPlaceCapacity];
        if (found.place.city[0]) snprintf(city, sizeof(city), "%s", found.place.city);
        else zone_city(zones[found.zone].name, city, sizeof(city));
        set_place(city, country);
        position_source = Source::Detected;
    }
    if (found.zone > 0 && found.zone < zone_count && (detect_forced || !zone_touched)) select_zone(zones[found.zone]);
    apply_convention(found.place.country[0] ? found.place.country : zones[found.zone % zone_count].country);
}

// Without a detected or entered position, setup uses the zone's reference city.
void apply_zone_position(const Zone &zone)
{
    if (!wizard || position_source == Source::Detected || position_source == Source::Manual) return;
    if (!std::isfinite(zone.latitude)) return;  // UTC: the position stays unknown
    draft.prefs.prayer.latitude = zone.latitude;
    draft.prefs.prayer.longitude = zone.longitude;
    char city[kPlaceCapacity];
    zone_city(zone.name, city, sizeof(city));
    set_place(city, zone.country);
    position_source = Source::Zone;
    apply_convention(zone.country);
}

void request_detection(bool forced)
{
    detect_failed = false;
    if (!state.online || state.locate.state == LocateState::Disabled) return;
    post(Request::Locate);
    detect_requested = true;
    detect_forced = forced;
    detect_base = state.locate.generation;
    detect_ms = lv_tick_get();
}

// Returns true when a lookup this page asked for has just finished.
bool detection_finished()
{
    if (!detect_requested) return false;
    const LocateInfo &found = state.locate;
    if (found.generation != detect_base && found.state != LocateState::Busy) {
        detect_requested = false;
        detect_failed = found.state != LocateState::Done;
        if (!detect_failed) apply_detection(found);
        detect_forced = false;
        return true;
    }
    if (lv_tick_elaps(detect_ms) > kDetectTimeoutMs) {
        detect_requested = detect_forced = false;
        detect_failed = true;
        return true;
    }
    return false;
}

void toggle_coordinates(lv_event_t *)
{
    coords_open = !coords_open;
    lv_obj_set_hidden(w.coords, !coords_open);
}

void detect_clicked(lv_event_t *)
{
    if (detect_requested) return;
    request_detection(true);
    if (!w.detect_status) return;
    set_text(w.detect_status, t(detect_requested ? Text::Detecting : Text::DetectNeedsWifi));
    lv_obj_set_hidden(w.detect_status, false);
}

Text collect_location();

void open_zone(lv_event_t *)
{
    collect_location();  // Keep valid coordinate edits; the zone page returns here
    show(Page::Zone);
}

void build_location(lv_obj_t *body)
{
    const Preferences &p = draft.prefs;
    lv_obj_t *box = card(body);
    char value[64];
    place_text(value, sizeof(value));
    w.place_title = wrapped_text(box, value, &style_heading);
    if (position_known() && p.place[0]) {
        coordinates_text(value, sizeof(value));
        w.place_detail = text(box, value, &style_muted);
        lv_obj_set_style_base_dir(w.place_detail, LV_BASE_DIR_LTR, 0);
    }
    if (state.locate.state != LocateState::Disabled) {
        lv_obj_t *detect = button(box, t(Text::DetectLocation), detect_clicked, nullptr, &style_button_secondary);
        lv_obj_set_width(detect, lv_pct(100));
        w.detect_status = wrapped_text(box, "", &style_muted);
        const Text note = detect_requested ? Text::Detecting : Text::LocationNotFound;
        set_text(w.detect_status, t(note));
        lv_obj_set_hidden(w.detect_status, !detect_requested && !detect_failed);
    }
    lv_obj_t *enter = button(box, t(Text::EnterCoordinates), toggle_coordinates, nullptr, &style_button_secondary);
    lv_obj_set_width(enter, lv_pct(100));
    if (wizard && !position_known()) coords_open = true;
    w.coords = column(box, 4);
    lv_obj_set_width(w.coords, lv_pct(100));
    value[0] = 0;
    if (position_known()) snprintf(value, sizeof(value), "%.4f", p.prayer.latitude);
    w.lat = field(w.coords, t(Text::Latitude), value, 12, true, "52.5200");
    if (position_known()) snprintf(value, sizeof(value), "%.4f", p.prayer.longitude);
    w.lon = field(w.coords, t(Text::Longitude), value, 12, true, "13.4050");
    lv_obj_set_hidden(w.coords, !coords_open);

    section(body, Text::Zone);
    const Zone *zone = zone_find(p.zone);
    char city[kZoneNameCapacity];
    zone_city(zone ? zone->name : "", city, sizeof(city));
    lv_obj_t *entry = list_row(body, LV_SYMBOL_LIST, zone ? city : t(Text::CustomZone), zone ? zone->name : p.zone_rule,
                               open_zone, nullptr);
    text(entry, locale_rtl(draft.prefs.locale) ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT, &style_muted);
    if (zone && zone->irregular) {
        lv_obj_t *note = wrapped_text(body, t(Text::IrregularZone), &style_muted);
        lv_obj_set_style_text_color(note, palette.danger, 0);
    }
}

Text collect_location()
{
    if (!coords_open || !w.lat) return Text::Count;
    double lat = 0;
    double lon = 0;
    if (!parse_number(w.lat, -90, 90, lat) || !parse_number(w.lon, -180, 180, lon)) return Text::Invalid;
    PrayerSettings &prayer = draft.prefs.prayer;
    // The fields show four decimals; an untouched field keeps full precision.
    if (std::fabs(lat - prayer.latitude) > 0.00005 || std::fabs(lon - prayer.longitude) > 0.00005) {
        prayer.latitude = lat;
        prayer.longitude = lon;
        draft.prefs.place[0] = 0;
        position_source = Source::Manual;
    }
    return Text::Count;
}

void refresh_location()
{
    if (detection_finished()) {
        if (detect_failed) toast(Text::LocationNotFound, true);
        show(Page::Location);
    }
}

// ---------------------------------------------------------------------------
// Time zone search
// ---------------------------------------------------------------------------
void leave_zone_page() { show(wizard ? Page::Summary : Page::Location); }

void zone_clicked(lv_event_t *event)
{
    const auto index = unsigned(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    if (index >= zone_count) return;
    select_zone(zones[index]);
    zone_touched = true;
    apply_zone_position(zones[index]);
    leave_zone_page();
}

void zone_row(unsigned index)
{
    const Zone &zone = zones[index];
    char city[kZoneNameCapacity];
    zone_city(zone.name, city, sizeof(city));
    const bool chosen = std::strcmp(draft.prefs.zone, zone.name) == 0;
    lv_obj_t *item = list_row(w.zone_list, chosen ? LV_SYMBOL_OK : "", city, index ? zone.name : nullptr, zone_clicked,
                              reinterpret_cast<void *>(uintptr_t(index)));
    if (zone.country[0]) lv_obj_set_style_base_dir(text(item, zone.country, &style_muted), LV_BASE_DIR_LTR, 0);
    if (chosen) lv_obj_add_style(item, &style_current, LV_PART_MAIN);
}

// Suggestions without a query: the current zone, the nearest zones (or the
// zones of the current zone's country) and UTC.
size_t suggested_zones(uint16_t *out, size_t capacity)
{
    size_t count = 0;
    auto add = [&](unsigned index) {
        for (size_t i = 0; i < count; ++i) {
            if (out[i] == index) return;
        }
        if (count < capacity) out[count++] = uint16_t(index);
    };
    const Zone *current = zone_find(draft.prefs.zone);
    if (current && current != zones) add(unsigned(current - zones));
    constexpr size_t kNearby = 6;
    if (position_known()) {
        const double lat = draft.prefs.prayer.latitude;
        const double lon = draft.prefs.prayer.longitude;
        double limit = -1;
        for (size_t n = 0; n < kNearby; ++n) {
            int best = -1;
            double best_distance = 0;
            for (unsigned i = 1; i < zone_count; ++i) {
                const double d = distance_km(lat, lon, zones[i].latitude, zones[i].longitude);
                if (d > limit && (best < 0 || d < best_distance)) {
                    best = int(i);
                    best_distance = d;
                }
            }
            if (best < 0) break;
            add(unsigned(best));
            limit = best_distance;
        }
    } else if (current && current->country[0]) {
        for (unsigned i = 1; i < zone_count && count < kNearby; ++i) {
            if (std::strncmp(zones[i].country, current->country, 2) == 0) add(i);
        }
    }
    add(0);
    return count;
}

void fill_zones()
{
    lv_obj_clean(w.zone_list);
    uint16_t indices[kZoneRows];
    const char *query = lv_textarea_get_text(w.search);
    size_t total = 0;
    if (query[0]) {
        total = zone_search(query, indices, kZoneRows);
    } else {
        text(w.zone_list, t(Text::Suggested), &style_muted);
        total = suggested_zones(indices, kZoneRows);
    }
    const size_t shown = total < kZoneRows ? total : kZoneRows;
    for (size_t i = 0; i < shown; ++i) zone_row(indices[i]);
    if (total > shown) wrapped_text(w.zone_list, t(Text::MoreResults), &style_muted);
    if (query[0] && total == 0) wrapped_text(w.zone_list, t(Text::NoMatches), &style_muted);
}

void zone_query_changed(lv_event_t *) { fill_zones(); }

void toggle_rule(lv_event_t *) { lv_obj_set_hidden(w.rule_box, !lv_obj_is_hidden(w.rule_box)); }

void use_rule(lv_event_t *)
{
    const char *rule = lv_textarea_get_text(w.rule);
    if (std::strlen(rule) >= sizeof(draft.prefs.zone_rule) || !valid_zone_rule(rule, sizeof(draft.prefs.zone_rule))) {
        toast(Text::Invalid, true);
        return;
    }
    draft.prefs.zone[0] = 0;
    snprintf(draft.prefs.zone_rule, sizeof(draft.prefs.zone_rule), "%s", rule);
    zone_touched = true;
    leave_zone_page();
}

void build_zone(lv_obj_t *body)
{
    lv_obj_set_style_pad_row(body, 8, 0);
    w.search = lv_textarea_create(body);
    lv_textarea_set_one_line(w.search, true);
    lv_textarea_set_max_length(w.search, kZoneNameCapacity - 1);
    lv_textarea_set_placeholder_text(w.search, t(Text::SearchZone));
    lv_obj_set_width(w.search, lv_pct(100));
    lv_obj_add_style(w.search, &style_input, LV_PART_MAIN);
    lv_obj_set_style_border_color(w.search, palette.accent, LV_STATE_FOCUSED);
    attach_keyboard(w.search, false);
    lv_obj_add_event_cb(w.search, zone_query_changed, LV_EVENT_VALUE_CHANGED, nullptr);
    w.zone_list = column(body, 8);
    lv_obj_set_width(w.zone_list, lv_pct(100));
    fill_zones();

    const bool custom = !draft.prefs.zone[0];
    lv_obj_t *expert = list_row(body, custom ? LV_SYMBOL_OK : "", t(Text::CustomZone), nullptr, toggle_rule, nullptr);
    if (custom) lv_obj_add_style(expert, &style_current, LV_PART_MAIN);
    w.rule_box = card(body);
    w.rule = lv_textarea_create(w.rule_box);
    lv_textarea_set_one_line(w.rule, true);
    lv_textarea_set_max_length(w.rule, kZoneRuleCapacity - 1);
    lv_textarea_set_text(w.rule, draft.prefs.zone_rule);
    lv_textarea_set_placeholder_text(w.rule, "CET-1CEST,M3.5.0,M10.5.0/3");
    lv_obj_set_width(w.rule, lv_pct(100));
    lv_obj_add_style(w.rule, &style_input, LV_PART_MAIN);
    attach_keyboard(w.rule, false);
    lv_obj_t *use = button(w.rule_box, t(Text::Done), use_rule);
    lv_obj_set_width(use, lv_pct(100));
    lv_obj_set_hidden(w.rule_box, !custom);
}

// ---------------------------------------------------------------------------
// Date and time
// ---------------------------------------------------------------------------
void mark_time_dirty(lv_event_t *) { time_dirty = true; }

lv_obj_t *roller(lv_obj_t *parent, const char *options, unsigned selected, int width)
{
    lv_obj_t *wheel = lv_roller_create(parent);
    lv_roller_set_options(wheel, options, LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(wheel, 3);
    lv_roller_set_selected(wheel, selected, LV_ANIM_OFF);
    lv_obj_set_width(wheel, width);
    lv_obj_add_style(wheel, &style_input, LV_PART_MAIN);
    lv_obj_set_style_text_font(wheel, &font_heading, LV_PART_SELECTED);
    lv_obj_add_event_cb(wheel, mark_time_dirty, LV_EVENT_VALUE_CHANGED, nullptr);
    return wheel;
}

void build_options(char *out, size_t size, int first, int last, bool two_digits)
{
    out[0] = 0;
    for (int value = first; value <= last; ++value) {
        const size_t used = std::strlen(out);
        snprintf(out + used, size - used, two_digits ? "%s%02d" : "%s%d", value == first ? "" : "\n", value);
    }
}

void build_datetime(lv_obj_t *body)
{
    static char days[100], months[40], years[520], hours[80], minutes[200], periods[32];
    build_options(days, sizeof(days), 1, 31, false);
    build_options(months, sizeof(months), 1, 12, true);
    build_options(years, sizeof(years), kMinimumYear, kMaximumYear, false);
    build_options(minutes, sizeof(minutes), 0, 59, true);
    const bool twelve = draft.prefs.twelve_hour;
    if (twelve) build_options(hours, sizeof(hours), 1, 12, false);
    else build_options(hours, sizeof(hours), 0, 23, true);

    // Initial values: pending manual entry, current clock, or the build date.
    PrayerDate date{2026, 1, 1};
    int hour = 12;
    int minute = 0;
    if (draft.manual) {
        date = draft.manual_date;
        hour = draft.hour;
        minute = draft.minute;
    } else if (state.clock_ok) {
        date = state.date;
        hour = state.minute / 60;
        minute = state.minute % 60;
    }

    w.time_status = wrapped_text(body, time_source_text(state.time_source), &style_muted);
    lv_obj_t *date_box = card(body);
    text(date_box, t(Text::Date), &style_muted);
    lv_obj_t *date_row = row(date_box, 8);
    lv_obj_set_flex_align(date_row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_base_dir(date_row, LV_BASE_DIR_LTR, 0);
    const Locale locale = static_cast<Locale>(draft.prefs.locale);
    const bool year_first = locale == Locale::English || locale == Locale::ChineseSimplified;
    if (year_first) w.year = roller(date_row, years, date.year - kMinimumYear, 120);
    else w.day = roller(date_row, days, date.day - 1u, 96);
    w.month = roller(date_row, months, date.month - 1u, 96);
    if (year_first) w.day = roller(date_row, days, date.day - 1u, 96);
    else w.year = roller(date_row, years, date.year - kMinimumYear, 120);

    lv_obj_t *time_box = card(body);
    text(time_box, t(Text::Time), &style_muted);
    lv_obj_t *time_row = row(time_box, 8);
    lv_obj_set_flex_align(time_row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_base_dir(time_row, LV_BASE_DIR_LTR, 0);
    const unsigned hour_index = twelve ? unsigned((hour % 12 ? hour % 12 : 12) - 1) : unsigned(hour);
    w.hour = roller(time_row, hours, hour_index, 96);
    text(time_row, ":", &style_heading);
    w.minute = roller(time_row, minutes, unsigned(minute), 96);
    w.period = nullptr;
    if (twelve) {
        snprintf(periods, sizeof(periods), "%s\n%s", t(Text::AM), t(Text::PM));
        w.period = roller(time_row, periods, hour >= 12 ? 1u : 0u, 96);
    }
    time_dirty = false;
}

Text collect_datetime()
{
    // Only set the clock when the user changed it or it is not valid yet.
    draft.manual = time_dirty || !state.clock_ok;
    if (!draft.manual) return Text::Count;
    const int year = kMinimumYear + int(lv_roller_get_selected(w.year));
    const int month = 1 + int(lv_roller_get_selected(w.month));
    const int day = 1 + int(lv_roller_get_selected(w.day));
    int hour = int(lv_roller_get_selected(w.hour));
    if (w.period) hour = (hour + 1) % 12 + 12 * int(lv_roller_get_selected(w.period));
    draft.manual_date = {uint16_t(year), uint8_t(month), uint8_t(day)};
    draft.hour = hour;
    draft.minute = int(lv_roller_get_selected(w.minute));
    if (!prayer_date_valid(draft.manual_date)) {
        draft.manual = false;
        return Text::ClockError;
    }
    return Text::Count;
}

// ---------------------------------------------------------------------------
// Prayer calculation
// ---------------------------------------------------------------------------
Text collect_prayer();

void method_changed(lv_event_t *)
{
    // Rebuild so that only the parameters of the selected method are shown.
    collect_prayer();
    show(Page::Prayer);
}

void build_prayer(lv_obj_t *body)
{
    const PrayerSettings &p = draft.prefs.prayer;
    lv_obj_t *method_box = card(body);
    text(method_box, t(Text::Method), &style_muted);
    static char options[512];
    options[0] = 0;
    unsigned selected = 0;
    for (size_t i = 0; i < prayer_method_count(); ++i) {
        const CalculationMethodDefinition *method = prayer_method_at(i);
        if (method->id == p.calculation_method) selected = unsigned(i);
        const size_t used = std::strlen(options);
        snprintf(options + used, sizeof(options) - used, "%s%s", i ? "\n" : "", method_name(method->id));
    }
    w.method = dropdown(method_box, options, selected);
    lv_obj_add_event_cb(w.method, method_changed, LV_EVENT_VALUE_CHANGED, nullptr);

    section(body, Text::Asr);
    asr_map[0] = t(Text::Standard);
    asr_map[1] = t(Text::Hanafi);
    asr_map[2] = "";
    w.asr = segmented(body, asr_map, p.asr_school == AsrSchool::Hanafi ? 1 : 0);

    if (p.calculation_method == kCalculationMethodCustomAngles ||
        p.calculation_method == kCalculationMethodCustomInterval) {
        section(body, Text::Angles);
        w.fajr_angle = stepper(body, t(Text::Fajr), p.custom_fajr_angle_tenths, kMinimumTwilightAngleTenths,
                               kMaximumTwilightAngleTenths, 5, StepKind::Tenths);
        if (p.calculation_method == kCalculationMethodCustomAngles) {
            w.isha_angle = stepper(body, t(Text::Isha), p.custom_isha_angle_tenths, kMinimumTwilightAngleTenths,
                                   kMaximumTwilightAngleTenths, 5, StepKind::Tenths);
        } else {
            w.interval = stepper(body, t(Text::Interval), p.custom_isha_interval_minutes, kMinimumIshaIntervalMinutes,
                                 kMaximumIshaIntervalMinutes, 1, StepKind::Minutes);
        }
    }

    lv_obj_t *lat_box = card(body);
    text(lat_box, t(Text::HighLat), &style_muted);
    char rules[160];
    snprintf(rules, sizeof(rules), "%s\n%s\n%s", t(Text::Angle), t(Text::Seventh), t(Text::Half));
    w.high_lat = dropdown(lat_box, rules, static_cast<unsigned>(p.high_latitude_rule));

    w.qiyam = switch_row(body, t(Text::ShowQiyam), draft.prefs.qiyam);
}

Text collect_prayer()
{
    PrayerSettings &p = draft.prefs.prayer;
    const CalculationMethodDefinition *method = prayer_method_at(lv_dropdown_get_selected(w.method));
    if (!method) return Text::Invalid;
    p.calculation_method = method->id;
    p.asr_school = segmented_value(w.asr, 2) == 1 ? AsrSchool::Hanafi : AsrSchool::Standard;
    p.high_latitude_rule = static_cast<HighLatitudeRule>(lv_dropdown_get_selected(w.high_lat));
    draft.prefs.qiyam = checked(w.qiyam);
    if (w.fajr_angle) p.custom_fajr_angle_tenths = uint16_t(w.fajr_angle->current);
    if (w.isha_angle) p.custom_isha_angle_tenths = uint16_t(w.isha_angle->current);
    if (w.interval) p.custom_isha_interval_minutes = uint16_t(w.interval->current);
    return Text::Count;
}

// ---------------------------------------------------------------------------
// Minute adjustments
// ---------------------------------------------------------------------------
void build_adjustments(lv_obj_t *body)
{
    lv_obj_set_style_pad_row(body, 8, 0);
    for (unsigned i = 0; i < kPrayerAdjustmentCount; ++i) {
        w.offsets[i] = stepper(body, t(kSlotNames[i]), draft.prefs.prayer.adjustments[i], -kMaximumAdjustmentMinutes,
                               kMaximumAdjustmentMinutes, 1, StepKind::SignedMinutes);
    }
}

Text collect_adjustments()
{
    for (unsigned i = 0; i < kPrayerAdjustmentCount; ++i) {
        if (w.offsets[i]) draft.prefs.prayer.adjustments[i] = int8_t(w.offsets[i]->current);
    }
    return Text::Count;
}

// ---------------------------------------------------------------------------
// Adhan recordings: names, sizes and the picker
// ---------------------------------------------------------------------------
struct RegionName {
    const char *id;
    Text name;
};
constexpr RegionName kRegionNames[] = {
    {"arabian-peninsula", Text::RegionArabia},   {"central-south-asia", Text::RegionSouthAsia},
    {"east-africa", Text::RegionEastAfrica},     {"levant-iraq", Text::RegionLevant},
    {"north-africa", Text::RegionNorthAfrica},   {"southeast-asia", Text::RegionSoutheastAsia},
    {"turkey-central-asia", Text::RegionTurkey}, {"unattributed", Text::RegionUnattributed},
    {"western-diaspora", Text::RegionDiaspora},
};

// Localized region name. A region added to the catalog later shows its
// release title until it gets a translation.
const char *region_name(const AdhanRegion &region)
{
    for (const RegionName &entry : kRegionNames) {
        if (std::strcmp(entry.id, region.id) == 0) return t(entry.name);
    }
    return region.title;
}

// Catalog titles are names, not translations: Arabic script in the Arabic
// interface when the release lists it, otherwise the Latin title.
const char *recording_title(const AdhanRecording &recording)
{
    return locale_rtl(draft.prefs.locale) && recording.title_ar[0] ? recording.title_ar : recording.title;
}

// "2.4 MiB" in its own left-to-right label (see INTERNATIONALIZATION.md).
lv_obj_t *size_label(lv_obj_t *parent, uint32_t bytes)
{
    char size[16];
    adhan_size_text(size, sizeof(size), bytes);
    lv_obj_t *label = text(parent, size, &style_muted);
    lv_obj_set_style_base_dir(label, LV_BASE_DIR_LTR, 0);
    return label;
}

// Check mark and highlight of a picker row (children: mark, labels, size).
void mark_choice(lv_obj_t *item, bool chosen)
{
    lv_label_set_text(lv_obj_get_child(item, 0), chosen ? LV_SYMBOL_OK : "");
    if (chosen) lv_obj_set_style_bg_color(item, palette.accent_soft, LV_PART_MAIN);
    else lv_obj_remove_local_style_prop(item, LV_STYLE_BG_COLOR, LV_PART_MAIN);
}

// Selection the picker edits; both hold kAdhanFileCapacity bytes.
char *picker_choice() { return picker_fajr ? draft.prefs.fajr_adhan : draft.prefs.adhan; }
static_assert(sizeof(Preferences::adhan) == sizeof(Preferences::fajr_adhan), "one picker for both");
unsigned picker_groups() { return unsigned(adhan_region_count()) + (picker_fajr ? 1u : 0u); }

// Saved recording that plays at Fajr: the Fajr selection, else the Adhan.
const AdhanRecording *saved_fajr()
{
    const AdhanRecording *fajr = adhan_find(state.prefs.fajr_adhan);
    return fajr ? fajr : adhan_find(state.prefs.adhan);
}

// The recording has a copy verified on the mounted card.
bool on_card(const AdhanRecording &recording)
{
    return (state.media.stored && &recording == adhan_find(state.prefs.adhan)) ||
           (state.media.fajr_stored && &recording == saved_fajr());
}

// Plays a recording (nullptr: the chime) once. One that is neither verified on
// the card nor reachable online cannot play, which the picker says right away.
void start_preview(const AdhanRecording *recording)
{
    const bool local = !recording || on_card(*recording);
    preview_offline = !local && !state.online;
    preview_sent = !preview_offline;
    preview_base = state.media.previews;
    if (preview_offline) media_request(Request::StopPreview);
    else media_request(Request::Preview, recording ? recording->file : "");
}

// Selects a row in the draft (Save commits it) and plays it once. The picker
// stays open so that several recordings can be compared. The first row of the
// Fajr picker uses the Adhan of the other prayers, so that one plays.
void select_recording(lv_event_t *event)
{
    const intptr_t key = reinterpret_cast<intptr_t>(lv_event_get_user_data(event));
    const AdhanRecording *recording = key > 0 ? adhan_recording_at(size_t(key - 1)) : nullptr;
    char *choice = picker_choice();
    std::memset(choice, 0, kAdhanFileCapacity);
    if (recording) snprintf(choice, kAdhanFileCapacity, "%s", recording->file);
    lv_obj_t *item = lv_event_get_current_target_obj(event);
    if (w.chosen_row && w.chosen_row != item) mark_choice(w.chosen_row, false);
    mark_choice(item, true);
    w.chosen_row = item;
    start_preview(recording || !picker_fajr ? recording : adhan_find(draft.prefs.adhan));
}

void stop_preview(lv_event_t *) { media_request(Request::StopPreview); }

// One choice: check mark, title and size. `key` is the catalog index plus
// one, or 0 for the chime.
lv_obj_t *choice_row(lv_obj_t *parent, const char *title, const AdhanRecording *recording, bool chosen, intptr_t key)
{
    lv_obj_t *item = list_row(parent, chosen ? LV_SYMBOL_OK : "", title, nullptr, select_recording,
                              reinterpret_cast<void *>(key));
    if (recording) size_label(item, recording->bytes);
    if (chosen) lv_obj_set_style_bg_color(item, palette.accent_soft, LV_PART_MAIN);
    return item;
}

// Lists the first choice (the chime, or for Fajr the Adhan of the other
// prayers) and the recordings of the shown group (at most one group's rows
// exist at a time), then scrolls the current choice into view.
void fill_recordings()
{
    lv_obj_clean(w.recordings);
    const bool fajr_group = picker_fajr && picker_region == 0;
    const AdhanRegion *region = fajr_group ? nullptr : adhan_region_at(size_t(picker_region) - (picker_fajr ? 1 : 0));
    size_t first = 0, count = fajr_group ? adhan_recording_count() : 0;
    if (region) {
        first = region->first;
        count = region->count;
    }
    const AdhanRecording *current = adhan_find(picker_choice());
    lv_obj_t *focus = choice_row(w.recordings, t(picker_fajr ? Text::AdhanSameAsOthers : Text::AdhanChime), nullptr,
                                 !current, 0);
    w.chosen_row = current ? nullptr : focus;  // The choice may be in another group.
    for (size_t index = first; index < first + count; ++index) {
        const AdhanRecording *recording = adhan_recording_at(index);
        if (!recording) break;
        if (fajr_group && !adhan_is_fajr(*recording)) continue;
        lv_obj_t *item = choice_row(w.recordings, recording_title(*recording), recording, recording == current,
                                    intptr_t(index) + 1);
        if (recording == current) focus = w.chosen_row = item;
    }
    lv_obj_update_layout(w.recordings);
    lv_obj_scroll_to_view_recursive(focus, LV_ANIM_OFF);
}

void region_changed(lv_event_t *event)
{
    picker_region = int(lv_dropdown_get_selected(lv_event_get_target_obj(event)));
    fill_recordings();
}

void build_adhan(lv_obj_t *body)
{
    const AdhanRecording *current = adhan_find(picker_choice());
    if (picker_region < 0 || unsigned(picker_region) >= picker_groups()) {
        // A Fajr choice opens the Fajr group, unless it is not labelled Fajr.
        if (!picker_fajr) picker_region = current ? current->region : 0;
        else picker_region = current && !adhan_is_fajr(*current) ? current->region + 1 : 0;
    }
    lv_obj_set_style_pad_row(body, 8, 0);
    lv_obj_t *box = card(body);
    text(box, t(Text::Region), &style_muted);
    // Group name and number of recordings, e.g. "North Africa · 40".
    static char options[1024];
    options[0] = 0;
    if (picker_fajr) {
        unsigned fajr = 0;
        for (size_t i = 0; i < adhan_recording_count(); ++i) fajr += adhan_is_fajr(*adhan_recording_at(i)) ? 1 : 0;
        snprintf(options, sizeof(options), "%s \u00B7 %u", t(Text::FajrRecordings), fajr);
    }
    for (size_t i = 0; i < adhan_region_count(); ++i) {
        const AdhanRegion *region = adhan_region_at(i);
        const size_t used = std::strlen(options);
        snprintf(options + used, sizeof(options) - used, "%s%s \u00B7 %u", used ? "\n" : "", region_name(*region),
                 unsigned(region->count));
    }
    w.region = dropdown(box, options, unsigned(picker_region));
    lv_obj_add_event_cb(w.region, region_changed, LV_EVENT_VALUE_CHANGED, nullptr);
    w.recordings = column(body, 8);
    fill_recordings();
    lv_obj_t *hint = wrapped_text(body, t(picker_fajr ? Text::FajrUserFile : Text::AdhanUserFile), &style_muted);
    lv_obj_set_style_pad_top(hint, 4, 0);
    // Preview bar below the scrolling list, like the setup footer, so the
    // status and Stop stay visible next to the tapped row: hint, playing,
    // offline or failed.
    lv_obj_t *bar = row(lv_obj_get_parent(body), kGap);
    lv_obj_set_style_pad_hor(bar, kPad, 0);
    lv_obj_set_style_pad_ver(bar, 10, 0);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    w.preview_status = wrapped_text(bar, t(Text::PreviewHint), &style_muted);
    lv_obj_set_flex_grow(w.preview_status, 1);
    lv_obj_set_width(w.preview_status, 0);  // Width from the flex grow
    w.preview_stop = button(bar, t(Text::Stop), stop_preview, nullptr, &style_button_secondary);
    lv_obj_set_hidden(w.preview_stop, true);
    // The bar shortens the list: bring the choice into view again.
    lv_obj_update_layout(lv_obj_get_parent(body));
    lv_obj_t *focus = w.chosen_row ? w.chosen_row : lv_obj_get_child(w.recordings, 0);
    if (focus) lv_obj_scroll_to_view_recursive(focus, LV_ANIM_OFF);
}

// Where the saved recordings (the Adhan and the one for Fajr) will play from.
// Empty for the chime only and while the draft holds an unsaved choice.
void adhan_status_text(char *out, size_t size)
{
    out[0] = 0;
    const AdhanRecording *general = adhan_find(state.prefs.adhan), *fajr = saved_fajr();
    if ((!general && !fajr) || std::strcmp(state.prefs.adhan, draft.prefs.adhan) != 0 ||
        std::strcmp(state.prefs.fajr_adhan, draft.prefs.fajr_adhan) != 0) {
        return;
    }
    const MediaInfo &m = state.media;
    const bool stored = (!general || m.stored) && (!fajr || m.fajr_stored);
    Text status = Text::AdhanConsent;
    if (m.state == MediaState::Downloading) status = Text::Downloading;
    else if (stored) status = Text::AdhanStored;
    else if (m.card_full) status = Text::AdhanNoSpace;
    else if (!state.prefs.wifi && (state.prefs.downloads || state.prefs.streaming)) status = Text::AdhanWifi;
    else if (state.prefs.downloads && state.storage.ready) status = Text::AdhanPending;
    else if (state.prefs.streaming) status = Text::AdhanStream;
    snprintf(out, size, "%s", t(status));
}

// ---------------------------------------------------------------------------
// Notifications and sound
// ---------------------------------------------------------------------------
void media_action(lv_event_t *event)
{
    send(static_cast<Request>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
}

#ifdef NUROS_BOARD_AUDIO
Text collect_alerts();

// Opens the picker for the Adhan (user data nullptr) or the Fajr Adhan.
void open_adhan(lv_event_t *event)
{
    collect_alerts();  // Keep unsaved switches and the volume in the draft.
    settings_select_picker(lv_event_get_user_data(event) != nullptr);
    show(Page::Adhan);
}

// One selection on the notifications page: title, group and size.
void adhan_entry(lv_obj_t *body, const char *title, const char *subtitle, const AdhanRecording *chosen, bool fajr)
{
    lv_obj_t *entry = list_row(body, LV_SYMBOL_AUDIO, title, subtitle, open_adhan,
                               fajr ? reinterpret_cast<void *>(intptr_t(1)) : nullptr);
    if (chosen) size_label(entry, chosen->bytes);
    text(entry, locale_rtl(draft.prefs.locale) ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT, &style_muted);
}
#endif

void build_alerts(lv_obj_t *body)
{
#ifdef NUROS_BOARD_AUDIO
    // The Adhan comes first: it is what most visitors of this page change.
    section(body, Text::Adhan);
    const AdhanRecording *chosen = adhan_find(draft.prefs.adhan);
    const AdhanRegion *region = chosen ? adhan_region_at(chosen->region) : nullptr;
    adhan_entry(body, chosen ? recording_title(*chosen) : t(Text::AdhanChime), region ? region_name(*region) : nullptr,
                chosen, false);
    // Fajr: its own recording, or the one above ("Fajr · Arabian Peninsula").
    const AdhanRecording *fajr = adhan_find(draft.prefs.fajr_adhan);
    const AdhanRegion *fajr_region = fajr ? adhan_region_at(fajr->region) : nullptr;
    char detail[96];
    if (fajr_region) snprintf(detail, sizeof(detail), "%s \u00B7 %s", t(Text::Fajr), region_name(*fajr_region));
    else snprintf(detail, sizeof(detail), "%s", t(Text::Fajr));
    adhan_entry(body, fajr ? recording_title(*fajr) : t(Text::AdhanSameAsOthers), detail, fajr, true);
    w.adhan_status = wrapped_text(body, "", &style_muted);
    w.adhan_progress = lv_bar_create(body);
    lv_obj_set_size(w.adhan_progress, lv_pct(100), 8);
    lv_bar_set_range(w.adhan_progress, 0, 100);
    lv_obj_set_hidden(w.adhan_progress, true);
    w.stream = switch_row(body, t(Text::Streaming), draft.prefs.streaming);
    w.download = switch_row(body, t(Text::Downloads), draft.prefs.downloads);
    if (state.prefs.downloads && state.prefs.wifi && (adhan_find(state.prefs.adhan) || saved_fajr())) {
        lv_obj_t *download = button(body, t(Text::Download), media_action,
                                    reinterpret_cast<void *>(intptr_t(Request::Download)), &style_button_secondary);
        lv_obj_set_width(download, lv_pct(100));
    }
    // Card status next to the choices it decides: stored recordings play from it.
    w.media = wrapped_text(body, "", &style_muted);
#endif
    section(body, Text::Alerts);
    for (unsigned i = 0; i < kAlertCount; ++i) {
        w.alerts[i] = switch_row(body, t(kSlotNames[kAlertSlots[i]]), draft.prefs.alerts & (1u << i));
    }
#ifdef NUROS_BOARD_AUDIO
    section(body, Text::Volume);
    w.muted = switch_row(body, t(Text::Mute), draft.prefs.muted);
    w.volume = slider_card(body, Text::Volume, 0, 100, draft.prefs.volume);
    lv_obj_t *actions = row(body, kGap);
    lv_obj_t *test = button(actions, t(Text::TestSound), media_action,
                            reinterpret_cast<void *>(intptr_t(Request::TestSound)), &style_button_secondary);
    lv_obj_set_flex_grow(test, 1);
    lv_obj_t *stop = button(actions, t(Text::Stop), media_action, reinterpret_cast<void *>(intptr_t(Request::Stop)),
                            &style_button_secondary);
    lv_obj_set_flex_grow(stop, 1);
#endif
}

Text collect_alerts()
{
    uint8_t mask = 0;
    for (unsigned i = 0; i < kAlertCount; ++i) {
        if (checked(w.alerts[i])) mask |= uint8_t(1u << i);
    }
    draft.prefs.alerts = mask;
#ifdef NUROS_BOARD_AUDIO
    draft.prefs.muted = checked(w.muted);
    draft.prefs.volume = uint8_t(lv_slider_get_value(w.volume));
    draft.prefs.streaming = checked(w.stream);
    draft.prefs.downloads = checked(w.download);
#endif
    return Text::Count;
}

// ---------------------------------------------------------------------------
// Display
// ---------------------------------------------------------------------------
Text collect_display();

void theme_changed(lv_event_t *)
{
    collect_display();
    show(Page::Display);  // Preview the theme immediately.
}

void brightness_changed(lv_event_t *event)
{
    draft.prefs.brightness = uint8_t(lv_slider_get_value(lv_event_get_target_obj(event)));
}

void build_display(lv_obj_t *body)
{
    const Preferences &p = draft.prefs;
    section(body, Text::Appearance);
    theme_map[0] = t(Text::ThemeAuto);
    theme_map[1] = t(Text::ThemeDark);
    theme_map[2] = t(Text::ThemeLight);
    theme_map[3] = "";
    w.theme = segmented(body, theme_map, p.theme < 3 ? p.theme : 0);
    lv_obj_add_event_cb(w.theme, theme_changed, LV_EVENT_VALUE_CHANGED, nullptr);
    wrapped_text(body, t(Text::ThemeHint), &style_muted);

    w.twelve = switch_row(body, t(Text::Format), p.twelve_hour);
    w.brightness = slider_card(body, Text::Brightness, kMinimumBrightness, 100, p.brightness);
    lv_obj_add_event_cb(w.brightness, brightness_changed, LV_EVENT_VALUE_CHANGED, nullptr);

    lv_obj_t *idle_box = card(body);
    text(idle_box, t(Text::Idle), &style_muted);
    char options[160];
    options[0] = 0;
    unsigned selected = 0;
    for (int i = 0; i < kIdleChoiceCount; ++i) {
        const size_t used = std::strlen(options);
        if (kIdleChoices[i] == 0) snprintf(options + used, sizeof(options) - used, "%s", t(Text::Never));
        else snprintf(options + used, sizeof(options) - used, "\n%u %s", kIdleChoices[i], t(Text::MinutesShort));
        if (kIdleChoices[i] <= p.idle_minutes) selected = unsigned(i);
    }
    w.idle = dropdown(idle_box, options, selected);
}

Text collect_display()
{
    draft.prefs.theme = uint8_t(segmented_value(w.theme, 3));
    draft.prefs.twelve_hour = checked(w.twelve);
    draft.prefs.brightness = uint8_t(lv_slider_get_value(w.brightness));
    const unsigned idle = lv_dropdown_get_selected(w.idle);
    draft.prefs.idle_minutes = idle < unsigned(kIdleChoiceCount) ? kIdleChoices[idle] : 0;
    return Text::Count;
}

// ---------------------------------------------------------------------------
// Wi-Fi: network list, joining and status
// ---------------------------------------------------------------------------
constexpr uint32_t kRescanMs = 20000;  // Automatic rescan while the list is open
Network shown_networks[kMaxNetworks];  // Rows of the list, stable while it is shown
uint8_t shown_count;
uint32_t network_signature;  // State the list was built from
uint32_t scan_requested_ms;
bool scan_requested;
bool wifi_built_on, wifi_built_connected;
char join_ssid[33];  // Network being joined
bool join_hidden;    // The join page asks for the network name
bool join_sent;      // A join request was sent; its outcome is pending
bool join_counted;   // join_base holds the count of joins when the request completed
uint8_t join_base;

Text error_text(WifiError error)
{
    switch (error) {
    case WifiError::WrongPassword: return Text::WrongPassword;
    case WifiError::NotFound: return Text::NetworkNotFound;
    case WifiError::NoAddress: return Text::NoAddress;
    case WifiError::Failed: return Text::ConnectFailed;
    case WifiError::None: break;
    }
    return Text::NotConnected;
}

Text reach_text(Reach reach)
{
    if (reach == Reach::Online) return Text::InternetOk;
    if (reach == Reach::Offline) return Text::InternetNone;
    return Text::InternetChecking;
}

bool current_network(const char *ssid) { return state.wifi.ssid[0] && std::strcmp(ssid, state.wifi.ssid) == 0; }

// "Connected · Internet available", "Connecting…", an error or "Not connected".
void connection_text(char *out, size_t size)
{
    const WifiInfo &wifi = state.wifi;
    if (wifi.state == WifiState::Connected) snprintf(out, size, "%s · %s", t(Text::Online), t(reach_text(wifi.reach)));
    else if (wifi.state == WifiState::Connecting) snprintf(out, size, "%s", t(Text::Connecting));
    else snprintf(out, size, "%s", t(error_text(wifi.error)));
}

void request_scan()
{
    post(Request::WifiScan);
    scan_requested = true;
    scan_requested_ms = lv_tick_get();
}

// Four bars from the signal strength in dBm.
void signal_bars(lv_obj_t *parent, int8_t rssi)
{
    const int level = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -75 ? 2 : 1;
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 28, 22);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(box, 2, 0);
    lv_obj_set_style_base_dir(box, LV_BASE_DIR_LTR, 0);
    lv_obj_set_clickable(box, false);
    lv_obj_set_scrollable(box, false);
    for (int i = 0; i < 4; ++i) {
        lv_obj_t *bar = lv_obj_create(box);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 4, 6 + i * 5);
        lv_obj_set_style_radius(bar, 1, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, i < level ? palette.accent : palette.surface_alt, 0);
        lv_obj_set_clickable(bar, false);
    }
}

uint32_t list_signature()
{
    const WifiInfo &wifi = state.wifi;
    return uint32_t(wifi.scans) | uint32_t(wifi.state) << 8 | uint32_t(wifi.error) << 12 |
           uint32_t(wifi.reach) << 16 | uint32_t(wifi.scanning) << 20 | uint32_t(uint8_t(wifi.ssid[0])) << 24;
}

void open_join(const char *ssid, bool hidden)
{
    snprintf(join_ssid, sizeof(join_ssid), "%s", ssid);
    join_hidden = hidden;
    show(Page::WifiJoin);
}

bool start_join(const char *ssid, const char *password)
{
    std::memset(&draft.credentials, 0, sizeof(draft.credentials));
    snprintf(draft.credentials.ssid, sizeof(draft.credentials.ssid), "%s", ssid);
    snprintf(draft.credentials.password, sizeof(draft.credentials.password), "%s", password);
    if (!send(Request::WifiConnect)) return false;  // send() wipes the draft credentials
    snprintf(join_ssid, sizeof(join_ssid), "%s", ssid);
    join_sent = true;
    join_counted = false;
    return true;
}

void network_clicked(lv_event_t *event)
{
    const auto index = size_t(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    if (index >= shown_count || busy()) return;
    const Network &network = shown_networks[index];
    if (current_network(network.ssid) && state.wifi.state != WifiState::Idle) return;
    if (network.secure) open_join(network.ssid, false);
    else start_join(network.ssid, "");
}

void other_network_clicked(lv_event_t *) { open_join("", true); }

void fill_networks()
{
    lv_obj_clean(w.networks);
    network_signature = list_signature();
    const WifiInfo &wifi = state.wifi;
    shown_count = 0;
    // The configured network first, even when this scan did not list it.
    if (wifi.ssid[0]) {
        Network &first = shown_networks[shown_count++];
        first = {};
        snprintf(first.ssid, sizeof(first.ssid), "%s", wifi.ssid);
        first.secure = true;
        first.rssi = wifi.rssi;
        for (uint8_t i = 0; i < wifi.count; ++i) {
            if (current_network(wifi.networks[i].ssid)) first = wifi.networks[i];
        }
    }
    for (uint8_t i = 0; i < wifi.count && shown_count < kMaxNetworks; ++i) {
        if (!current_network(wifi.networks[i].ssid)) shown_networks[shown_count++] = wifi.networks[i];
    }
    if (!shown_count) {
        const bool searching = wifi.scanning || !wifi.scans;
        wrapped_text(w.networks, t(searching ? Text::Scanning : Text::NoNetworks), &style_muted);
    }
    for (uint8_t i = 0; i < shown_count; ++i) {
        const Network &network = shown_networks[i];
        const bool current = current_network(network.ssid);
        char status[96];
        if (current) connection_text(status, sizeof(status));
        else snprintf(status, sizeof(status), "%s", t(network.secure ? Text::Secured : Text::OpenNetwork));
        lv_obj_t *item = list_row(w.networks, LV_SYMBOL_WIFI, network.ssid, status, network_clicked,
                                  reinterpret_cast<void *>(uintptr_t(i)));
        if (network.rssi) signal_bars(item, network.rssi);
        if (current) {
            lv_obj_add_style(item, &style_current, LV_PART_MAIN);
            if (wifi.state == WifiState::Idle && wifi.error != WifiError::None) {
                lv_obj_set_style_text_color(lv_obj_get_child(lv_obj_get_child(item, 1), 1), palette.danger, 0);
            }
        }
    }
    list_row(w.networks, LV_SYMBOL_PLUS, t(Text::OtherNetwork), nullptr, other_network_clicked, nullptr);
}

void wifi_toggled(lv_event_t *event)
{
    lv_obj_t *toggle = lv_event_get_target_obj(event);
    if (!send(Request::WifiEnable, 0, checked(toggle))) {
        // Busy: show the unchanged state again.
        if (state.prefs.wifi) lv_obj_add_state(toggle, LV_STATE_CHECKED);
        else lv_obj_remove_state(toggle, LV_STATE_CHECKED);
    }
}

void rescan_clicked(lv_event_t *) { request_scan(); }
void forget_clicked(lv_event_t *) { send(Request::WifiForget); }

void build_wifi(lv_obj_t *body)
{
    const bool on = wizard || state.prefs.wifi;
    wifi_built_on = on;
    wifi_built_connected = state.wifi.state == WifiState::Connected;
    lv_obj_set_style_pad_row(body, 8, 0);
    if (wizard) {
        text(body, t(Text::JoinWifi), &style_heading);
    } else {
        lv_obj_t *toggle = switch_row(body, t(Text::WifiEnable), on);
        lv_obj_add_event_cb(toggle, wifi_toggled, LV_EVENT_VALUE_CHANGED, nullptr);
        if (!on) {
            wrapped_text(body, t(Text::WifiOffHint), &style_muted);
            return;
        }
        w.wifi_status = wrapped_text(body, "", &style_muted);
    }
    lv_obj_t *head = row(body, 8);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    text(head, t(Text::Networks), &style_muted);
    icon_button(head, LV_SYMBOL_REFRESH, rescan_clicked);
    w.networks = column(body, 8);
    lv_obj_set_width(w.networks, lv_pct(100));
    fill_networks();
    if (!wizard && state.wifi.ssid[0]) {
        lv_obj_t *forget = button(body, t(Text::ForgetNetwork), forget_clicked, nullptr, &style_button_secondary);
        lv_obj_set_width(forget, lv_pct(100));
    }
    // Below the list, so the networks are visible without scrolling.
    if (wizard) wrapped_text(body, t(Text::WifiSetupHint), &style_muted);
    if (state.wifi_saved) wrapped_text(body, t(Text::SavedSecurely), &style_muted);
    else if (!state.wifi_persistent) wrapped_text(body, t(Text::SavedUntilRestart), &style_muted);
    if (!scan_requested || lv_tick_elaps(scan_requested_ms) > 5000) request_scan();
}

// Finishes a join: success leaves the page (setup continues to the summary),
// a failure explains itself. Runs on the list and on the join page.
bool check_join()
{
    if (!join_sent || busy()) return false;
    const WifiInfo &wifi = state.wifi;
    // The first snapshot after the request completed gives the reference: the
    // station counts the join only when it ends.
    if (!join_counted) {
        join_counted = true;
        join_base = wifi.joins;
        return false;
    }
    if (wifi.joins == join_base) {
        // Abandoned: Wi-Fi turned off or the network forgotten.
        if (wifi.state == WifiState::Off || (wifi.state == WifiState::Idle && !wifi.ssid[0])) join_sent = false;
        return false;
    }
    join_sent = false;
    if (wifi.join_error == WifiError::None) {
        toast(Text::Online);
        if (wizard) wizard_goto(Page::Summary);
        else show(Page::Wifi);
        return true;
    }
    // A failed join may have returned to the previous network.
    if (page == Page::WifiJoin && w.join_status) {
        set_text(w.join_status, t(error_text(wifi.join_error)));
        lv_obj_set_style_text_color(w.join_status, palette.danger, 0);
        lv_obj_remove_state(w.join_button, LV_STATE_DISABLED);
    } else {
        toast(error_text(wifi.join_error), true);
    }
    return false;
}

void refresh_wifi()
{
    if (check_join() || page != Page::Wifi) return;
    const bool on = wizard || state.prefs.wifi;
    const bool connected = state.wifi.state == WifiState::Connected;
    // The switch, the forget action and the setup footer follow the state.
    if (on != wifi_built_on || connected != wifi_built_connected) {
        show(Page::Wifi);
        return;
    }
    if (!on) return;
    if (w.wifi_status) {
        char status[96];
        connection_text(status, sizeof(status));
        set_text(w.wifi_status, status);
    }
    if (list_signature() != network_signature) fill_networks();
    if (!state.wifi.scanning && lv_tick_elaps(scan_requested_ms) > kRescanMs) request_scan();
}

void toggle_password(lv_event_t *event)
{
    const bool hidden = lv_textarea_get_password_mode(w.password);
    lv_textarea_set_password_mode(w.password, !hidden);
    lv_obj_t *icon = lv_obj_get_child(lv_event_get_current_target_obj(event), 0);
    if (icon) lv_label_set_text(icon, hidden ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
}

bool hex_key(const char *text)
{
    for (; *text; ++text) {
        const char c = *text;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    return true;
}

void join_clicked(lv_event_t *)
{
    if (join_sent) return;
    const char *ssid = join_hidden ? lv_textarea_get_text(w.ssid) : join_ssid;
    const char *password = lv_textarea_get_text(w.password);
    const size_t ssid_length = std::strlen(ssid);
    const size_t length = std::strlen(password);
    if (!ssid_length || ssid_length > 32) {
        toast(Text::Invalid, true);
        return;
    }
    // WPA2/WPA3 personal: 8-63 characters, or a 64-digit hexadecimal key.
    // Only a hidden network may be open.
    if ((length || !join_hidden) && (length < 8 || length > 64 || (length == 64 && !hex_key(password)))) {
        toast(Text::PasswordShort, true);
        return;
    }
    if (!start_join(ssid, password)) return;
    set_text(w.join_status, t(Text::Connecting));
    lv_obj_set_style_text_color(w.join_status, palette.muted, 0);
    lv_obj_set_hidden(w.join_status, false);
    lv_obj_add_state(w.join_button, LV_STATE_DISABLED);
}

void build_join(lv_obj_t *body)
{
    lv_obj_t *box = card(body);
    if (join_hidden) {
        w.ssid = field(box, t(Text::SSID), join_ssid, 32, false);
    } else {
        lv_obj_t *name = text(box, join_ssid, &style_heading);
        lv_obj_set_width(name, lv_pct(100));
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        text(box, t(Text::Secured), &style_muted);
    }
    text(box, t(Text::Password), &style_muted);
    lv_obj_t *line = row(box, 8);
    w.password = lv_textarea_create(line);
    lv_textarea_set_one_line(w.password, true);
    lv_textarea_set_max_length(w.password, 64);
    lv_textarea_set_password_mode(w.password, true);
    lv_textarea_set_password_show_time(w.password, 0);
    lv_obj_set_flex_grow(w.password, 1);
    lv_obj_add_style(w.password, &style_input, LV_PART_MAIN);
    lv_obj_set_style_border_color(w.password, palette.accent, LV_STATE_FOCUSED);
    attach_keyboard(w.password, false);
    lv_obj_add_event_cb(w.password, join_clicked, LV_EVENT_READY, nullptr);
    icon_button(line, LV_SYMBOL_EYE_OPEN, toggle_password);
    w.join_status = wrapped_text(body, "", &style_muted);
    lv_obj_set_hidden(w.join_status, !join_sent);
    if (join_sent) set_text(w.join_status, t(Text::Connecting));
    w.join_button = button(body, t(Text::Connect), join_clicked);
    lv_obj_set_width(w.join_button, lv_pct(100));
    if (join_sent) lv_obj_add_state(w.join_button, LV_STATE_DISABLED);
    show_keyboard(join_hidden ? w.ssid : w.password, false);
}

// ---------------------------------------------------------------------------
// Device and factory reset
// ---------------------------------------------------------------------------
void open_reset(lv_event_t *) { show(Page::Reset); }
void open_format(lv_event_t *) { show(Page::Format); }

lv_obj_t *info_line(lv_obj_t *parent, Text label, const char *value)
{
    lv_obj_t *line = row(parent, 8);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    text(line, t(label), &style_muted);
    return text(line, value);
}

void build_device(lv_obj_t *body)
{
    lv_obj_t *about = card(body);
    info_line(about, Text::Firmware, esp_app_get_description()->version);
    info_line(about, Text::Profile, NUROS_PROFILE_NAME);

    lv_obj_t *storage = card(body);
    text(storage, t(Text::SdCard), &style_muted);
    w.media = wrapped_text(storage, "");
    format_requested = false;
    device_formattable = sd_can_format(state.storage.state, state.storage.fault);
    if (device_formattable) lv_obj_set_style_text_color(w.media, palette.danger, 0);
    lv_obj_t *actions = row(storage, kGap);
    lv_obj_set_style_pad_top(actions, 4, 0);
    lv_obj_t *rescan = button(actions, t(Text::Rescan), media_action,
                              reinterpret_cast<void *>(intptr_t(Request::Rescan)), &style_button_secondary);
    lv_obj_set_flex_grow(rescan, 1);
    if (device_formattable) {
        lv_obj_t *format = button(actions, t(Text::FormatCard), open_format, nullptr, &style_button_danger);
        lv_obj_set_flex_grow(format, 1);
    }

    lv_obj_t *reset = button(body, t(Text::Reset), open_reset, nullptr, &style_button_danger);
    lv_obj_set_width(reset, lv_pct(100));
}

void confirm_reset(lv_event_t *) { send(Request::Reset); }
void cancel_reset(lv_event_t *) { show(Page::Device); }

void build_reset(lv_obj_t *body)
{
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *icon = text(body, LV_SYMBOL_WARNING, &style_heading);
    lv_obj_set_style_text_color(icon, palette.danger, 0);
    lv_obj_t *title = wrapped_text(body, t(Text::Confirm), &style_heading);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *hint = wrapped_text(body, t(Text::ResetHint), &style_muted);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *actions = row(body, kGap);
    lv_obj_set_style_pad_top(actions, 12, 0);
    lv_obj_t *cancel = button(actions, t(Text::Cancel), cancel_reset, nullptr, &style_button_secondary);
    lv_obj_set_flex_grow(cancel, 1);
    lv_obj_t *confirm = button(actions, t(Text::Reset), confirm_reset, nullptr, &style_button_danger);
    lv_obj_set_flex_grow(confirm, 1);
}

// ---------------------------------------------------------------------------
// SD card format: confirmation, then progress until the manager reports
// ---------------------------------------------------------------------------
void confirm_format(lv_event_t *)
{
    if (format_requested) return;
    if (send(Request::FormatCard, format_token)) {
        format_requested = true;
        show(Page::Format);
    }
}

void cancel_format(lv_event_t *) { show(Page::Device); }

lv_obj_t *centered(lv_obj_t *label)
{
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    return label;
}

void build_format(lv_obj_t *body)
{
    const StorageInfo &sd = state.storage;
    char size[24];
    storage_size_text(size, sizeof(size), sd.card_bytes);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    format_view_busy = format_requested || sd.state == SdState::Formatting;
    if (format_view_busy) {
        lv_obj_t *spinner = lv_spinner_create(body);
        lv_spinner_set_anim_params(spinner, 1000, 240);
        lv_obj_set_size(spinner, 88, 88);
        lv_obj_set_style_arc_width(spinner, 8, LV_PART_MAIN);
        lv_obj_set_style_arc_width(spinner, 8, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(spinner, palette.surface_alt, LV_PART_MAIN);
        lv_obj_set_style_arc_color(spinner, palette.accent, LV_PART_INDICATOR);
        lv_obj_set_style_margin_bottom(spinner, 8, 0);
        centered(wrapped_text(body, t(Text::Formatting), &style_heading));
        if (size[0]) lv_obj_set_style_base_dir(text(body, size, &style_muted), LV_BASE_DIR_LTR, 0);
        return;
    }
    // Bind the confirmation to the card evaluation shown here.
    format_token = sd.card_token;
    format_baseline = sd.formats;
    icon_badge(body, LV_SYMBOL_SD_CARD, palette.danger);
    centered(wrapped_text(body, t(Text::FormatConfirm), &style_heading));
    lv_obj_t *about = card(body);
    lv_obj_set_style_pad_row(about, 6, 0);
    lv_obj_set_style_base_dir(info_line(about, Text::SdCard, size[0] ? size : "-"), LV_BASE_DIR_LTR, 0);
    lv_obj_t *fault = wrapped_text(about, t(storage_fault_text(sd)));
    lv_obj_set_style_text_color(fault, palette.danger, 0);
    centered(wrapped_text(body, t(Text::FormatHint), &style_muted));
    lv_obj_t *actions = row(body, kGap);
    lv_obj_set_style_pad_top(actions, 8, 0);
    lv_obj_t *cancel = button(actions, t(Text::Cancel), cancel_format, nullptr, &style_button_secondary);
    lv_obj_set_flex_grow(cancel, 1);
    lv_obj_t *confirm = button(actions, t(Text::FormatCard), confirm_format, nullptr, &style_button_danger);
    lv_obj_set_flex_grow(confirm, 1);
}

void refresh_format()
{
    const StorageInfo &sd = state.storage;
    if ((format_requested || format_view_busy) && sd.formats != format_baseline) {
        format_requested = false;
        toast(sd.format_ok ? Text::Formatted : Text::FormatFailed, !sd.format_ok);
        show(Page::Device);
        return;
    }
    const bool busy = format_requested || sd.state == SdState::Formatting;
    if (busy != format_view_busy) {
        show(Page::Format);
    } else if (!busy && (!sd_can_format(sd.state, sd.fault) || sd.card_token != format_token)) {
        show(Page::Device);  // Card removed, replaced or re-evaluated: ask again from there.
    }
}

// ---------------------------------------------------------------------------
// Setup summary: detected or chosen values, each opening its page
// ---------------------------------------------------------------------------
uint32_t summary_signature;
bool summary_detected;  // Detection was started once in this setup

uint32_t summary_state()
{
    return uint32_t(state.clock_ok) | uint32_t(state.time_source) << 1 | uint32_t(state.online) << 4 |
           uint32_t(state.wifi.reach) << 5 | uint32_t(state.locate.state) << 8 | uint32_t(detect_requested) << 12;
}

void open_from_summary(lv_event_t *event)
{
    show(static_cast<Page>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event))));
}

void summary_row(lv_obj_t *body, const char *icon, Text title, const char *value, Page target, bool attention)
{
    void *page_data = reinterpret_cast<void *>(uintptr_t(target));
    lv_obj_t *item = list_row(body, icon, t(title), value, open_from_summary, page_data);
    text(item, locale_rtl(draft.prefs.locale) ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT, &style_muted);
    if (attention) lv_obj_set_style_text_color(lv_obj_get_child(lv_obj_get_child(item, 1), 1), palette.danger, 0);
}

void build_summary(lv_obj_t *body)
{
    // Detect once per setup as soon as the device is online.
    if (!summary_detected && state.online && position_source != Source::Manual) {
        summary_detected = true;
        request_detection(false);
    }
    summary_signature = summary_state();
    lv_obj_set_style_pad_row(body, 8, 0);
    text(body, t(Text::AlmostDone), &style_heading);
    wrapped_text(body, t(Text::ReviewHint), &style_muted);

    char value[96];
    bool attention = false;
    if (detect_requested) {
        snprintf(value, sizeof(value), "%s", t(Text::Detecting));
    } else if (position_known()) {
        place_text(value, sizeof(value));
    } else {
        snprintf(value, sizeof(value), "%s", t(detect_failed ? Text::LocationNotFound : Text::NotSet));
        attention = true;
    }
    summary_row(body, LV_SYMBOL_GPS, Text::Location, value, Page::Location, attention);

    const Zone *zone = zone_find(draft.prefs.zone);
    summary_row(body, LV_SYMBOL_LIST, Text::Zone, zone ? zone->name : t(Text::CustomZone), Page::Zone,
                zone && zone->irregular);

    attention = false;
    if (draft.manual) {
        snprintf(value, sizeof(value), "%s", t(Text::TimeManual));
    } else if (state.clock_ok) {
        snprintf(value, sizeof(value), "%s", time_source_text(state.time_source));
    } else if (state.online && state.wifi.reach != Reach::Offline) {
        snprintf(value, sizeof(value), "%s", t(Text::WaitingTime));
    } else {
        snprintf(value, sizeof(value), "%s", t(Text::SetClock));
        attention = true;
    }
    summary_row(body, LV_SYMBOL_LOOP, Text::DateTime, value, Page::DateTime, attention);

    const PrayerSettings &prayer = draft.prefs.prayer;
    snprintf(value, sizeof(value), "%s · %s %s", method_name(prayer.calculation_method), t(Text::Asr),
             t(prayer.asr_school == AsrSchool::Hanafi ? Text::Hanafi : Text::Standard));
    summary_row(body, LV_SYMBOL_BARS, Text::Method, value, Page::Prayer, false);
}

void refresh_summary()
{
    if (detection_finished() || summary_state() != summary_signature) show(Page::Summary);
}

}  // namespace

Text page_title(Page target)
{
    switch (target) {
    case Page::Home: return Text::Prayers;
    case Page::Menu: return Text::Settings;
    case Page::Language: return Text::Language;
    case Page::Location: return Text::Location;
    case Page::DateTime: return Text::DateTime;
    case Page::Prayer: return Text::PrayerSettings;
    case Page::Adjustments: return Text::Offsets;
    case Page::Alerts: return Text::Audio;
    case Page::Display: return Text::Display;
    case Page::Wifi: return Text::Wifi;
    case Page::Device: return Text::Device;
    case Page::Reset: return Text::Reset;
    case Page::Format: return Text::FormatCard;
    case Page::Adhan: return picker_fajr ? Text::FajrAdhan : Text::Adhan;
    case Page::WifiJoin: return join_hidden ? Text::OtherNetwork : Text::JoinWifi;
    case Page::Zone: return Text::Zone;
    case Page::Summary: return Text::Setup;
    }
    return Text::Settings;
}

bool page_is_editor(Page target)
{
    switch (target) {
    case Page::Location:
    case Page::DateTime:
    case Page::Prayer:
    case Page::Adjustments:
    case Page::Alerts:
    case Page::Display:
    case Page::Language: return true;
    default: return false;  // Menus, actions, pickers and Wi-Fi (which acts at once)
    }
}

bool settings_busy()
{
    return page == Page::Format && (format_requested || state.storage.state == SdState::Formatting);
}

Text storage_fault_text(const StorageInfo &info)
{
    if (info.fault == SdFault::NoFilesystem) return Text::SdUnsupported;
    if (info.fault == SdFault::FormatFailed) return Text::FormatFailed;
    return Text::SdDamaged;
}

void storage_size_text(char *out, size_t size, uint64_t bytes)
{
    // Decimal units, as printed on cards, so the user recognizes the card.
    if (!bytes) {
        out[0] = 0;
    } else if (bytes >= 1000000000ull) {
        const unsigned long long tenths = (bytes + 50000000ull) / 100000000ull;
        snprintf(out, size, "%llu.%llu GB", tenths / 10, tenths % 10);
    } else {
        snprintf(out, size, "%llu MB", (unsigned long long)((bytes + 500000ull) / 1000000ull));
    }
}

void settings_select_picker(bool fajr)
{
    picker_fajr = fajr;
    picker_region = -1;
    preview_sent = preview_offline = false;
}

void settings_wizard_start()
{
    position_source = position_known() ? Source::Manual : Source::None;
    zone_touched = method_touched = coords_open = false;
    detect_requested = detect_forced = detect_failed = summary_detected = false;
    join_sent = false;
}

Text settings_wizard_missing()
{
    if (!position_known()) return Text::NeedLocation;
    if (!state.clock_ok && !draft.manual) return Text::NeedClock;
    return Text::Count;
}

void settings_reset_state()
{
    if (!wizard) {
        position_source = Source::Manual;
        coords_open = detect_requested = detect_forced = detect_failed = false;
    }
    time_dirty = false;
    picker_region = -1;
    picker_fajr = false;
    preview_sent = preview_offline = false;
}

void settings_build(Page target, lv_obj_t *body)
{
    w = {};
    stepper_count = 0;
    switch (target) {
    case Page::Menu: build_menu(body); break;
    case Page::Language: build_language(body); break;
    case Page::Location: build_location(body); break;
    case Page::DateTime: build_datetime(body); break;
    case Page::Prayer: build_prayer(body); break;
    case Page::Adjustments: build_adjustments(body); break;
    case Page::Alerts: build_alerts(body); break;
    case Page::Display: build_display(body); break;
    case Page::Wifi: build_wifi(body); break;
    case Page::Device: build_device(body); break;
    case Page::Reset: build_reset(body); break;
    case Page::Format: build_format(body); break;
    case Page::Adhan: build_adhan(body); break;
    case Page::WifiJoin: build_join(body); break;
    case Page::Zone: build_zone(body); break;
    case Page::Summary: build_summary(body); break;
    case Page::Home: break;
    }
    settings_refresh(target);
}

Text settings_collect(Page target)
{
    switch (target) {
    case Page::Location: return collect_location();
    case Page::DateTime: return collect_datetime();
    case Page::Prayer:
        if (wizard) method_touched = true;
        return collect_prayer();
    case Page::Adjustments: return collect_adjustments();
    case Page::Alerts: return collect_alerts();
    case Page::Display: return collect_display();
    default: return Text::Count;  // Language and the pickers edit the draft directly.
    }
}

void settings_refresh(Page target)
{
    char buffer[160];
    if (target == Page::Format) {
        refresh_format();
        return;
    }
    if (target == Page::Device && device_formattable != sd_can_format(state.storage.state, state.storage.fault)) {
        show(Page::Device);  // Add or remove the format action
        return;
    }
    if (w.media && (target == Page::Device || target == Page::Alerts)) {
        storage_text(buffer, sizeof(buffer));
        set_text(w.media, buffer);
    }
    if (target == Page::Alerts && w.adhan_status) {
        adhan_status_text(buffer, sizeof(buffer));
        set_text(w.adhan_status, buffer);
        if (lv_obj_is_hidden(w.adhan_status) != !buffer[0]) lv_obj_set_hidden(w.adhan_status, !buffer[0]);
        const bool loading = buffer[0] && state.media.state == MediaState::Downloading;
        if (lv_obj_is_hidden(w.adhan_progress) == loading) lv_obj_set_hidden(w.adhan_progress, !loading);
        if (loading) lv_bar_set_value(w.adhan_progress, state.media.percent, LV_ANIM_OFF);
    }
    if (target == Page::Adhan && w.preview_status) {
        const MediaInfo &m = state.media;
        const bool playing = m.state == MediaState::Playing && m.previewing;
        Text note = Text::PreviewHint;
        if (playing) note = Text::Playing;
        else if (preview_offline) note = Text::PreviewOffline;
        else if (preview_sent && m.previews != preview_base && m.preview_failed) note = Text::PreviewFailed;
        set_text(w.preview_status, t(note));
        if (lv_obj_is_hidden(w.preview_stop) == playing) lv_obj_set_hidden(w.preview_stop, !playing);
    }
    if (target == Page::Menu) refresh_menu();
    if (target == Page::Wifi || target == Page::WifiJoin) refresh_wifi();
    if (target == Page::Location) refresh_location();
    if (target == Page::Summary) refresh_summary();
    if (target == Page::DateTime && w.time_status) {
        set_text(w.time_status, time_source_text(state.time_source));
    }
}

}  // namespace nuros::ui
