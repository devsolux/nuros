#include "controller.h"

#include <cstdlib>
#include <cstring>
#include <sys/time.h>
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "schedule.h"
#include "storage/sd_card.h"

namespace nuros {
namespace {

constexpr char kTag[] = "controller";
constexpr TickType_t kPollTicks = pdMS_TO_TICKS(250);
constexpr int64_t kJumpToleranceSeconds = 2;
constexpr int64_t kDiagnosticsIntervalUs = 3600LL * 1000000;
constexpr uint32_t kControllerStack = 8192;
constexpr uint32_t kRetainedMagic = 0x4E555254;  // "NURT"

// Survives software, panic and watchdog resets but not power loss.
RTC_NOINIT_ATTR uint32_t retained_magic;

QueueHandle_t commands, snapshots;
TaskHandle_t ui_task;
Snapshot state;
Agenda agenda;
uint32_t last_alert;
bool ledger_ok;
int64_t visual_until;

void mark_time(TimeSource source)
{
    state.time_source = source;
    retained_magic = kRetainedMagic;
}

bool plausible(time_t now)
{
    tm utc{};
    return gmtime_r(&now, &utc) && prayer_date_valid(civil_date(utc));
}

void restore_time_source()
{
    const esp_reset_reason_t reason = esp_reset_reason();
    const bool power_lost = reason == ESP_RST_POWERON || reason == ESP_RST_BROWNOUT ||
                            reason == ESP_RST_UNKNOWN;
    if (!power_lost && retained_magic == kRetainedMagic && plausible(time(nullptr))) {
        state.time_source = TimeSource::Retained;
    } else {
        retained_magic = 0;
        state.time_source = TimeSource::None;
    }
    ESP_LOGI(kTag, "Reset reason %d, time %s", int(reason),
             state.time_source == TimeSource::Retained ? "retained" : "unknown");
}

Result apply(Command &cmd)
{
    cmd.prefs.wifi = state.prefs.wifi;  // Changed only through the Wi-Fi requests
    if (!preferences_valid(cmd.prefs) || !activate_zone(cmd.prefs.zone, cmd.prefs.zone_rule)) {
        activate_zone(state.prefs.zone, state.prefs.zone_rule);
        return Result::Invalid;
    }
    time_t instant{};
    if (cmd.manual && !manual_instant(cmd.manual_date, cmd.hour, cmd.minute, instant)) {
        activate_zone(state.prefs.zone, state.prefs.zone_rule);
        return Result::Clock;
    }
    if (save_preferences(cmd.prefs) != ESP_OK) {
        activate_zone(state.prefs.zone, state.prefs.zone_rule);
        state.storage_error = true;
        return Result::Storage;
    }
    state.storage_error = !ledger_ok;
    state.prefs = cmd.prefs;
    agenda = {};
    media_configure(state.prefs);
    if (cmd.manual) {
        timeval value{instant, 0};
        if (settimeofday(&value, nullptr) != 0) return Result::Clock;
        mark_time(TimeSource::Manual);
    }
    // Setup may scan without consent; finishing it without Wi-Fi stops the radio.
    if (!state.prefs.wifi) station_enable(false);
    return Result::Ok;
}

// Persists the Wi-Fi consent. The radio and this session follow it even if
// NVS fails, so a later Save does not undo the user's choice.
Result set_wifi_consent(bool on)
{
    if (state.prefs.wifi == uint8_t(on)) return Result::Ok;
    Preferences next = state.prefs;
    next.wifi = on;
    const bool saved = save_preferences(next) == ESP_OK;
    state.prefs = next;
    if (saved) return Result::Ok;
    state.storage_error = true;
    return Result::Storage;
}

// Turns the radio on and reconnects to the saved network, if any.
esp_err_t start_station()
{
    Credentials saved{};
    const bool known = load_credentials(saved) == ESP_OK;
    state.wifi_saved = known;
    const esp_err_t err = station_enable(true, known ? &saved : nullptr);
    mbedtls_platform_zeroize(&saved, sizeof(saved));
    return err;
}

Result wifi_request(Command &cmd)
{
    switch (cmd.request) {
    case Request::WifiEnable: {
        const Result result = set_wifi_consent(cmd.on);
        if (!cmd.on) station_enable(false);
        else if (start_station() != ESP_OK) return Result::Wifi;
        return result;
    }
    case Request::WifiConnect: {
        if (!cmd.credentials.ssid[0]) return Result::Invalid;
        const Result result = set_wifi_consent(true);
        if (station_enable(true) != ESP_OK || station_connect(cmd.credentials) != ESP_OK) return Result::Wifi;
        return result;
    }
    case Request::WifiForget:
        station_forget();
        state.wifi_saved = false;
        return erase_credentials() == ESP_OK ? Result::Ok : Result::Storage;
    default: return Result::Invalid;
    }
}

void dispatch(Command &cmd)
{
    if (cmd.request == Request::Preview) {
        // Picker: hear the tapped recording once at the draft's volume.
        if (adhan_selection_valid(cmd.preview, sizeof(cmd.preview)) && cmd.prefs.volume <= 100) {
            media_preview(cmd.preview, cmd.prefs.volume);
        }
        return;
    }
    if (cmd.request == Request::StopPreview) {
        media_stop_preview();
        return;
    }
    if (cmd.request == Request::WifiScan) {
        // During first-run setup the list is shown before the user decides.
        if (state.prefs.wifi || !state.prefs.configured) {
            if (station_enable(true) == ESP_OK) station_scan();
        }
        return;
    }
    if (cmd.request == Request::Locate) {
        if (state.online) locate_start();
        return;
    }
    state.result = Result::Ok;
    switch (cmd.request) {
    case Request::Save: state.result = apply(cmd); break;
    case Request::Reset:
        media_stop();
        if (erase_preferences() == ESP_OK) {
            ESP_LOGW(kTag, "Factory reset; restarting");
            esp_restart();
        }
        state.result = Result::Storage;
        break;
    case Request::Rescan: storage_rescan(); break;
    case Request::Download: media_sync(state.prefs.downloads && state.online && state.clock_ok); break;
    case Request::Stop: media_stop(); break;
    case Request::TestSound: media_alert(false); break;
    case Request::FormatCard:
        // Destructive: only for the card the user confirmed (token and CID).
        if (!storage_format(cmd.storage_token)) state.result = Result::Invalid;
        break;
    case Request::WifiEnable:
    case Request::WifiConnect:
    case Request::WifiForget: state.result = wifi_request(cmd); break;
    case Request::Preview:
    case Request::StopPreview:
    case Request::WifiScan:
    case Request::Locate: break;  // Handled above
    }
    ++state.completed;
}

// Delivers at most one alert per (date, prayer). The ledger is committed before
// playback so that a restart or backward clock change cannot repeat it.
void dispatch_alert(time_t now)
{
    const DueAlert due = due_alert(agenda, now, state.prefs.alerts);
    if (due.slot < 0) return;
    if (ledger_ok && due.key > last_alert) {
        if (save_alert_mark(due.key) != ESP_OK) {
            // Fail closed: without a durable ledger, stop scheduled delivery.
            ledger_ok = false;
            state.storage_error = true;
            ESP_LOGE(kTag, "Alert ledger write failed; scheduled alerts suspended");
            return;
        }
        last_alert = due.key;
        visual_until = esp_timer_get_time() + (kAlertWindowSeconds - due.age) * 1000000LL;
        media_alert(due.slot == int(PrayerTimeSlot::Fajr));
    }
    if (due.key == last_alert && esp_timer_get_time() < visual_until) state.alert = due.slot;
}

void tick()
{
    static time_t previous;
    static int64_t previous_us;
    const time_t now = time(nullptr);
    const int64_t now_us = esp_timer_get_time();
    // A discontinuous wall-clock change (manual entry or an SNTP step) cancels
    // playback and visual alerts. DST transitions are not jumps: time() is UTC.
    if (previous_us && llabs(int64_t(now - previous) - (now_us - previous_us) / 1000000) > kJumpToleranceSeconds) {
        media_stop();
        visual_until = 0;
    }
    previous = now;
    previous_us = now_us;

    tm local{};
    state.clock_ok = state.time_source != TimeSource::None && plausible(now) &&
                     localtime_r(&now, &local) && prayer_date_valid(civil_date(local));
    state.schedule_ok = false;
    state.alert = -1;
    state.next_slot = -1;
    state.next_minute = -1;
    state.progress = 0;
    state.window = -1;
    state.qiyam_active = false;
    if (!state.clock_ok) {
        agenda = {};
        state.date = {};
        return;
    }
    state.date = civil_date(local);
    state.minute = local.tm_hour * 60 + local.tm_min;
    if (!state.prefs.configured) return;
    if (!prayer_date_equal(agenda.today.date, state.date)) agenda.calculate(state.prefs.prayer, state.date);
    if (!agenda.today.available) return;

    state.schedule_ok = true;
    state.hijri = agenda.today.hijri;
    const Boundary next = next_prayer(agenda, now);
    state.next_slot = next.slot;
    state.remaining = next.slot >= 0 ? int64_t(next.at - now) : 0;
    if (next.slot >= 0) {
        tm next_local{};
        localtime_r(&next.at, &next_local);
        state.next_minute = next_local.tm_hour * 60 + next_local.tm_min;
        const Boundary previous = previous_boundary(agenda, now);
        if (previous.slot >= 0 && next.at > previous.at) {
            state.progress = int((int64_t(now - previous.at) * 1000) / int64_t(next.at - previous.at));
        }
    }
    state.window = current_window(agenda, now);
    constexpr int isha = static_cast<int>(PrayerTimeSlot::Isha);
    constexpr int qiyam = static_cast<int>(PrayerTimeSlot::Qiyam);
    state.qiyam_active = state.window == isha &&
        (now >= agenda.today.at[qiyam] ||
         (agenda.yesterday.available && now < agenda.today.at[0] && now >= agenda.yesterday.at[qiyam]));
    for (unsigned i = 0; i < kPrayerTimeSlotCount; ++i) {
        tm value{};
        localtime_r(&agenda.today.at[i], &value);
        state.times[i] = uint16_t(value.tm_hour * 60 + value.tm_min);
    }
    dispatch_alert(now);
}

void log_diagnostics()
{
    ESP_LOGI(kTag, "Heap internal free %u min %u largest DMA %u; PSRAM free %u min %u",
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
             unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)));
    // ESP-IDF reports stack high-water marks in bytes.
    ESP_LOGI(kTag, "Stack headroom controller %u, ui %u, media %u, storage %u bytes",
             unsigned(uxTaskGetStackHighWaterMark(nullptr)),
             ui_task ? unsigned(uxTaskGetStackHighWaterMark(ui_task)) : 0u,
             media_stack_headroom(), storage_stack_headroom());
}

