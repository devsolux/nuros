// Home screen: the prayer-time widget. Layout for the 480 x 480 panel:
//   status bar (weekday, date, connectivity, settings)
//   large clock, Hijri date and Qiyam
//   next-prayer card with countdown and progress
//   2 x 3 grid of the daily boundaries, highlighting the current and next prayer
//
// Numbers (times, dates) live in their own left-to-right labels; flex rows
// mirror the arrangement for right-to-left locales.

#include <cstdio>
#include "ui.h"

namespace nuros::ui {
namespace {

constexpr int kTileCount = 6;  // Fajr through Isha
constexpr int kTileWidth = (kScreenSize - 2 * kPad - 2 * kGap) / 3;
constexpr int kQiyam = static_cast<int>(PrayerTimeSlot::Qiyam);
constexpr int kSunrise = static_cast<int>(PrayerTimeSlot::Sunrise);

const Text kSlotNames[kPrayerTimeSlotCount] = {Text::Fajr, Text::Sunrise, Text::Dhuhr, Text::Asr,
                                               Text::Maghrib, Text::Isha, Text::Qiyam};

enum class CardMode : uint8_t { None, Countdown, NeedClock, Unavailable };

struct HomeWidgets {
    lv_obj_t *weekday, *date, *wifi, *sd, *warning;
    lv_obj_t *clock, *period;
    lv_obj_t *hijri, *qiyam_group, *qiyam_time;
    lv_obj_t *countdown_group, *next_name, *countdown, *next_time, *progress;
    lv_obj_t *notice_group, *notice_text, *notice_button_label;
    lv_obj_t *tiles[kTileCount], *tile_times[kTileCount], *tile_periods[kTileCount];
    CardMode mode;
    int highlighted_current, highlighted_next;
    int online, clock_ok;  // Last applied colors; -1 = unknown
} w;

// Style changes invalidate the object, so apply them only when they change.
void set_hidden(lv_obj_t *obj, bool hidden)
{
    if (lv_obj_is_hidden(obj) != hidden) lv_obj_set_hidden(obj, hidden);
}

void open_settings(lv_event_t *) { open_editor(Page::Menu, Page::Menu); }

void notice_action(lv_event_t *)
{
    open_editor(w.mode == CardMode::NeedClock ? Page::DateTime : Page::Location, Page::Home);
}

lv_obj_t *ltr_text(lv_obj_t *parent, const char *value, const lv_style_t *style = nullptr)
{
    lv_obj_t *label = text(parent, value, style);
    lv_obj_set_style_base_dir(label, LV_BASE_DIR_LTR, 0);
    return label;
}

lv_obj_t *status_icon(lv_obj_t *parent, const char *symbol)
{
    lv_obj_t *icon = text(parent, symbol);
    lv_obj_set_style_text_font(icon, &font_body, 0);
    lv_obj_set_hidden(icon, true);
    return icon;
}

void build_status_bar(lv_obj_t *parent)
{
    lv_obj_t *bar = row(parent, 10);
    lv_obj_set_height(bar, 52);
    w.weekday = text(bar, "");
    w.date = ltr_text(bar, "", &style_muted);
    lv_obj_t *spacer = lv_obj_create(bar);
    lv_obj_remove_style_all(spacer);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_set_clickable(spacer, false);
    w.warning = status_icon(bar, LV_SYMBOL_WARNING);
    lv_obj_set_style_text_color(w.warning, palette.danger, 0);
    w.sd = status_icon(bar, LV_SYMBOL_SD_CARD);
    lv_obj_set_style_text_color(w.sd, palette.muted, 0);
    w.wifi = status_icon(bar, LV_SYMBOL_WIFI);
    icon_button(bar, LV_SYMBOL_SETTINGS, open_settings);
}

void build_clock(lv_obj_t *parent)
{
    lv_obj_t *line = row(parent, 8);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_base_dir(line, LV_BASE_DIR_LTR, 0);  // Digits keep their order in every locale.
    w.clock = text(line, "--:--");
    lv_obj_set_style_text_font(w.clock, font_clock, 0);
    w.period = text(line, "", &style_muted);
    lv_obj_set_style_text_font(w.period, &font_heading, 0);
    lv_obj_set_style_pad_bottom(w.period, 4, 0);

    lv_obj_t *info = row(parent, 8);
    lv_obj_set_flex_align(info, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_height(info, font_body.line_height);
    w.hijri = text(info, "", &style_muted);
    w.qiyam_group = row(info, 6);
    lv_obj_set_width(w.qiyam_group, LV_SIZE_CONTENT);
    text(w.qiyam_group, "\u00B7", &style_muted);
    text(w.qiyam_group, t(Text::Qiyam), &style_muted);
    w.qiyam_time = ltr_text(w.qiyam_group, "", &style_muted);
}

void build_next_card(lv_obj_t *parent)
{
    lv_obj_t *box = card(parent);
    lv_obj_set_height(box, 108);
    lv_obj_set_style_pad_row(box, 6, 0);

    w.countdown_group = column(box, 6);
    lv_obj_t *top = row(w.countdown_group, 8);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *left = column(top, 0);
    lv_obj_set_width(left, LV_SIZE_CONTENT);
    text(left, t(Text::Next), &style_muted);
    w.next_name = text(left, "", &style_heading);
    lv_obj_t *right = column(top, 0);
    lv_obj_set_width(right, LV_SIZE_CONTENT);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    w.next_time = ltr_text(right, "", &style_muted);
    w.countdown = ltr_text(right, "", &style_heading);
    lv_obj_set_style_text_color(w.countdown, palette.accent, 0);

    w.progress = lv_bar_create(w.countdown_group);
    lv_obj_set_size(w.progress, lv_pct(100), 6);
    lv_bar_set_range(w.progress, 0, 1000);
    lv_obj_set_style_bg_color(w.progress, palette.surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(w.progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(w.progress, palette.accent, LV_PART_INDICATOR);

    w.notice_group = row(box, 12);
    lv_obj_set_flex_align(w.notice_group, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_height(w.notice_group, lv_pct(100));
    w.notice_text = text(w.notice_group, "", &style_heading);
    lv_obj_set_flex_grow(w.notice_text, 1);
    lv_label_set_long_mode(w.notice_text, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_t *action = button(w.notice_group, "", notice_action);
    w.notice_button_label = lv_obj_get_child(action, 0);
    lv_obj_set_hidden(w.notice_group, true);
}

void build_tiles(lv_obj_t *parent)
{
    lv_obj_t *grid = row(parent, kGap);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(grid, kGap, 0);
    for (int i = 0; i < kTileCount; ++i) {
        lv_obj_t *tile = card(grid);
        lv_obj_set_width(tile, kTileWidth);
        lv_obj_set_style_pad_ver(tile, 4, 0);
        lv_obj_set_style_pad_hor(tile, 6, 0);
        lv_obj_set_style_pad_row(tile, 0, 0);
        lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *name = text(tile, t(kSlotNames[i]), &style_muted);
        lv_obj_set_size(name, lv_pct(100), font_body.line_height);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_t *time = row(tile, 4);
        lv_obj_set_width(time, LV_SIZE_CONTENT);
        lv_obj_set_flex_align(time, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
        lv_obj_set_style_base_dir(time, LV_BASE_DIR_LTR, 0);
        w.tile_times[i] = text(time, "--:--", &style_heading);
        w.tile_periods[i] = text(time, "", &style_muted);
        lv_obj_set_style_pad_bottom(w.tile_periods[i], 4, 0);
        w.tiles[i] = tile;
    }
}

void set_card_mode(CardMode mode)
{
    if (mode == w.mode) return;
    w.mode = mode;
    const bool countdown = mode == CardMode::Countdown;
    lv_obj_set_hidden(w.countdown_group, !countdown);
    lv_obj_set_hidden(w.notice_group, countdown);
    if (mode == CardMode::NeedClock) {
        set_text(w.notice_text, t(Text::NeedClock));
        set_text(w.notice_button_label, t(Text::SetClock));
    } else if (mode == CardMode::Unavailable) {
        set_text(w.notice_text, t(Text::Unavailable));
        set_text(w.notice_button_label, t(Text::Location));
    }
}

void set_highlight(int current, int next)
{
    if (current == w.highlighted_current && next == w.highlighted_next) return;
    for (int i = 0; i < kTileCount; ++i) {
        lv_obj_remove_style(w.tiles[i], &style_current, LV_PART_MAIN);
        lv_obj_remove_style(w.tiles[i], &style_next, LV_PART_MAIN);
        if (i == current) lv_obj_add_style(w.tiles[i], &style_current, LV_PART_MAIN);
        else if (i == next) lv_obj_add_style(w.tiles[i], &style_next, LV_PART_MAIN);
    }
    w.highlighted_current = current;
    w.highlighted_next = next;
}

}  // namespace

void home_mount(lv_obj_t *screen)
{
    w = {};
    w.highlighted_current = w.highlighted_next = -2;
    w.online = w.clock_ok = -1;
    lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(screen, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(screen, kPad, 0);
    lv_obj_set_style_pad_bottom(screen, 10, 0);
    lv_obj_set_style_pad_row(screen, 8, 0);
    build_status_bar(screen);
    build_clock(screen);
    build_next_card(screen);
    build_tiles(screen);
    home_refresh();
}

void home_refresh()
{
    const unsigned locale = state.prefs.locale;
    const bool twelve = state.prefs.twelve_hour;
    char buffer[96];

    // Status bar
    if (state.clock_ok) {
        set_text(w.weekday, weekday_name(locale, state.date.year, state.date.month, state.date.day));
        format_date(buffer, sizeof(buffer), locale, state.date.year, state.date.month, state.date.day);
        set_text(w.date, buffer);
    } else {
        set_text(w.weekday, "");
        set_text(w.date, "");
    }
    set_hidden(w.wifi, !state.prefs.wifi);
    if (w.online != int(state.online)) {
        w.online = state.online;
        lv_obj_set_style_text_color(w.wifi, state.online ? palette.accent : palette.muted, 0);
    }
    const bool card_ready = state.media.state == MediaState::Ready || state.media.state == MediaState::Playing ||
                            state.media.state == MediaState::Downloading;
    set_hidden(w.sd, !card_ready);
    set_hidden(w.warning, !state.storage_error);
    if (w.clock_ok != int(state.clock_ok)) {
        w.clock_ok = state.clock_ok;
        lv_obj_set_style_text_color(w.clock, state.clock_ok ? palette.text : palette.muted, 0);
    }

    // Clock
    if (state.clock_ok) {
        format_clock(buffer, sizeof(buffer), twelve, state.minute);
        set_text(w.clock, buffer);
        set_text(w.period, period_text(locale, twelve, state.minute));
    } else {
        set_text(w.clock, "--:--");
        set_text(w.period, "");
    }

    // Hijri date and Qiyam
    buffer[0] = 0;
    if (state.schedule_ok) format_hijri(buffer, sizeof(buffer), locale, state.hijri.year, state.hijri.month, state.hijri.day);
    set_text(w.hijri, buffer);
    const bool qiyam = state.schedule_ok && state.prefs.qiyam;
    set_hidden(w.qiyam_group, !qiyam);
    if (qiyam) {
        format_time(buffer, sizeof(buffer), locale, twelve, state.times[kQiyam]);
        set_text(w.qiyam_time, buffer);
    }

    // Next-prayer card
    if (!state.clock_ok) {
        set_card_mode(CardMode::NeedClock);
    } else if (!state.schedule_ok || state.next_slot < 0) {
        set_card_mode(CardMode::Unavailable);
    } else {
        set_card_mode(CardMode::Countdown);
        set_text(w.next_name, t(kSlotNames[state.next_slot]));
        const long long r = state.remaining;
        if (r >= 3600) snprintf(buffer, sizeof(buffer), "%lld:%02lld:%02lld", r / 3600, (r / 60) % 60, r % 60);
        else snprintf(buffer, sizeof(buffer), "%02lld:%02lld", r / 60, r % 60);
        set_text(w.countdown, buffer);
        format_time(buffer, sizeof(buffer), locale, twelve, state.next_minute);
        set_text(w.next_time, buffer);
        lv_bar_set_value(w.progress, state.progress, LV_ANIM_OFF);
    }

    // Daily tiles
    for (int i = 0; i < kTileCount; ++i) {
        if (state.schedule_ok) {
            format_clock(buffer, sizeof(buffer), twelve, state.times[i]);
            set_text(w.tile_times[i], buffer);
            set_text(w.tile_periods[i], period_text(locale, twelve, state.times[i]));
        } else {
            set_text(w.tile_times[i], "--:--");
            set_text(w.tile_periods[i], "");
        }
    }
    const int current = state.schedule_ok && state.window != kSunrise ? state.window : -1;
    const int next = state.schedule_ok ? state.next_slot : -1;
    set_highlight(current, next);
}

}  // namespace nuros::ui
