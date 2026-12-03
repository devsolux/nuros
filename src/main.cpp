#include <algorithm>
#include "app/controller.h"
#include "board/display.h"
#include "board/pins.h"
#include "board/spi_bus.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "ui/screens.h"

namespace {
constexpr char kTag[] = "nuros";
constexpr uint32_t kMinimumDelayMs = 2;
constexpr uint32_t kMaximumDelayMs = 25;
}  // namespace

// The main task becomes the UI task: it is the only task that calls LVGL.
extern "C" void app_main()
{
    ESP_LOGI(kTag, "NurOS %s, profile %s", esp_app_get_description()->version, NUROS_PROFILE_NAME);
    // The shared bus mutex must exist before the panel sends its commands.
    // Without it the display start fails closed and SD access stays disabled.
    const esp_err_t bus = board_spi_bus_init();
    if (bus != ESP_OK) ESP_LOGE(kTag, "Bus mutex unavailable: %s", esp_err_to_name(bus));
    const esp_err_t display = board_display_start();
    if (display != ESP_OK) ESP_LOGE(kTag, "Display unavailable: %s", esp_err_to_name(display));
    // Prayer scheduling runs even without a display; SD stays off in that case.
    if (!nuros::controller_start(display == ESP_OK)) {
        ESP_LOGE(kTag, "Controller allocation failed");
        return;
    }
    if (display != ESP_OK) return;
    ESP_LOGI(kTag, "Free internal %u, PSRAM %u bytes",
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    nuros::ui_start();
    const bool watchdog = esp_task_wdt_add(nullptr) == ESP_OK;
    for (;;) {
        const uint32_t delay = std::clamp<uint32_t>(lv_timer_handler(), kMinimumDelayMs, kMaximumDelayMs);
        if (watchdog) esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}
