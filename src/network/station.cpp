#include "station.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "mbedtls/platform_util.h"

namespace nuros {
namespace {

constexpr char kTag[] = "station";
constexpr int64_t kSecondUs = 1000000;
// A join chosen by the user gives up after this many failed attempts, or when
// no address arrives in time. Consecutive rejections of the password end it
// after kAuthFailures.
constexpr unsigned kJoinAttempts = 3;
constexpr unsigned kAuthFailures = 2;
constexpr int64_t kJoinTimeoutUs = 30 * kSecondUs;
// One connection attempt without an outcome (for example associated, but no
// DHCP lease) ends after this time and counts as a failure.
constexpr int64_t kAttemptUs = 20 * kSecondUs;
// Reconnecting to a known network backs off and then retries at a fixed slow
// rate while Wi-Fi stays on, so an outage of the router never needs a visit.
constexpr int64_t kBackoffUs[] = {1 * kSecondUs, 2 * kSecondUs, 4 * kSecondUs, 8 * kSecondUs,
                                  16 * kSecondUs, 32 * kSecondUs, 60 * kSecondUs};
constexpr int64_t kSlowRetryUs = 300 * kSecondUs;
constexpr int64_t kReachTimeoutUs = 60 * kSecondUs;  // Time server answer after connecting
constexpr int64_t kScanWaitUs = 15 * kSecondUs;      // Pending scan while a connection attempt runs
constexpr int64_t kSwitchUs = 2 * kSecondUs;         // Wait for the event of our own disconnect
constexpr uint16_t kScanRecords = 20;

enum class Phase : uint8_t { Idle, Connecting, Connected };

// Published by event and SNTP callbacks; consumed by station_poll().
std::atomic<bool> online{}, got_ip{}, associated{}, disconnected{}, scan_done{}, scan_ok{}, time_synced{}, reached{};
std::atomic<uint16_t> last_reason{};

bool initialized, started, enabled, sntp, configured;
Phase phase = Phase::Idle;
bool joining, joined, scanning;
bool in_flight;          // esp_wifi_connect() issued, no outcome yet
bool switching, resume;  // Our own disconnect is pending; reconnect afterwards
unsigned attempts, auth_failures;
int64_t retry_at, join_deadline, attempt_until, connected_at, scan_pending_until, switch_until;
WifiError error = WifiError::None, last_failure = WifiError::Failed;
// The driver refuses a configuration while connecting, so a new network is
// applied just before its first attempt; `pending` is zeroized afterwards.
Credentials pending;
bool pending_config;
// The network in use while a join runs, to return to if the join fails.
Credentials fallback;
bool has_fallback;
uint8_t joins;
WifiError join_error = WifiError::None;
Reach reach = Reach::Unknown;
char current_ssid[33];
uint8_t scans, network_count;
Network networks[kMaxNetworks];

void on_time_sync(struct timeval *)
{
    time_synced = true;
    reached = true;
}

void event(void *, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        online = true;
        got_ip = true;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        online = false;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        associated = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const auto *info = static_cast<const wifi_event_sta_disconnected_t *>(data);
        last_reason = info ? info->reason : 0;
        online = false;
        associated = false;
        disconnected = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        const auto *info = static_cast<const wifi_event_sta_scan_done_t *>(data);
        scan_ok = info && info->status == 0;
        scan_done = true;
    }
}

esp_err_t init()
{
    if (initialized) return ESP_OK;
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    static esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    if (!netif) return ESP_ERR_NO_MEM;
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;  // NurOS stores credentials itself, only in encrypted NVS
    err = esp_wifi_init(&config);
    if (err != ESP_OK) return err;
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event, nullptr);
    if (err == ESP_OK) err = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, event, nullptr);
    if (err != ESP_OK) {
        esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, event);
        esp_event_handler_unregister(IP_EVENT, ESP_EVENT_ANY_ID, event);
        esp_wifi_deinit();
        return err;
    }
    initialized = true;
    return ESP_OK;
}

