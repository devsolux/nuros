#include "preferences.h"

#include <cstring>
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

namespace nuros {
namespace {

constexpr char kNamespace[] = "nuros";
constexpr char kPreferencesKey[] = "preferences";
constexpr char kAlertKey[] = "last_alert";
constexpr char kCredentialsKey[] = "wifi";
bool storage_ready = false;

bool flag(uint8_t value) { return value <= 1; }

template <size_t N>
bool terminated(const char (&text)[N])
{
    return std::memchr(text, 0, N) != nullptr;
}

bool zone_valid(const Preferences &p)
{
    if (!terminated(p.zone) || !terminated(p.zone_rule)) return false;
    if (p.zone[0]) return zone_find(p.zone) != nullptr;
    return valid_zone_rule(p.zone_rule, sizeof(p.zone_rule));
}

bool credentials_valid(const Credentials &c)
{
    const size_t password = strnlen(c.password, sizeof(c.password));
    return terminated(c.ssid) && c.ssid[0] && password < sizeof(c.password) && (password == 0 || password >= 8);
}

}  // namespace

bool preferences_valid(const Preferences &p)
{
    return p.schema == kPreferencesSchema && flag(p.configured) && p.locale < kLocaleCount &&
           zone_valid(p) && terminated(p.place) && flag(p.twelve_hour) && flag(p.qiyam) &&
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

namespace nuros {

bool credentials_persistent()
{
#if CONFIG_NVS_ENCRYPTION
    return true;
#else
    return false;
#endif
}

esp_err_t load_credentials(Credentials &credentials)
{
    credentials = {};
    if (!credentials_persistent()) return ESP_ERR_NVS_NOT_FOUND;
    if (!storage_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (err != ESP_OK) return err;
    size_t size = sizeof(credentials);
    err = nvs_get_blob(handle, kCredentialsKey, &credentials, &size);
    nvs_close(handle);
    if (err == ESP_OK && (size != sizeof(credentials) || !credentials_valid(credentials))) err = ESP_ERR_INVALID_STATE;
    if (err != ESP_OK) mbedtls_platform_zeroize(&credentials, sizeof(credentials));
    return err;
}

esp_err_t save_credentials(const Credentials &credentials)
{
    if (!credentials_persistent()) return ESP_ERR_NOT_SUPPORTED;
    if (!credentials_valid(credentials)) return ESP_ERR_INVALID_ARG;
    if (!storage_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(handle, kCredentialsKey, &credentials, sizeof(credentials));
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

esp_err_t erase_credentials()
{
    if (!storage_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_erase_key(handle, kCredentialsKey);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

}  // namespace nuros