void run(void *parameter)
{
    const bool display_ready = parameter != nullptr;
    restore_time_source();
    const esp_err_t storage = storage_init();
    if (storage == ESP_OK) {
        esp_err_t err = load_preferences(state.prefs);
        state.storage_error = err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND;
        if (err != ESP_OK) state.prefs = Preferences{};
        err = load_alert_mark(last_alert);
        ledger_ok = err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND;
        if (err != ESP_OK) last_alert = 0;
        state.storage_error |= !ledger_ok;
    } else {
        ESP_LOGE(kTag, "NVS unavailable: %s", esp_err_to_name(storage));
        state.storage_error = true;
    }
    activate_zone(state.prefs.zone, state.prefs.zone_rule);
    media_configure(state.prefs);
    state.wifi_persistent = credentials_persistent();
    if (state.prefs.wifi && start_station() != ESP_OK) ESP_LOGE(kTag, "Wi-Fi start failed");
    // Publish before SD access so that first-run controls appear immediately.
    // The storage manager mounts in the background and never writes to the
    // card on its own; preferences stay in NVS.
    xQueueOverwrite(snapshots, &state);
    if (!storage_start(display_ready)) ESP_LOGE(kTag, "Storage manager allocation failed");
    media_start();

    const bool watchdog = esp_task_wdt_add(nullptr) == ESP_OK;
    // Last card, download permission and selections handed to the media task.
    uint32_t synced_card = 0;
    bool synced_fetch = false, sync_requested = false;
    char synced_adhan[kAdhanFileCapacity] = "", synced_fajr[kAdhanFileCapacity] = "";
    int64_t diagnostics_at = esp_timer_get_time();
    for (;;) {
        Command cmd{};
        if (xQueueReceive(commands, &cmd, kPollTicks) == pdTRUE) {
            dispatch(cmd);
            mbedtls_platform_zeroize(&cmd.credentials, sizeof(cmd.credentials));
        }
        station_poll();
        if (station_take_time_sync()) mark_time(TimeSource::Network);
        Credentials joined{};
        if (station_take_joined(joined)) {
            // Remember the network only where NVS is encrypted (docs/SECURITY.md#credentials).
            const esp_err_t err = save_credentials(joined);
            state.wifi_saved = err == ESP_OK;
            if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
                ESP_LOGE(kTag, "Wi-Fi credentials not saved: %s", esp_err_to_name(err));
            }
            mbedtls_platform_zeroize(&joined, sizeof(joined));
        }
        tick();
        state.online = station_online();
        station_info(state.wifi);
        locate_info(state.locate);
        // Offline first: look for the selected recordings on every mounted card
        // (including one swapped while running) and download them when the
        // user consented, the station is online and the clock is valid for
        // TLS. Requested once per change of card, selection or permission.
        const StorageInfo card = storage_info();
        const bool fetch = state.prefs.downloads && state.online && state.clock_ok;
        if (card.generation != synced_card || fetch != synced_fetch ||
            std::strncmp(state.prefs.adhan, synced_adhan, sizeof(synced_adhan)) != 0 ||
            std::strncmp(state.prefs.fajr_adhan, synced_fajr, sizeof(synced_fajr)) != 0) {
            synced_card = card.generation;
            synced_fetch = fetch;
            std::memcpy(synced_adhan, state.prefs.adhan, sizeof(synced_adhan));
            std::memcpy(synced_fajr, state.prefs.fajr_adhan, sizeof(synced_fajr));
            sync_requested = false;
        }
        if (card.ready && (state.prefs.adhan[0] || state.prefs.fajr_adhan[0]) && !sync_requested) {
            media_sync(fetch);
            sync_requested = true;
        }
        state.media = media_info();
        state.storage = card;
        xQueueOverwrite(snapshots, &state);
        if (esp_timer_get_time() >= diagnostics_at) {
            log_diagnostics();
            diagnostics_at = esp_timer_get_time() + kDiagnosticsIntervalUs;
        }
        if (watchdog) esp_task_wdt_reset();
    }
}

}  // namespace

bool controller_start(bool display_ready)
{
    ui_task = xTaskGetCurrentTaskHandle();
    commands = xQueueCreate(1, sizeof(Command));
    snapshots = xQueueCreate(1, sizeof(Snapshot));
    // The parameter only signals display readiness; it is never dereferenced.
    void *parameter = display_ready ? static_cast<void *>(&state) : nullptr;
    return commands && snapshots &&
           xTaskCreate(run, "controller", kControllerStack, parameter, 4, nullptr) == pdPASS;
}

bool controller_send(const Command &command) { return xQueueSend(commands, &command, 0) == pdTRUE; }

bool controller_read(Snapshot &snapshot) { return xQueuePeek(snapshots, &snapshot, 0) == pdTRUE; }

}  // namespace nuros