esp_err_t start_radio()
{
    esp_err_t err = init();
    if (err != ESP_OK || started) return err;
    err = esp_wifi_start();
    if (err != ESP_OK) return err;
    // Events of an earlier radio session (stop, scan stop) must not count now.
    got_ip = associated = disconnected = scan_done = false;
    last_reason = 0;
    started = true;
    return ESP_OK;
}

void wipe(Credentials &credentials) { mbedtls_platform_zeroize(&credentials, sizeof(credentials)); }

void drop_pending()
{
    wipe(pending);
    pending_config = false;
}

void drop_fallback()
{
    wipe(fallback);
    has_fallback = false;
}

bool supported(wifi_auth_mode_t mode)
{
    switch (mode) {
    case WIFI_AUTH_OPEN:
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK: return true;
    default: return false;  // WEP, WPA1-only, enterprise and other schemes
    }
}

// Reasons that a rejected password produces (WPA2 handshake, WPA3 SAE). A weak
// signal can cause them too, so only consecutive ones count.
bool auth_failure(uint16_t reason)
{
    return reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
           reason == WIFI_REASON_HANDSHAKE_TIMEOUT;
}

bool not_found(uint16_t reason)
{
    return reason == WIFI_REASON_NO_AP_FOUND || reason == WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY ||
           reason == WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD ||
           reason == WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD;
}

void stop_sntp()
{
    if (sntp) esp_netif_sntp_deinit();
    sntp = false;
}

// Ends the current link. The next connection attempt waits for the
// disconnect event (or kSwitchUs), so that it is not counted as a failure.
void drop_link(bool reconnect, int64_t now)
{
    switching = false;
    if (started && (in_flight || associated || phase == Phase::Connected)) {
        switching = true;
        switch_until = now + kSwitchUs;
        esp_wifi_disconnect();
    }
    in_flight = false;
    resume = reconnect;
    retry_at = reconnect && !switching ? now : 0;
}

void give_up(WifiError reason, int64_t now)
{
    drop_link(false, now);
    drop_pending();
    phase = Phase::Idle;
    error = reason;
    joining = false;
}

void collect_scan()
{
    uint16_t number = kScanRecords;
    auto *records = static_cast<wifi_ap_record_t *>(calloc(number, sizeof(wifi_ap_record_t)));
    if (!records || esp_wifi_scan_get_ap_records(&number, records) != ESP_OK) number = 0;
    network_count = 0;
    for (uint16_t i = 0; i < number; ++i) {
        const wifi_ap_record_t &ap = records[i];
        const char *ssid = reinterpret_cast<const char *>(ap.ssid);
        // Hidden networks are joined by name; this radio scans 2.4 GHz only.
        if (!ssid[0] || ap.primary > 14 || !supported(ap.authmode)) continue;
        Network *slot = nullptr;
        for (uint8_t j = 0; j < network_count; ++j) {
            if (std::strncmp(networks[j].ssid, ssid, sizeof(networks[j].ssid)) == 0) slot = &networks[j];
        }
        if (slot) {
            slot->rssi = std::max(slot->rssi, ap.rssi);  // Same network on several access points
            continue;
        }
        if (network_count < kMaxNetworks) {
            slot = &networks[network_count++];
        } else {
            slot = std::min_element(networks, networks + kMaxNetworks,
                                    [](const Network &a, const Network &b) { return a.rssi < b.rssi; });
            if (slot->rssi >= ap.rssi) continue;
        }
        *slot = {};
        std::memcpy(slot->ssid, ssid, strnlen(ssid, sizeof(slot->ssid) - 1));
        slot->rssi = ap.rssi;
        slot->secure = ap.authmode != WIFI_AUTH_OPEN;
    }
    free(records);
    std::sort(networks, networks + network_count, [](const Network &a, const Network &b) { return a.rssi > b.rssi; });
    if (number == 0) esp_wifi_clear_ap_list();
    ++scans;
}

