#include "station.h"
#include <atomic>
#include <cstring>
#include <sys/time.h>
#include "esp_event.h"
#include "mbedtls/platform_util.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"

namespace nuros {
namespace {
constexpr unsigned kMaximumAttempts = 5;
constexpr int64_t kInitialBackoffUs = 1000000;
std::atomic<bool> online{}, disconnected{}, time_synced{};
bool initialized, started, sntp;
unsigned attempts;
int64_t retry_at;

void on_time_sync(struct timeval *) { time_synced = true; }

void event(void *, esp_event_base_t base, int32_t id, void *)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) online = true;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        online = false;
        disconnected = true;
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
    config.nvs_enable = 0;
    err = esp_wifi_init(&config);
    if (err != ESP_OK) return err;
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event, nullptr);
    if (err == ESP_OK) err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event, nullptr);
    if (err != ESP_OK) {
        esp_event_handler_unregister(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event);
        esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, event);
        esp_wifi_deinit();
        return err;
    }
    initialized = true;
    return ESP_OK;
}
}

bool station_online() { return online.load(); }
bool station_take_time_sync() { return time_synced.exchange(false); }

esp_err_t station_apply(bool enabled, const Credentials &input)
{
    if (!enabled) {
        if (sntp) { esp_netif_sntp_deinit(); sntp = false; }
        if (started) {
            esp_wifi_stop();
            wifi_config_t empty{};
            esp_wifi_set_config(WIFI_IF_STA, &empty);
        }
        started = false;
        online = false;
        retry_at = 0;
        return ESP_OK;
    }
    if (!input.ssid[0]) return started ? ESP_OK : ESP_ERR_INVALID_ARG;
    esp_err_t err = init();
    if (err != ESP_OK) return err;
    if (started) station_apply(false, {});
    wifi_config_t config{};
    memcpy(config.sta.ssid, input.ssid, strnlen(input.ssid, sizeof(config.sta.ssid)));
    memcpy(config.sta.password, input.password, strnlen(input.password, sizeof(config.sta.password)));
    config.sta.threshold.authmode = input.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    err = esp_wifi_set_config(WIFI_IF_STA, &config);
    mbedtls_platform_zeroize(&config, sizeof(config));
    if (err == ESP_OK) err = esp_wifi_start();
    if (err != ESP_OK) return err;
    started = true;
    disconnected = false;
    attempts = 0;
    retry_at = esp_timer_get_time();
    return ESP_OK;
}

void station_poll()
{
    if (!started) return;
    if (online) {
        attempts = 0;
        retry_at = 0;
        if (!sntp) {
            esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            config.sync_cb = on_time_sync;
            sntp = esp_netif_sntp_init(&config) == ESP_OK;
        }
        return;
    }
    const int64_t now = esp_timer_get_time();
    // Bounded exponential backoff: 1, 2, 4, 8 and 16 seconds, then stop until
    // the user saves the Wi-Fi settings again.
    if (disconnected.exchange(false) && attempts < kMaximumAttempts) {
        retry_at = now + (kInitialBackoffUs << attempts);
    }
    if (retry_at && now >= retry_at && attempts < kMaximumAttempts) {
        ++attempts;
        retry_at = 0;
        if (esp_wifi_connect() != ESP_OK) disconnected = true;
    }
}
}
