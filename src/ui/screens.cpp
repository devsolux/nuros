// UI shell: screen lifecycle, navigation, header and wizard frame, keyboard,
// toasts, the prayer alert overlay, the SD format offer, theme selection and
// backlight dimming.

#include "screens.h"

#include <algorithm>
#include <cstdio>
#include "board/display.h"
#include "ui.h"

namespace nuros::ui {

Snapshot state{};
Command draft{};
Page page = Page::Home;
bool wizard;

namespace {

constexpr uint32_t kRefreshMs = 250;
constexpr unsigned kDimmedBrightness = 10;
constexpr uint32_t kReturnHomeMs = 120000;
constexpr uint32_t kToastMs = 2600;
constexpr int kKeyboardHeight = 210;
constexpr int kSunrise = static_cast<int>(PrayerTimeSlot::Sunrise);
constexpr int kMaghrib = static_cast<int>(PrayerTimeSlot::Maghrib);

lv_obj_t *screen, *keyboard, *toast_label, *wake_shield, *overlay, *storage_dialog;
// A text area that asked for the keyboard while its page was being built,
// before the keyboard existed; it is focused once the page is complete.
lv_obj_t *autofocus;
bool autofocus_numeric;
lv_timer_t *toast_timer;
bool initialized, pending;
// Latest fire-and-forget requests that still have to reach the controller.
Command media_command{}, posted_command{};
bool media_owed, posted_owed;
bool summary_seen;  // Setup reached the summary; the zone search returns there
unsigned sent_at;
Request sent_request = Request::Save;
Page return_page = Page::Menu;
unsigned brightness;
bool applied_dark = true;
PrayerDate dismissed_date{};
int dismissed_slot = -1;
int overlay_slot = -1;
uint32_t storage_dialog_token;     // Card evaluation the dialog was built for
uint32_t storage_dismissed_token;  // "Not now" applies to this evaluation only

// Widget registry. A home module mounts its objects on the screen and refreshes
// them from the latest snapshot; the shell owns navigation and screen lifetime.
// Add an explicit chooser on the home screen when a second module is added.
struct Widget {
    Text title;
    void (*mount)(lv_obj_t *screen);
    void (*refresh)();
};
const Widget kWidgets[] = {{Text::Prayers, home_mount, home_refresh}};
constexpr unsigned kActiveWidget = 0;

const Text kSlotNames[kPrayerTimeSlotCount] = {Text::Fajr, Text::Sunrise, Text::Dhuhr, Text::Asr,
                                               Text::Maghrib, Text::Isha, Text::Qiyam};

// ---------------------------------------------------------------------------
// Theme selection
// ---------------------------------------------------------------------------
bool night()
{
    if (!state.clock_ok) return true;
    if (state.schedule_ok) return state.minute < state.times[kSunrise] || state.minute >= state.times[kMaghrib];
    return state.minute < 6 * 60 || state.minute >= 18 * 60;
}

bool want_dark()
{
    const Theme theme = static_cast<Theme>(page == Page::Home ? state.prefs.theme : draft.prefs.theme);
    if (theme == Theme::Dark) return true;
    if (theme == Theme::Light) return false;
    return night();
}

void ensure_theme()
{
    const bool dark = want_dark();
    if (dark == applied_dark) return;
    theme_apply(dark);
    applied_dark = dark;
}

// ---------------------------------------------------------------------------
// Draft and command handling
// ---------------------------------------------------------------------------
void fresh_draft()
{
    draft = {};
    draft.prefs = state.prefs;
    settings_reset_state();
}

// Overwrites a secret so that the compiler cannot drop the stores.
void wipe(void *data, size_t size)
{
    volatile auto *bytes = static_cast<volatile unsigned char *>(data);
    while (size--) *bytes++ = 0;
}

void complete_command()
{
    pending = false;
    if (sent_request == Request::Save) {
        if (state.result == Result::Ok || state.result == Result::Wifi) {
            const bool wifi_failed = state.result == Result::Wifi;
            toast(wifi_failed ? Text::WifiError : Text::Saved, wifi_failed);
            if (wizard) {
                wizard = false;
                go_home();
            } else if (return_page == Page::Home) {
                go_home();
            } else {
                fresh_draft();
                show(return_page);
            }
            return;
        }
        const Text errors[] = {Text::Saved, Text::Invalid, Text::ClockError, Text::StorageError, Text::WifiError};
        toast(errors[static_cast<int>(state.result)], true);
        return;
    }
    if (sent_request == Request::Reset) {
        toast(Text::StorageError, true);  // A successful reset restarts the device.
    } else if (sent_request == Request::FormatCard) {
        // Accepted requests finish on the format page; a rejection ends here.
        if (state.result != Result::Ok) {
            toast(Text::FormatFailed, true);
            if (page == Page::Format) show(Page::Device);
        }
    } else if (state.result == Result::Wifi) {
        toast(Text::WifiError, true);
    } else if (state.result == Result::Storage) {
        toast(Text::StorageError, true);
    } else if (state.result != Result::Ok) {
        toast(Text::Failed, true);
    }
}

// Previous setup page for the back actions.
Page wizard_previous(Page current)
{
    switch (current) {
    case Page::Language:
    case Page::Wifi: return Page::Language;
    case Page::WifiJoin:
    case Page::Summary: return Page::Wifi;
    case Page::Zone: return summary_seen ? Page::Summary : Page::Wifi;
    default: return Page::Summary;  // Location, DateTime and Prayer
    }
}

// ---------------------------------------------------------------------------
// Header, wizard footer and keyboard
// ---------------------------------------------------------------------------
void back_clicked(lv_event_t *)
{
    if (pending) return;
    if (wizard) {
        if (page == Page::Language) return;
        settings_collect(page);  // Keep valid edits; invalid values are simply not copied.
        show(wizard_previous(page));
    } else if (page == Page::Menu) {
        go_home();
    } else if (page == Page::Reset || page == Page::Format) {
        if (settings_busy()) return;  // Formatting: stay until the result arrives
        show(Page::Device);
    } else if (page == Page::Adhan) {
        show(Page::Alerts);  // Keep the draft with the choice; Save commits it.
    } else if (page == Page::Zone) {
        show(Page::Location);  // Same for the time zone
    } else if (page == Page::WifiJoin) {
        show(Page::Wifi);
    } else if (page_is_editor(page) && return_page == Page::Home) {
        go_home();
    } else {
        fresh_draft();
        show(Page::Menu);
    }
}

void save_clicked(lv_event_t *)
{
    if (pending) return;
    const Text error = settings_collect(page);
    if (error != Text::Count) {
        toast(error, true);
        return;
    }
    send(Request::Save);
}

bool wifi_connected() { return state.wifi.state == WifiState::Connected; }

void wizard_next(lv_event_t *)
{
    if (pending) return;
    const Text error = settings_collect(page);
    if (error != Text::Count) {
        toast(error, true);
        return;
    }
    switch (page) {
    case Page::Language: show(Page::Wifi); return;
    case Page::Wifi:
        if (wifi_connected()) {
            show(Page::Summary);
            return;
        }
        // Skipped: the radio stops (and the consent is withdrawn if given), and
        // setup continues offline with the time zone (UTC until chosen).
        send(Request::WifiEnable, 0, false);
        show(Page::Zone);
        return;
    case Page::Summary: break;
    default: show(Page::Summary); return;
    }
    const Text missing = settings_wizard_missing();
    if (missing != Text::Count) {
        toast(missing, true);
        return;
    }
    draft.prefs.configured = 1;
    send(Request::Save);
}

void close_keyboard(lv_event_t *)
{
    if (!keyboard) return;
    lv_keyboard_set_textarea(keyboard, nullptr);
    lv_obj_set_hidden(keyboard, true);
}

void open_keyboard(lv_event_t *event)
{
    show_keyboard(lv_event_get_target_obj(event), lv_event_get_user_data(event) != nullptr);
}

lv_obj_t *build_header(lv_obj_t *parent)
{
    lv_obj_t *header = lv_obj_create(parent);
    lv_obj_remove_style_all(header);
    lv_obj_add_style(header, &style_header, LV_PART_MAIN);
    lv_obj_set_size(header, lv_pct(100), kHeaderHeight);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_clickable(header, false);

    const bool rtl = locale_rtl(draft.prefs.locale);
    if (!(wizard && page == Page::Language)) {
        icon_button(header, rtl ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT, back_clicked);
    } else {
        lv_obj_set_style_pad_left(header, kPad, 0);
        lv_obj_set_style_pad_right(header, kPad, 0);
    }
    lv_obj_t *title = text(header, t(wizard ? Text::Setup : page_title(page)));
    lv_obj_set_flex_grow(title, 1);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
    if (wizard) {
        char step[16];
        snprintf(step, sizeof(step), "%d / %d", wizard_step(page), kWizardStepCount);
        lv_obj_t *counter = text(header, step, &style_muted);
        lv_obj_set_style_text_font(counter, &font_body, 0);
        lv_obj_set_style_pad_right(counter, kPad, 0);
    } else if (page_is_editor(page)) {
        lv_obj_t *save = button(header, t(Text::Save), save_clicked);
        lv_obj_set_style_text_font(save, &font_body, 0);
        lv_obj_set_style_min_height(save, 44, 0);
        lv_obj_set_style_pad_ver(save, 8, 0);
        lv_obj_set_style_margin_right(save, 4, 0);
    }
    return header;
}

void build_wizard_footer(lv_obj_t *parent)
{
    if (page == Page::WifiJoin) return;  // The page has its own Connect action
    lv_obj_t *footer = row(parent, kGap);
    lv_obj_set_style_pad_hor(footer, kPad, 0);
    lv_obj_set_style_pad_ver(footer, 10, 0);
    if (page != Page::Language) {
        lv_obj_t *back = button(footer, t(Text::Back), back_clicked, nullptr, &style_button_secondary);
        lv_obj_set_flex_grow(back, 1);
    }
    Text label = Text::Continue;
    const lv_style_t *style = &style_button;
    if (page == Page::Summary) {
        label = Text::Done;
    } else if (page == Page::Wifi && !wifi_connected()) {
        label = Text::Skip;
        style = &style_button_secondary;
    }
    lv_obj_t *next = button(footer, t(label), wizard_next, nullptr, style);
    lv_obj_set_flex_grow(next, 1);
}

// ---------------------------------------------------------------------------
// Overlays on the top layer
// ---------------------------------------------------------------------------
void hide_toast(lv_timer_t *)
{
    if (toast_label) lv_obj_set_hidden(toast_label, true);
    toast_timer = nullptr;
}

void dismiss_alert(lv_event_t *)
{
    dismissed_date = state.date;
    dismissed_slot = state.alert;
    send(Request::Stop);
}

void update_alert_overlay()
{
    const bool dismissed = state.alert == dismissed_slot && prayer_date_equal(state.date, dismissed_date);
    const int slot = state.alert >= 0 && !dismissed ? state.alert : -1;
    if (slot == overlay_slot) return;
    if (overlay) lv_obj_delete_async(overlay);
    overlay = nullptr;
    overlay_slot = slot;
    if (slot < 0) return;

    overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(overlay);
    lv_obj_add_style(overlay, &style_backdrop, LV_PART_MAIN);
    lv_obj_set_size(overlay, lv_pct(100), lv_pct(100));
    lv_obj_set_style_text_font(overlay, &font_body, 0);
    lv_obj_set_style_text_color(overlay, palette.text, 0);
    lv_obj_set_style_base_dir(overlay, locale_rtl(state.prefs.locale) ? LV_BASE_DIR_RTL : LV_BASE_DIR_LTR, 0);

    lv_obj_t *box = card(overlay);
    lv_obj_set_width(box, 400);
    lv_obj_center(box);
    lv_obj_set_style_pad_all(box, 24, 0);
    lv_obj_set_style_pad_row(box, 10, 0);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *bell = text(box, LV_SYMBOL_BELL, &style_heading);
    lv_obj_set_style_text_color(bell, palette.gold, 0);
    text(box, tr(state.prefs.locale, Text::AlertTitle), &style_muted);
    text(box, tr(state.prefs.locale, kSlotNames[slot]), &style_heading);
    char clock[24];
    format_time(clock, sizeof(clock), state.prefs.locale, state.prefs.twelve_hour, state.times[slot]);
    lv_obj_t *time = text(box, clock, &style_heading);
    lv_obj_set_style_text_color(time, palette.accent, 0);
    lv_obj_t *close = button(box, tr(state.prefs.locale, Text::Dismiss), dismiss_alert);
    lv_obj_set_width(close, lv_pct(100));
}

// Offers to format a card that initialized but holds no readable FAT volume
// (exFAT, NTFS, unformatted or damaged). Not during first-run setup, which
// must never wait for storage. The prayer alert stays on top.
void close_storage_dialog()
{
    if (storage_dialog) lv_obj_delete_async(storage_dialog);
    storage_dialog = nullptr;
}

void storage_later(lv_event_t *)
{
    storage_dismissed_token = storage_dialog_token;
    close_storage_dialog();
}

void storage_format_clicked(lv_event_t *)
{
    storage_dismissed_token = storage_dialog_token;
    close_storage_dialog();
    if (pending) return;
    fresh_draft();
    show(Page::Format);  // Confirmation with the destructive action
}

void update_storage_dialog()
{
    const StorageInfo &sd = state.storage;
    const bool offer = !wizard && page != Page::Format && sd_can_format(sd.state, sd.fault) &&
                       sd.card_token != storage_dismissed_token;
    if (!offer) {
        close_storage_dialog();
        return;
    }
    if (storage_dialog && storage_dialog_token == sd.card_token) return;
    close_storage_dialog();
    storage_dialog_token = sd.card_token;
    const unsigned locale = state.prefs.locale;

    storage_dialog = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(storage_dialog);
    lv_obj_add_style(storage_dialog, &style_backdrop, LV_PART_MAIN);
    lv_obj_set_size(storage_dialog, lv_pct(100), lv_pct(100));
    lv_obj_set_style_text_font(storage_dialog, &font_body, 0);
    lv_obj_set_style_text_color(storage_dialog, palette.text, 0);
    lv_obj_set_style_base_dir(storage_dialog, locale_rtl(locale) ? LV_BASE_DIR_RTL : LV_BASE_DIR_LTR, 0);

    lv_obj_t *box = card(storage_dialog);
    lv_obj_set_width(box, 400);
    lv_obj_set_style_max_height(box, kScreenSize - 2 * kPad, 0);
    lv_obj_set_scrollable(box, true);  // Only if a locale's text does not fit
    lv_obj_set_scroll_dir(box, LV_DIR_VER);
    lv_obj_center(box);
    lv_obj_set_style_pad_all(box, 20, 0);
    lv_obj_set_style_pad_row(box, 10, 0);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    icon_badge(box, LV_SYMBOL_SD_CARD, palette.danger);
    lv_obj_t *title = wrapped_text(box, tr(locale, storage_fault_text(sd)), &style_heading);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    // The confirmation page names the card size before anything is erased.
    lv_obj_t *hint = wrapped_text(box, tr(locale, Text::SdFormatOffer), &style_muted);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    // Stacked full-width actions fit every locale's longest label.
    lv_obj_t *format = button(box, tr(locale, Text::FormatCard), storage_format_clicked);
    lv_obj_set_width(format, lv_pct(100));
    lv_obj_set_style_margin_top(format, 4, 0);
    lv_obj_t *later = button(box, tr(locale, Text::NotNow), storage_later, nullptr, &style_button_secondary);
    lv_obj_set_width(later, lv_pct(100));

    if (overlay) lv_obj_move_foreground(overlay);
    if (wake_shield) lv_obj_move_foreground(wake_shield);
}

// While the backlight is dimmed, a transparent layer absorbs the waking tap so
// that it cannot activate the control underneath.
void update_backlight()
{
    unsigned level = page == Page::Display ? draft.prefs.brightness : state.prefs.brightness;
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
        lv_obj_set_clickable(wake_shield, true);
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
        fresh_draft();
        if (!state.prefs.configured) {
            wizard_start();
        } else {
            show(Page::Home);
        }
        if (state.storage_error) toast(Text::StorageError, true);
    }
    if (pending && sent_at != state.completed) complete_command();
    if (media_owed) media_owed = !controller_send(media_command);
    if (posted_owed) posted_owed = !controller_send(posted_command);
    if (page == Page::Home) {
        if (want_dark() != applied_dark) show(Page::Home);
        else kWidgets[kActiveWidget].refresh();
    } else {
        settings_refresh(page);
        if (!wizard && !pending && !settings_busy() && lv_display_get_inactive_time(nullptr) > kReturnHomeMs) {
            go_home();
        }
    }
    update_alert_overlay();
    update_storage_dialog();
    update_backlight();
}

}  // namespace