esp_err_t configure(const Credentials &input)
{
    wifi_config_t config{};
    std::memcpy(config.sta.ssid, input.ssid, strnlen(input.ssid, sizeof(config.sta.ssid)));
    std::memcpy(config.sta.password, input.password, strnlen(input.password, sizeof(config.sta.password)));
    // WPA2 is the minimum for a password; WPA3 and mixed networks also qualify.
    config.sta.threshold.authmode = input.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.pmf_cfg.capable = true;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    const esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    mbedtls_platform_zeroize(&config, sizeof(config));
    return err;
}

esp_err_t begin(const Credentials &input, bool join)
{
    const esp_err_t err = start_radio();
    if (err != ESP_OK) return err;
    const int64_t now = esp_timer_get_time();
    if (scanning) {
        esp_wifi_scan_stop();
        scanning = false;
    }
    drop_link(true, now);
    if (&input != &pending) pending = input;
    pending_config = configured = true;
    std::memset(current_ssid, 0, sizeof(current_ssid));
    std::memcpy(current_ssid, input.ssid, strnlen(input.ssid, sizeof(current_ssid) - 1));
    phase = Phase::Connecting;
    joining = join;
    joined = false;
    error = WifiError::None;
    last_failure = WifiError::Failed;
    reach = Reach::Unknown;
    attempts = auth_failures = 0;
    join_deadline = now + kJoinTimeoutUs;
    return ESP_OK;
}

int64_t backoff(unsigned attempt)
{
    constexpr unsigned steps = sizeof(kBackoffUs) / sizeof(kBackoffUs[0]);
    return attempt < steps ? kBackoffUs[attempt] : kSlowRetryUs;
}

// Keeps the network in use, unless the join is for that same network.
void keep_fallback(const char *next_ssid)
{
    drop_fallback();
    if (!configured || phase == Phase::Idle) return;  // Nothing working to return to
    if (pending_config) {
        fallback = pending;
    } else {
        wifi_config_t config{};
        if (esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK) {
            std::memcpy(fallback.ssid, config.sta.ssid, strnlen(reinterpret_cast<char *>(config.sta.ssid), 32));
            std::memcpy(fallback.password, config.sta.password,
                        strnlen(reinterpret_cast<char *>(config.sta.password), 64));
        }
        mbedtls_platform_zeroize(&config, sizeof(config));
    }
    has_fallback = fallback.ssid[0] && std::strncmp(fallback.ssid, next_ssid, sizeof(fallback.ssid)) != 0;
    if (!has_fallback) drop_fallback();
}

// Ends a join the user started and publishes its outcome. After a failure the
// station returns to the network that was in use before, if any.
void end_join(WifiError result, int64_t now)
{
    joining = false;
    join_error = result;
    ++joins;
    if (result == WifiError::None) {
        drop_fallback();
        return;
    }
    give_up(result, now);
    if (has_fallback) {
        pending = fallback;
        drop_fallback();
        begin(pending, false);
    }
}

// Counts a failed connection attempt and schedules the next one.
void attempt_failed(WifiError failure, bool rejected, uint16_t reason, int64_t now)
{
    in_flight = false;
    ++attempts;
    last_failure = failure;
    auth_failures = rejected ? auth_failures + 1 : 0;
    const bool wrong_password = auth_failures >= kAuthFailures;
    if (joining && (wrong_password || attempts >= kJoinAttempts)) {
        // Repeating a rejected password helps nobody and may lock the router.
        ESP_LOGW(kTag, "Join failed (reason %u)", reason);
        end_join(wrong_password ? WifiError::WrongPassword : failure, now);
        return;
    }
    // A known network keeps being retried, more and more slowly, so an outage
    // of the router never needs a visit. A rejection is still reported.
    if (wrong_password) error = WifiError::WrongPassword;
    retry_at = now + backoff(joining ? 0 : attempts - 1);
}

