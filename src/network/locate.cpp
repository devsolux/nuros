#include "locate.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

namespace nuros {
namespace {

constexpr char kTag[] = "locate";

#if CONFIG_NUROS_LOCATE
constexpr size_t kReplyLimit = 2048;  // Buffer size: replies of up to 2047 bytes
constexpr int kTimeoutMs = 8000;      // Per network operation
constexpr int64_t kDeadlineUs = 20 * 1000000;  // Per service, however slowly the reply arrives
constexpr uint32_t kStackBytes = 8192;  // TLS handshake with certificate bundle verification
const char *const kServices[] = {CONFIG_NUROS_LOCATE_URL_PRIMARY, CONFIG_NUROS_LOCATE_URL_SECONDARY};
#endif

std::atomic<uint8_t> status{static_cast<uint8_t>(LocateState::Idle)};
std::atomic<uint8_t> generation{};
// Written by the worker before it publishes Done; read by the controller after.
Place result;
uint16_t result_zone;

#if CONFIG_NUROS_LOCATE
// Reads at most kReplyLimit - 1 bytes of a 200 response within kDeadlineUs.
// HTTPS only, no redirects, no cookies; the request carries no identifiers.
bool fetch(const char *url, char *buffer, size_t &length)
{
    length = 0;
    buffer[0] = 0;
    if (std::strncmp(url, "https://", 8) != 0) return false;
    const int64_t deadline = esp_timer_get_time() + kDeadlineUs;
    esp_http_client_config_t config{};
    config.url = url;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = kTimeoutMs;
    config.disable_auto_redirect = true;
    config.keep_alive_enable = false;
    config.buffer_size = 1024;
    esp_http_client_handle_t http = esp_http_client_init(&config);
    if (!http) return false;
    bool ok = false;
    if (esp_http_client_set_header(http, "Accept", "application/json") == ESP_OK &&
        esp_http_client_open(http, 0) == ESP_OK && esp_http_client_fetch_headers(http) >= 0 &&
        esp_http_client_get_status_code(http) == 200) {
        ok = true;
        for (;;) {
            if (esp_timer_get_time() > deadline) {
                ok = false;  // Trickling reply
                break;
            }
            char extra;  // A full buffer accepts the end of the reply, not more data
            const size_t room = kReplyLimit - 1 - length;
            const int n = room ? esp_http_client_read(http, buffer + length, int(room))
                               : esp_http_client_read(http, &extra, 1);
            if (n < 0 || (!room && n > 0)) ok = false;  // Error, or too large for a location reply
            if (n <= 0 || !ok) break;
            length += size_t(n);
        }
    }
    esp_http_client_close(http);
    esp_http_client_cleanup(http);
    buffer[ok ? length : 0] = 0;
    return ok && length > 0;
}

void worker(void *)
{
    char *buffer = static_cast<char *>(malloc(kReplyLimit));
    Place place{};
    bool found = false;
    for (size_t i = 0; buffer && !found && i < sizeof(kServices) / sizeof(kServices[0]); ++i) {
        size_t length = 0;
        if (!kServices[i][0]) continue;
        found = fetch(kServices[i], buffer, length) && parse_place(buffer, length, place);
        // The reply and the position are personal data: never logged.
        if (!found) ESP_LOGW(kTag, "Service %u gave no usable location", unsigned(i + 1));
    }
    free(buffer);
    ESP_LOGI(kTag, "Lookup finished; stack headroom %u B, internal heap free %u B",
             unsigned(uxTaskGetStackHighWaterMark(nullptr)), unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    if (found) {
        result = place;
        result_zone = uint16_t(resolve_zone(place));
    }
    status.store(uint8_t(found ? LocateState::Done : LocateState::Failed), std::memory_order_release);
    generation.fetch_add(1, std::memory_order_release);
    vTaskDelete(nullptr);
}
#endif

}  // namespace

bool locate_start()
{
#if CONFIG_NUROS_LOCATE
    uint8_t expected = status.load();
    if (expected == uint8_t(LocateState::Busy)) return true;
    if (!status.compare_exchange_strong(expected, uint8_t(LocateState::Busy))) return true;
    if (xTaskCreate(worker, "locate", kStackBytes, nullptr, 3, nullptr) != pdPASS) {
        ESP_LOGE(kTag, "Lookup task allocation failed");
        status = uint8_t(LocateState::Failed);
        generation.fetch_add(1);
        return false;
    }
    return true;
#else
    return false;
#endif
}

void locate_info(LocateInfo &info)
{
    info = {};
#if CONFIG_NUROS_LOCATE
    info.state = static_cast<LocateState>(status.load(std::memory_order_acquire));
    info.generation = generation.load(std::memory_order_acquire);
    if (info.state == LocateState::Done) {
        info.place = result;
        info.zone = result_zone;
    }
#else
    info.state = LocateState::Disabled;
#endif
}

}  // namespace nuros