const char *t(Text key) { return tr(draft.prefs.locale, key); }

int wizard_step(Page current)
{
    if (current == Page::Language) return 1;
    if (current == Page::Wifi || current == Page::WifiJoin) return 2;
    return 3;
}

void show(Page next)
{
    // A preview belongs to the picker: leaving it, by any route, stops it.
    if (page == Page::Adhan && next != Page::Adhan) media_request(Request::StopPreview);
    if (wizard && next == Page::Summary) summary_seen = true;
    page = next;
    ensure_theme();
    lv_obj_t *previous = screen;
    screen = lv_obj_create(nullptr);
    lv_obj_add_style(screen, &style_screen, LV_PART_MAIN);
    lv_obj_set_scrollable(screen, false);
    lv_obj_set_style_base_dir(screen, locale_rtl(draft.prefs.locale) ? LV_BASE_DIR_RTL : LV_BASE_DIR_LTR, 0);
    keyboard = nullptr;
    autofocus = nullptr;

    if (next == Page::Home) {
        kWidgets[kActiveWidget].mount(screen);
    } else {
        lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);
        build_header(screen);
        lv_obj_t *body = lv_obj_create(screen);
        lv_obj_remove_style_all(body);
        lv_obj_set_width(body, lv_pct(100));
        lv_obj_set_flex_grow(body, 1);
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_all(body, kPad, 0);
        lv_obj_set_style_pad_row(body, kGap, 0);
        lv_obj_set_scroll_dir(body, LV_DIR_VER);
        lv_obj_set_clickable(body, false);
        settings_build(next, body);
        if (wizard) build_wizard_footer(screen);
        keyboard = lv_keyboard_create(screen);
        lv_obj_set_size(keyboard, lv_pct(100), kKeyboardHeight);
        lv_obj_set_hidden(keyboard, true);
        lv_obj_add_event_cb(keyboard, close_keyboard, LV_EVENT_READY, nullptr);
        lv_obj_add_event_cb(keyboard, close_keyboard, LV_EVENT_CANCEL, nullptr);
        if (autofocus) show_keyboard(autofocus, autofocus_numeric);
        autofocus = nullptr;
    }
    lv_screen_load(screen);
    // Deferred deletion: the triggering event may still be dispatching.
    if (previous) lv_obj_delete_async(previous);
}