// Applies a pending configuration and starts one connection attempt.
void connect(int64_t now)
{
    if (pending_config) {
        const esp_err_t err = configure(pending);
        if (err == ESP_ERR_WIFI_STATE) {  // Still connecting: end that and retry
            esp_wifi_disconnect();
            attempt_failed(WifiError::Failed, false, 0, now);
            return;
        }
        drop_pending();
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "Configuration failed: %s", esp_err_to_name(err));
            if (joining) end_join(WifiError::Failed, now);
            else give_up(WifiError::Failed, now);
            return;
        }
    }
    const esp_err_t err = esp_wifi_connect();
    // ESP_ERR_WIFI_CONN: an attempt is already running; wait for its outcome.
    if (err == ESP_OK || err == ESP_ERR_WIFI_CONN) {
        in_flight = true;
        attempt_until = now + kAttemptUs;
        return;
    }
    attempt_failed(WifiError::Failed, false, 0, now);
}

void handle_disconnect(int64_t now)
{
    const uint16_t reason = last_reason.load();
    in_flight = false;
    if (switching) {
        switching = false;  // Caused by our own disconnect
        if (resume && phase == Phase::Connecting && !retry_at) retry_at = now;
        return;
    }
    if (phase == Phase::Connected) {
        ESP_LOGW(kTag, "Connection lost (reason %u); reconnecting", reason);
        phase = Phase::Connecting;
        reach = Reach::Unknown;
        attempts = auth_failures = 0;
        retry_at = now + backoff(0);
        return;
    }
    if (phase != Phase::Connecting) return;
    attempt_failed(not_found(reason) ? WifiError::NotFound : WifiError::Failed, auth_failure(reason), reason, now);
}

}  // namespace

bool station_online() { return online.load(); }
bool station_take_time_sync() { return time_synced.exchange(false); }

esp_err_t station_enable(bool on, const Credentials *saved)
{
    if (!on) {
        stop_sntp();
        if (started) {
            esp_wifi_stop();
            wifi_config_t empty{};
            esp_wifi_set_config(WIFI_IF_STA, &empty);
        }
        started = enabled = configured = scanning = joining = joined = switching = resume = in_flight = false;
        drop_pending();
        drop_fallback();
        online = got_ip = associated = disconnected = scan_done = reached = false;
        phase = Phase::Idle;
        error = WifiError::None;
        reach = Reach::Unknown;
        retry_at = scan_pending_until = 0;
        network_count = 0;
        std::memset(current_ssid, 0, sizeof(current_ssid));
        return ESP_OK;
    }
    enabled = true;
    if (saved && saved->ssid[0]) return begin(*saved, false);
    return start_radio();
}

esp_err_t station_scan()
{
    if (!enabled) return ESP_ERR_INVALID_STATE;
    const esp_err_t err = start_radio();
    if (err != ESP_OK) return err;
    if (!scanning) scan_pending_until = esp_timer_get_time() + kScanWaitUs;
    return ESP_OK;
}

esp_err_t station_connect(const Credentials &credentials)
{
    if (!enabled || !credentials.ssid[0]) return ESP_ERR_INVALID_ARG;
    // A join replacing another join keeps the fallback of the first one.
    if (!joining) keep_fallback(credentials.ssid);
    return begin(credentials, true);
}

void station_forget()
{
    if (scanning) {
        esp_wifi_scan_stop();
        scanning = false;
    }
    give_up(WifiError::None, esp_timer_get_time());
    drop_fallback();
    if (started) {
        wifi_config_t empty{};
        esp_wifi_set_config(WIFI_IF_STA, &empty);
    }
    configured = joined = false;
    reach = Reach::Unknown;
    online = false;
    std::memset(current_ssid, 0, sizeof(current_ssid));
}

