// Host-side UI preview: renders the NurOS LVGL screens with representative
// controller snapshots and writes 480 x 480 PNG files. The firmware UI sources
// are compiled unchanged; SDK-specific functions are replaced by stubs here.
//
//   cmake -S tools/ui-preview -B build/ui-preview && cmake --build build/ui-preview
//   ./build/ui-preview/nuros_ui_preview build/ui-preview/screens
//   ./build/ui-preview/nuros_ui_preview_audio build/ui-preview/screens

#include <zlib.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "app/controller.h"
#include "board/display.h"
#include "esp_app_desc.h"
#include "lvgl.h"
#include "ui/screens.h"
#include "ui/ui.h"

using namespace nuros;

// ---------------------------------------------------------------------------
// SDK stubs
// ---------------------------------------------------------------------------
namespace {
Snapshot fake;
uint32_t tick_ms;
uint16_t framebuffer[480 * 480];
}  // namespace

extern "C" const esp_app_desc_t *esp_app_get_description(void)
{
    static const esp_app_desc_t desc = {"1.0.0"};
    return &desc;
}
extern "C" void board_brightness(unsigned) {}

namespace nuros {
bool controller_send(const Command &command)
{
    if (command.request == Request::Save) fake.prefs = command.prefs;
    ++fake.completed;
    fake.result = Result::Ok;
    return true;
}
bool controller_read(Snapshot &snapshot)
{
    snapshot = fake;
    return true;
}
}  // namespace nuros

// ---------------------------------------------------------------------------
// PNG output
// ---------------------------------------------------------------------------
namespace {

void put32(std::vector<uint8_t> &out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(value >> shift));
}