void open_editor(Page next, Page return_to)
{
    fresh_draft();
    return_page = return_to;
    show(next);
}

void go_home()
{
    fresh_draft();
    return_page = Page::Menu;
    show(Page::Home);
}

void toast(Text message, bool error)
{
    if (!toast_label) {
        toast_label = lv_label_create(lv_layer_top());
        lv_obj_add_style(toast_label, &style_toast, LV_PART_MAIN);
        lv_label_set_long_mode(toast_label, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_max_width(toast_label, kScreenSize - 2 * kPad, 0);
        lv_obj_set_style_text_align(toast_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_clickable(toast_label, false);
    }
    lv_label_set_text(toast_label, t(message));
    lv_obj_set_style_bg_color(toast_label, error ? palette.danger : palette.text, 0);
    lv_obj_set_style_text_color(toast_label, error ? lv_color_white() : palette.background, 0);
    lv_obj_set_hidden(toast_label, false);
    lv_obj_move_foreground(toast_label);
    lv_obj_align(toast_label, LV_ALIGN_BOTTOM_MID, 0, -24);
    if (toast_timer) lv_timer_delete(toast_timer);
    toast_timer = lv_timer_create(hide_toast, kToastMs, nullptr);
    lv_timer_set_repeat_count(toast_timer, 1);
}

bool send(Request request, uint32_t storage_token, bool on)
{
    if (pending) {
        wipe(&draft.credentials, sizeof(draft.credentials));
        return false;
    }
    Command action{};
    action.request = request;
    action.storage_token = storage_token;
    action.on = on;
    if (request == Request::WifiConnect) action.credentials = draft.credentials;
    const bool sent = controller_send(request == Request::Save ? draft : action);
    // The queue holds its own copy; no credentials stay in the UI.
    wipe(&action.credentials, sizeof(action.credentials));
    wipe(&draft.credentials, sizeof(draft.credentials));
    if (!sent) {
        toast(Text::Failed, true);
        return false;
    }
    pending = true;
    sent_at = state.completed;
    sent_request = request;
    return true;
}

bool busy() { return pending; }

void post(Request request)
{
    posted_command = {};
    posted_command.request = request;
    posted_owed = !controller_send(posted_command);
}

void wizard_start()
{
    wizard = true;
    summary_seen = false;
    fresh_draft();
    settings_wizard_start();
    show(Page::Language);
}

void wizard_goto(Page next) { show(next); }

void show_keyboard(lv_obj_t *textarea, bool numeric)
{
    if (!textarea) return;
    if (!keyboard) {  // Page still being built: focus when it is complete
        autofocus = textarea;
        autofocus_numeric = numeric;
        return;
    }
    lv_keyboard_set_mode(keyboard, numeric ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(keyboard, textarea);
    lv_obj_set_hidden(keyboard, false);
    lv_obj_add_state(textarea, LV_STATE_FOCUSED);
    lv_obj_update_layout(screen);
    lv_obj_scroll_to_view_recursive(textarea, LV_ANIM_OFF);
}

void media_request(Request request, const char *preview)
{
    media_command = {};
    media_command.request = request;
    if (request == Request::Preview) {
        media_command.prefs = draft.prefs;  // Volume of the draft; never the credentials
        snprintf(media_command.preview, sizeof(media_command.preview), "%s", preview ? preview : "");
    }
    media_owed = !controller_send(media_command);
}

void attach_keyboard(lv_obj_t *textarea, bool numeric)
{
    lv_obj_add_event_cb(textarea, open_keyboard, LV_EVENT_CLICKED,
                        numeric ? reinterpret_cast<void *>(intptr_t(1)) : nullptr);
}

void start()
{
    theme_init(lv_display_get_default());
    applied_dark = true;
    screen = lv_screen_active();
    lv_obj_add_style(screen, &style_screen, LV_PART_MAIN);
    lv_timer_create(refresh, kRefreshMs, nullptr);
}

}  // namespace nuros::ui

namespace nuros {
void ui_start() { ui::start(); }
}  // namespace nuros