bool station_take_joined(Credentials &credentials)
{
    if (!joined) return false;
    joined = false;
    credentials = {};
    wifi_config_t config{};
    if (esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK) return false;
    std::memcpy(credentials.ssid, config.sta.ssid, strnlen(reinterpret_cast<char *>(config.sta.ssid), 32));
    std::memcpy(credentials.password, config.sta.password,
                strnlen(reinterpret_cast<char *>(config.sta.password), 64));
    mbedtls_platform_zeroize(&config, sizeof(config));
    return true;
}

void station_poll()
{
    if (!started) return;
    const int64_t now = esp_timer_get_time();
    if (scan_done.exchange(false)) {
        // Only a scan of ours that succeeded replaces the list; a stopped or
        // failed scan leaves it as it was.
        if (scanning && scan_ok.load()) collect_scan();
        else esp_wifi_clear_ap_list();
        scanning = false;
    }
    if (got_ip.exchange(false) && phase == Phase::Connecting) {
        phase = Phase::Connected;
        in_flight = false;
        if (joining) {
            joined = true;
            end_join(WifiError::None, now);
        }
        error = WifiError::None;
        attempts = auth_failures = 0;
        retry_at = 0;
        connected_at = now;
        reach = Reach::Checking;
        reached = false;
        if (!sntp) {
            esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            config.sync_cb = on_time_sync;
            sntp = esp_netif_sntp_init(&config) == ESP_OK;
        } else {
            esp_sntp_restart();  // Confirm reachability on every new connection
        }
    }
    if (disconnected.exchange(false)) handle_disconnect(now);
    if (switching && now > switch_until) {
        switching = false;  // No event arrived; continue anyway
        if (resume && phase == Phase::Connecting) retry_at = now;
    }
    if (phase == Phase::Connected) {
        if (reached.exchange(false)) reach = Reach::Online;
        else if (reach == Reach::Checking && now - connected_at > kReachTimeoutUs) reach = Reach::Offline;
    }
    if (phase == Phase::Connecting && joining && now > join_deadline) {
        ESP_LOGW(kTag, "Join timed out");
        end_join(associated ? WifiError::NoAddress : last_failure, now);
    }
    if (phase == Phase::Connecting && in_flight && now > attempt_until) {
        // Associated without an address, or no outcome at all.
        ESP_LOGW(kTag, "Connection attempt timed out");
        const WifiError failure = associated ? WifiError::NoAddress : WifiError::Failed;
        drop_link(true, now);
        attempt_failed(failure, false, 0, now);
    }
    if (phase == Phase::Connecting && retry_at && now >= retry_at && configured && !switching && !scanning) {
        retry_at = 0;
        connect(now);
    }
    // A scan waits while the station is connecting (the driver refuses it
    // then), and starts once associated or idle.
    if (scan_pending_until && !scanning) {
        if (now > scan_pending_until) {
            scan_pending_until = 0;
        } else if ((!in_flight || associated.load()) && !switching) {
            wifi_scan_config_t config{};
            config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
            if (esp_wifi_scan_start(&config, false) == ESP_OK) {
                scanning = true;
                scan_pending_until = 0;
            }
        }
    }
}

void station_info(WifiInfo &info)
{
    info = {};
    info.joins = joins;
    info.join_error = join_error;
    if (!enabled) return;
    info.state = phase == Phase::Connected ? WifiState::Connected
                 : phase == Phase::Connecting ? WifiState::Connecting
                                              : WifiState::Idle;
    info.error = error;
    info.reach = phase == Phase::Connected ? reach : Reach::Unknown;
    info.scanning = scanning || scan_pending_until != 0;
    info.scans = scans;
    std::memcpy(info.ssid, current_ssid, sizeof(info.ssid));
    if (phase == Phase::Connected) {
        wifi_ap_record_t ap{};
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) info.rssi = ap.rssi;
    }
    info.count = network_count;
    std::memcpy(info.networks, networks, sizeof(info.networks));
}

}  // namespace nuros