void chunk(std::vector<uint8_t> &out, const char *type, const std::vector<uint8_t> &data)
{
    put32(out, uint32_t(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    put32(out, uint32_t(crc32(0, out.data() + start, uInt(out.size() - start))));
}

bool write_png(const std::string &path)
{
    std::vector<uint8_t> raw;
    raw.reserve(480 * (480 * 3 + 1));
    for (int y = 0; y < 480; ++y) {
        raw.push_back(0);
        for (int x = 0; x < 480; ++x) {
            const uint16_t c = framebuffer[y * 480 + x];
            raw.push_back(uint8_t(((c >> 11) & 0x1F) * 255 / 31));
            raw.push_back(uint8_t(((c >> 5) & 0x3F) * 255 / 63));
            raw.push_back(uint8_t((c & 0x1F) * 255 / 31));
        }
    }
    uLongf size = compressBound(uLong(raw.size()));
    std::vector<uint8_t> packed(size);
    if (compress2(packed.data(), &size, raw.data(), uLong(raw.size()), 6) != Z_OK) return false;
    packed.resize(size);
    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    std::vector<uint8_t> header;
    put32(header, 480);
    put32(header, 480);
    header.insert(header.end(), {8, 2, 0, 0, 0});
    chunk(png, "IHDR", header);
    chunk(png, "IDAT", packed);
    chunk(png, "IEND", {});
    FILE *file = std::fopen(path.c_str(), "wb");
    if (!file) return false;
    const bool ok = std::fwrite(png.data(), 1, png.size(), file) == png.size();
    return std::fclose(file) == 0 && ok;
}

void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    const auto *src = reinterpret_cast<const uint16_t *>(pixels);
    const int width = area->x2 - area->x1 + 1;
    for (int y = area->y1; y <= area->y2; ++y) {
        std::memcpy(&framebuffer[y * 480 + area->x1], src, size_t(width) * 2);
        src += width;
    }
    lv_display_flush_ready(display);
}

uint32_t tick() { return tick_ms; }

void run(int steps)
{
    for (int i = 0; i < steps; ++i) {
        tick_ms += 260;
        lv_timer_handler();
    }
}

// Scripted touch input: a tap is a press and a release on separate timer
// runs, so widgets see the same event order as on the panel.
lv_point_t touch_point;
bool touch_down;

void read_touch(lv_indev_t *, lv_indev_data_t *data)
{
    data->point = touch_point;
    data->state = touch_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void tap(int32_t x, int32_t y)
{
    touch_point = {x, y};
    touch_down = true;
    run(1);
    touch_down = false;
    run(2);
}

// Center of an object, or of cell `cell` of `cells` equal columns.
void tap_object(lv_obj_t *obj, unsigned cell = 0, unsigned cells = 1)
{
    lv_obj_update_layout(lv_screen_active());
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    const int32_t width = lv_area_get_width(&area);
    tap(area.x1 + width * int32_t(2 * cell + 1) / int32_t(2 * cells), (area.y1 + area.y2) / 2);
}

lv_obj_t *find_type(lv_obj_t *parent, const lv_obj_class_t *type)
{
    for (uint32_t i = 0; i < lv_obj_get_child_count(parent); ++i) {
        lv_obj_t *child = lv_obj_get_child(parent, int32_t(i));
        if (lv_obj_check_type(child, type)) return child;
        if (lv_obj_t *found = find_type(child, type)) return found;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------
// Scan results and, when `connected`, the joined network with internet.
void fake_networks(bool connected)
{
    WifiInfo &wifi = fake.wifi;
    wifi = {};
    const struct {
        const char *ssid;
        int8_t rssi;
        bool secure;
    } networks[] = {{"Familie Yilmaz", -48, true}, {"FRITZ!Box 7590 KQ", -61, true}, {"Moschee Gast", -70, false},
                    {"Vodafone-2A4F", -78, true},  {"DIRECT-HP-Drucker", -84, true}};
    for (const auto &n : networks) {
        Network &slot = wifi.networks[wifi.count++];
        std::snprintf(slot.ssid, sizeof(slot.ssid), "%s", n.ssid);
        slot.rssi = n.rssi;
        slot.secure = n.secure;
    }
    wifi.scans = 1;
    wifi.state = connected ? WifiState::Connected : WifiState::Idle;
    if (connected) {
        std::snprintf(wifi.ssid, sizeof(wifi.ssid), "%s", "Familie Yilmaz");
        wifi.rssi = -48;
        wifi.reach = Reach::Online;
    }
    fake.online = connected;
    fake.wifi_saved = connected;
    fake.wifi_persistent = true;
}

// Finishes the location lookup the summary or the location page asked for.
void fake_detection(bool found)
{
    LocateInfo &locate = fake.locate;
    locate.state = found ? LocateState::Done : LocateState::Failed;
    ++locate.generation;
    if (!found) return;
    locate.place = {};
    locate.place.latitude = 41.0082;
    locate.place.longitude = 28.9784;
    std::snprintf(locate.place.city, sizeof(locate.place.city), "%s", "Istanbul");
    std::snprintf(locate.place.country, sizeof(locate.place.country), "%s", "TR");
    std::snprintf(locate.place.zones[0], sizeof(locate.place.zones[0]), "%s", "Europe/Istanbul");
    locate.zone = uint16_t(resolve_zone(locate.place));
}

void base_snapshot(uint8_t locale, Theme theme, bool twelve)
{
    fake = {};
    Preferences &p = fake.prefs;
    p.configured = 1;
    p.locale = locale;
    p.theme = uint8_t(theme);
    p.twelve_hour = twelve;
    p.prayer.latitude = 52.52;
    p.prayer.longitude = 13.405;
    std::snprintf(p.zone, sizeof(p.zone), "%s", "Europe/Berlin");
    std::snprintf(p.place, sizeof(p.place), "%s", "Berlin, DE");
    p.wifi = 1;
    p.idle_minutes = 3;
    fake.time_source = TimeSource::Network;
    fake.clock_ok = true;
    fake.schedule_ok = true;
    fake.online = true;
    fake.date = {2026, 12, 3};
    fake.hijri = {1448, 6, 12};
    fake.minute = 13 * 60 + 21;
    const uint16_t times[] = {372, 485, 724, 832, 974, 1079, 230};
    std::memcpy(fake.times, times, sizeof(times));
    fake.window = 2;
    fake.next_slot = 3;
    fake.next_minute = 832;
    fake.remaining = 30 * 60 + 48;
    fake.progress = 713;
    fake.media = {MediaState::Ready, 7948ull << 20, 7311ull << 20};
    fake.storage.state = SdState::Ready;
    fake.storage.ready = true;
    fake.storage.card_bytes = 7969177600ull;  // "8.0 GB"
    fake.storage.total = fake.media.total;
    fake.storage.free = fake.media.free;
    fake_networks(true);
}

void capture(const std::string &directory, const std::string &name)
{
    run(4);
    lv_display_trigger_activity(nullptr);
    lv_refr_now(nullptr);
    const std::string path = directory + "/" + name + ".png";
    std::printf("%s %s\n", write_png(path) ? "wrote" : "FAILED", path.c_str());
}

void editor(ui::Page page)
{
    ui::wizard = false;
    ui::open_editor(page, ui::Page::Menu);
}

// A 32 GB card that initialized but holds no readable FAT volume (exFAT).
void unsupported_card(uint32_t token)
{
    fake.storage.state = SdState::Error;
    fake.storage.fault = SdFault::NoFilesystem;
    fake.storage.ready = false;
    fake.storage.total = fake.storage.free = 0;
    fake.storage.card_token = token;
    fake.storage.card_bytes = 31914983424ull;
    fake.media = {MediaState::Failed, 0, 0};
}

// Presses "Not now" on the SD format dialog (last child of its card).
void dismiss_storage_dialog()
{
    lv_obj_t *top = lv_layer_top();
    for (int i = int(lv_obj_get_child_count(top)) - 1; i >= 0; --i) {
        lv_obj_t *dialog = lv_obj_get_child(top, i);
        if (lv_obj_get_child_count(dialog) != 1) continue;
        lv_obj_t *later = lv_obj_get_child(lv_obj_get_child(dialog, 0), -1);
        lv_obj_send_event(later, LV_EVENT_CLICKED, nullptr);
        run(2);
        return;
    }
}

// Taps each theme segment on the Display page, as a user would, and checks
// the theme that is applied and the one that Save stores. Returns failures.
int check_theme_taps(const std::string &out)
{
    base_snapshot(0, Theme::Light, false);  // 13:21, so Auto means light
    run(2);
    editor(ui::Page::Display);
    const struct {
        unsigned segment;  // Auto, Dark, Light
        bool dark;
    } steps[] = {{1, true}, {0, false}, {1, true}, {2, false}, {1, true}};
    int failures = 0;
    for (const auto &step : steps) {
        tap_object(find_type(lv_screen_active(), &lv_buttonmatrix_class), step.segment, 3);
        const bool ok = ui::theme_is_dark() == step.dark && ui::draft.prefs.theme == step.segment;
        std::printf("%s theme tap %u: %s, draft %u\n", ok ? "pass" : "FAIL", step.segment,
                    ui::theme_is_dark() ? "dark" : "light", unsigned(ui::draft.prefs.theme));
        failures += !ok;
        if (step.segment == 2) capture(out, "theme-tap-light");
    }
    // Save (last header button) stores Dark and returns to the menu in dark.
    tap_object(lv_obj_get_child(lv_obj_get_child(lv_screen_active(), 0), -1));
    run(2);
    const bool saved = fake.prefs.theme == uint8_t(Theme::Dark) && ui::page == ui::Page::Menu && ui::theme_is_dark();
    std::printf("%s theme save: stored %u, %s\n", saved ? "pass" : "FAIL", unsigned(fake.prefs.theme),
                ui::theme_is_dark() ? "dark" : "light");
    capture(out, "theme-saved-dark");
    return failures + !saved;
}

#ifdef NUROS_BOARD_AUDIO
// Scrolls the settings body (header, body, keyboard) to its end.
void scroll_to_end()
{
    lv_obj_t *body = lv_obj_get_child(lv_screen_active(), 1);
    lv_obj_update_layout(body);
    lv_obj_scroll_to_y(body, LV_COORD_MAX, LV_ANIM_OFF);
}

// AUDIO profile: the settings menu and the notifications page, which starts
// with the Adhan section.
int render_audio(const std::string &out)
{
    const struct {
        const char *name;
        uint8_t locale;
        Theme theme;
        const char *file;
        MediaState state;
        bool stored;
        bool wifi;
    } scenarios[] = {
        {"audio-alerts-stored", 0, Theme::Dark, "mishary-rashid-alafasy-1-kuwait.mp3", MediaState::Ready, true, true},
        {"audio-alerts-downloading", 0, Theme::Light, "adhan-fajr-al-haram-al-maki.mp3", MediaState::Downloading,
         false, true},
        {"audio-alerts-chime", 0, Theme::Dark, "", MediaState::NoCard, false, true},
        {"audio-alerts-ar", 7, Theme::Dark, "adhan-fajr-al-haram-al-maki.mp3", MediaState::Ready, true, true},
        {"audio-alerts-no-wifi", 0, Theme::Dark, "adhan-fajr-al-haram-al-maki.mp3", MediaState::NoCard, false, false},
        {"audio-alerts-fajr-same", 0, Theme::Light, "mishary-rashid-alafasy-1-kuwait.mp3", MediaState::Ready, true,
         true},
    };
    for (const auto &s : scenarios) {
        base_snapshot(s.locale, s.theme, false);
        std::snprintf(fake.prefs.adhan, sizeof(fake.prefs.adhan), "%s", s.file);
        // The default Fajr recording, or the Adhan at Fajr too.
        if (std::strstr(s.name, "fajr-same")) fake.prefs.fajr_adhan[0] = 0;
        fake.prefs.muted = 0;
        fake.prefs.downloads = 1;
        fake.prefs.streaming = 1;
        fake.prefs.wifi = s.wifi;
        fake.online = s.wifi;
        fake.storage.ready = s.state != MediaState::NoCard;
        fake.storage.state = fake.storage.ready ? SdState::Ready : SdState::NoCard;
        fake.media.state = s.state;
        fake.media.stored = fake.media.fajr_stored = s.stored;
        fake.media.percent = 42;
        if (!fake.storage.ready) fake.media.total = fake.media.free = 0;
        run(2);
        editor(ui::Page::Alerts);
        run(2);
        capture(out, s.name);
    }
    // Menu: the chosen Adhan and the card status, then a card that is
    // removed while the menu is open.
    base_snapshot(0, Theme::Dark, false);
    std::snprintf(fake.prefs.adhan, sizeof(fake.prefs.adhan), "%s", "mishary-rashid-alafasy-1-kuwait.mp3");
    run(2);
    editor(ui::Page::Menu);
    scroll_to_end();
    capture(out, "audio-menu");
    fake.storage = {};
    fake.media.state = MediaState::NoCard;
    fake.media.total = fake.media.free = 0;
    capture(out, "audio-menu-no-card");
    base_snapshot(7, Theme::Light, false);
    std::snprintf(fake.prefs.adhan, sizeof(fake.prefs.adhan), "%s", "adhan-fajr-al-haram-al-maki.mp3");
    run(2);
    editor(ui::Page::Menu);
    scroll_to_end();
    capture(out, "audio-menu-ar");
    return 0;
}
#endif

}  // namespace

int main(int argc, char **argv)
{
    const std::string out = argc > 1 ? argv[1] : ".";
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *display = lv_display_create(480, 480);
    static uint8_t buffer[480 * 48 * 2];
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, buffer, nullptr, sizeof(buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    lv_indev_t *touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, read_touch);

    base_snapshot(0, Theme::Dark, false);
    ui_start();
    run(3);
    if (check_theme_taps(out)) return 1;
    ui::go_home();
#ifdef NUROS_BOARD_AUDIO
    return render_audio(out);
#endif
    capture(out, "home-en-dark");

    const struct {
        const char *name;
        uint8_t locale;
        Theme theme;
        bool twelve;
    } homes[] = {
        {"home-en-light", 0, Theme::Light, false}, {"home-en-12h", 0, Theme::Dark, true},
        {"home-de", 1, Theme::Dark, false},        {"home-tr", 6, Theme::Light, false},
        {"home-ar", 7, Theme::Dark, false},        {"home-zh", 9, Theme::Dark, true},
        {"home-id", 8, Theme::Light, false},
    };
    for (const auto &h : homes) {
        base_snapshot(h.locale, h.theme, h.twelve);
        run(2);
        ui::go_home();
        capture(out, h.name);
    }

    base_snapshot(0, Theme::Dark, false);
    fake.clock_ok = false;
    fake.schedule_ok = false;
    fake.time_source = TimeSource::None;
    run(2);
    ui::go_home();
    capture(out, "home-need-clock");

    base_snapshot(0, Theme::Dark, false);
    run(2);
    ui::go_home();
    fake.alert = 3;
    capture(out, "alert-overlay");
    fake.alert = -1;
    run(2);

    const struct {
        const char *name;
        ui::Page page;
    } pages[] = {
        {"menu", ui::Page::Menu},         {"location", ui::Page::Location}, {"datetime", ui::Page::DateTime},
        {"prayer", ui::Page::Prayer},     {"adjustments", ui::Page::Adjustments},
        {"alerts", ui::Page::Alerts},     {"display", ui::Page::Display},
        {"device", ui::Page::Device},     {"reset", ui::Page::Reset},       {"language", ui::Page::Language},
    };
    for (const auto &p : pages) {
        editor(p.page);
        capture(out, std::string("page-") + p.name);
    }

    base_snapshot(7, Theme::Light, false);
    run(2);
    editor(ui::Page::Menu);
    capture(out, "page-menu-ar");

    // Adhan recording picker, opened from the AUDIO notifications page
    const struct {
        const char *name;
        uint8_t locale;
        Theme theme;
        const char *file;
    } pickers[] = {
        {"page-adhan", 0, Theme::Dark, "mishary-rashid-alafasy-1-kuwait.mp3"},
        {"page-adhan-light", 0, Theme::Light, "adhan-fajr-al-haram-al-maki.mp3"},
        {"page-adhan-chime", 1, Theme::Dark, ""},
        {"page-adhan-ar", 7, Theme::Dark, "adhan-fajr-al-haram-al-maki.mp3"},
        {"page-adhan-zh", 9, Theme::Light, "mishary-rashid-alafasy-1-kuwait.mp3"},
    };
    for (const auto &p : pickers) {
        base_snapshot(p.locale, p.theme, false);
        std::snprintf(fake.prefs.adhan, sizeof(fake.prefs.adhan), "%s", p.file);
        run(2);
        editor(ui::Page::Alerts);
        ui::show(ui::Page::Adhan);
        capture(out, p.name);
    }
    // Fajr picker: the Fajr group with the default choice, a region, Arabic.
    const struct {
        const char *name;
        uint8_t locale;
        Theme theme;
        const char *file;
    } fajr_pickers[] = {
        {"page-adhan-fajr", 0, Theme::Dark, NUROS_DEFAULT_FAJR_ADHAN},
        {"page-adhan-fajr-same", 0, Theme::Light, ""},
        {"page-adhan-fajr-region", 0, Theme::Dark, "mishary-rashid-alafasy-2-kuwait.mp3"},
        {"page-adhan-fajr-ar", 7, Theme::Dark, NUROS_DEFAULT_FAJR_ADHAN},
    };
    for (const auto &p : fajr_pickers) {
        base_snapshot(p.locale, p.theme, false);
        std::snprintf(fake.prefs.fajr_adhan, sizeof(fake.prefs.fajr_adhan), "%s", p.file);
        run(2);
        editor(ui::Page::Alerts);
        ui::settings_select_picker(true);
        ui::show(ui::Page::Adhan);
        capture(out, p.name);
    }
    // A one-time preview in progress: status and Stop button.
    base_snapshot(0, Theme::Dark, false);
    std::snprintf(fake.prefs.adhan, sizeof(fake.prefs.adhan), "%s", "adhan-fajr-al-haram-al-maki.mp3");
    run(2);
    editor(ui::Page::Alerts);
    ui::show(ui::Page::Adhan);
    fake.media.state = MediaState::Playing;
    fake.media.previewing = true;
    run(2);
    capture(out, "page-adhan-playing");

    // microSD format recovery
    const struct {
        const char *name;
        uint8_t locale;
        Theme theme;
    } offers[] = {{"sd-format-offer", 0, Theme::Dark}, {"sd-format-offer-light", 0, Theme::Light},
                  {"sd-format-offer-de", 1, Theme::Dark}, {"sd-format-offer-fr", 2, Theme::Dark},
                  {"sd-format-offer-ar", 7, Theme::Dark}};
    uint32_t token = 100;
    for (const auto &o : offers) {
        base_snapshot(o.locale, o.theme, false);
        unsupported_card(++token);
        run(2);
        ui::go_home();
        capture(out, o.name);
        dismiss_storage_dialog();
    }
    base_snapshot(0, Theme::Dark, false);
    unsupported_card(++token);
    run(2);
    dismiss_storage_dialog();
    editor(ui::Page::Device);
    capture(out, "page-device-sd-error");
    ui::show(ui::Page::Format);
    capture(out, "page-format");
    fake.storage.state = SdState::Formatting;
    run(2);
    ui::show(ui::Page::Format);
    capture(out, "page-format-progress");
    base_snapshot(7, Theme::Light, false);
    unsupported_card(++token);
    run(2);
    dismiss_storage_dialog();
    editor(ui::Page::Device);
    ui::show(ui::Page::Format);
    capture(out, "page-format-ar");
    base_snapshot(0, Theme::Dark, false);
    run(2);
    ui::go_home();

    // Wi-Fi settings: connected, off, joining with a wrong password, Arabic
    base_snapshot(0, Theme::Dark, false);
    run(2);
    editor(ui::Page::Wifi);
    capture(out, "page-wifi");
    fake.prefs.wifi = 0;
    fake_networks(false);
    fake.wifi.state = WifiState::Off;
    run(2);
    editor(ui::Page::Wifi);
    capture(out, "page-wifi-off");
    base_snapshot(0, Theme::Light, false);
    fake_networks(false);
    fake.wifi.error = WifiError::WrongPassword;
    std::snprintf(fake.wifi.ssid, sizeof(fake.wifi.ssid), "%s", "FRITZ!Box 7590 KQ");
    run(2);
    editor(ui::Page::Wifi);
    capture(out, "page-wifi-error");
    base_snapshot(7, Theme::Dark, false);
    run(2);
    editor(ui::Page::Wifi);
    capture(out, "page-wifi-ar");

    // Location and time zone search
    base_snapshot(0, Theme::Dark, false);
    run(2);
    editor(ui::Page::Location);
    capture(out, "page-location");
    ui::show(ui::Page::Zone);
    capture(out, "page-zone");
    base_snapshot(1, Theme::Light, false);
    run(2);
    editor(ui::Page::Location);
    ui::show(ui::Page::Zone);
    lv_textarea_set_text(lv_obj_get_child(lv_obj_get_child(lv_screen_active(), 1), 0), "new");
    capture(out, "page-zone-search");

    // First-run setup: language, Wi-Fi, joining, then the summary after
    // detection; the offline path through the time zone search.
    base_snapshot(0, Theme::Dark, false);
    fake.prefs = Preferences{};
    fake_networks(false);
    fake.clock_ok = fake.schedule_ok = false;
    fake.time_source = TimeSource::None;
    run(2);
    ui::wizard_start();
    capture(out, "wizard-1-language");
    ui::show(ui::Page::Wifi);
    capture(out, "wizard-2-wifi");
    // Body: heading, list header, networks, hint.
    lv_obj_t *list = lv_obj_get_child(lv_obj_get_child(lv_screen_active(), 1), 2);
    lv_obj_send_event(lv_obj_get_child(list, 0), LV_EVENT_CLICKED, nullptr);
    run(2);
    capture(out, "wizard-2-join");
    fake_networks(true);
    fake.clock_ok = true;
    fake.time_source = TimeSource::Network;
    run(2);
    ui::show(ui::Page::Summary);
    capture(out, "wizard-3-detecting");
    fake_detection(true);
    run(3);
    capture(out, "wizard-3-summary");
    ui::show(ui::Page::Zone);
    capture(out, "wizard-3-zone");

    base_snapshot(7, Theme::Dark, false);
    fake.prefs = Preferences{};
    fake.prefs.locale = 7;
    fake_networks(true);
    run(2);
    ui::wizard_start();
    ui::show(ui::Page::Summary);
    fake_detection(true);
    run(3);
    capture(out, "wizard-3-summary-ar");

    base_snapshot(0, Theme::Light, false);
    fake.prefs = Preferences{};
    fake.prefs.theme = uint8_t(Theme::Light);
    fake_networks(false);
    fake.clock_ok = fake.schedule_ok = false;
    fake.time_source = TimeSource::None;
    run(2);
    ui::wizard_start();
    ui::show(ui::Page::Zone);
    capture(out, "wizard-offline-zone");
    ui::show(ui::Page::Summary);
    capture(out, "wizard-offline-summary");
    return 0;
}
