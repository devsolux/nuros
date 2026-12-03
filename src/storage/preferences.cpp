#include "preferences.h"

#include "nvs.h"
#include "nvs_flash.h"

namespace nuros {
namespace {

constexpr char kNamespace[] = "nuros";
constexpr char kPreferencesKey[] = "preferences";
constexpr char kAlertKey[] = "last_alert";
bool storage_ready = false;

bool flag(uint8_t value) { return value <= 1; }

bool zone_valid(const Preferences &p)
{
    if (p.zone < zone_count) return true;
    return p.zone == custom_zone && valid_zone_rule(p.zone_rule, sizeof(p.zone_rule));
}

}  // namespace

bool preferences_valid(const Preferences &p)
{
    return p.schema == kPreferencesSchema && flag(p.configured) && p.locale < kLocaleCount &&
           zone_valid(p) && flag(p.twelve_hour) && flag(p.qiyam) &&
           p.brightness >= kMinimumBrightness && p.brightness <= 100 &&
           p.idle_minutes <= kMaximumIdleMinutes && flag(p.wifi) && p.volume <= 100 &&
           flag(p.muted) && p.alerts <= kAllAlerts && flag(p.streaming) && flag(p.downloads) &&
           p.theme < static_cast<uint8_t>(Theme::Count) && adhan_selection_valid(p.adhan, sizeof(p.adhan)) &&
           adhan_selection_valid(p.fajr_adhan, sizeof(p.fajr_adhan)) &&
           prayer_settings_valid(p.prayer);
}

esp_err_t storage_init()
{
    const esp_err_t err = nvs_flash_init();
    storage_ready = err == ESP_OK;
    return err;
}

esp_err_t load_preferences(Preferences &p)
{
    if (!storage_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (err != ESP_OK) return err;
    Preferences candidate{};
    size_t size = sizeof(candidate);
    err = nvs_get_blob(handle, kPreferencesKey, &candidate, &size);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_INVALID_LENGTH) return ESP_ERR_INVALID_SIZE;
    if (err != ESP_OK) return err;
    if (size != sizeof(candidate) || !preferences_valid(candidate)) return ESP_ERR_INVALID_STATE;
    p = candidate;
    return ESP_OK;
}

esp_err_t save_preferences(const Preferences &p)
{
    if (!preferences_valid(p)) return ESP_ERR_INVALID_ARG;
    if (!storage_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    // NVS skips the flash write when the stored blob is identical.
    err = nvs_set_blob(handle, kPreferencesKey, &p, sizeof(p));
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

esp_err_t erase_preferences()
{
    if (!storage_ready) {
        esp_err_t err = nvs_flash_erase();
        if (err == ESP_OK) err = storage_init();
        return err;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_erase_all(handle);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

esp_err_t load_alert_mark(uint32_t &key)
{
    if (!storage_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (err != ESP_OK) return err;
    err = nvs_get_u32(handle, kAlertKey, &key);
    nvs_close(handle);
    return err;
}

esp_err_t save_alert_mark(uint32_t key)
{
    if (!storage_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_set_u32(handle, kAlertKey, key);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

}  // namespace nuros
