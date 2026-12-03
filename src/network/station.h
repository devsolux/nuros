#pragma once

// Optional Wi-Fi station: asynchronous scanning, connection management with
// bounded retries, SNTP and internet reachability. Only the controller task
// calls these functions; ESP-IDF event and SNTP callbacks only publish atomic
// flags. docs/ARCHITECTURE.md#wi-fi

#include <cstddef>
#include <cstdint>
#include "esp_err.h"

namespace nuros {

struct Credentials {
    char ssid[33]{};
    char password[65]{};
};

constexpr size_t kMaxNetworks = 12;  // Strongest networks kept from one scan

enum class WifiState : uint8_t {
    Off,         // Radio off: the device works offline
    Idle,        // Radio on, no network or retries ended
    Connecting,  // Joining or reconnecting
    Connected,   // Address obtained
};

enum class WifiError : uint8_t { None, WrongPassword, NotFound, NoAddress, Failed };

// Internet reachability, judged by the time server once connected.
enum class Reach : uint8_t { Unknown, Checking, Online, Offline };

struct Network {
    char ssid[33]{};
    int8_t rssi{};   // dBm
    bool secure{};   // WPA2/WPA3 personal; open networks are false
};

struct WifiInfo {
    WifiState state = WifiState::Off;
    WifiError error = WifiError::None;  // Why the last attempt ended
    uint8_t joins{};                    // Completed station_connect() joins; a change means a new outcome
    WifiError join_error = WifiError::None;  // Outcome of the latest join (None: connected)
    Reach reach = Reach::Unknown;
    bool scanning{};
    uint8_t scans{};  // Completed scans; a change means new results
    int8_t rssi{};    // Signal of the connected network
    char ssid[33]{};  // Connected or configured network (not secret)
    uint8_t count{};
    Network networks[kMaxNetworks]{};  // Strongest first, unique names, no hidden networks
};

// Turns the radio off (offline operation) or on. When turning on with a saved
// network, connects to it and keeps reconnecting with bounded backoff.
esp_err_t station_enable(bool on, const Credentials *saved = nullptr);
// Starts an asynchronous scan of 2.4 GHz networks; the radio must be on.
esp_err_t station_scan();
// Joins a network chosen by the user. Gives up after a few attempts, or after
// two consecutive rejections of the password, and reports the outcome in
// WifiInfo::joins and join_error. A failed join returns to the network that
// was in use before.
esp_err_t station_connect(const Credentials &credentials);
// Disconnects and clears the configured network; the radio stays on.
void station_forget();
// Returns true once after a join started by station_connect() obtained an
// address, with the credentials for persistence. The caller zeroizes them.
bool station_take_joined(Credentials &credentials);
void station_poll();
void station_info(WifiInfo &info);
bool station_online();
// Returns true once after each completed SNTP synchronization.
bool station_take_time_sync();

}  // namespace nuros
