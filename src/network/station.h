#pragma once

// Optional Wi-Fi station and SNTP client. Only the controller task calls these
// functions; ESP-IDF event and SNTP callbacks only publish atomic flags.

#include "esp_err.h"

namespace nuros {

struct Credentials {
    char ssid[33]{};
    char password[65]{};
};

// Credentials stay in RAM (WIFI_STORAGE_RAM) and are never persisted.
esp_err_t station_apply(bool enabled, const Credentials &input);
void station_poll();
bool station_online();
// Returns true once after each completed SNTP synchronization.
bool station_take_time_sync();

}  // namespace nuros
