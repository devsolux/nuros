#include "spi_bus.h"
#include "pins.h"
#include "esp_log.h"
#include "freertos/semphr.h"

static const char *tag = "spi_bus";
static StaticSemaphore_t mutex_storage;
static SemaphoreHandle_t mutex;
// Both flags are written only while the mutex is held.
static bool handed_off;
static bool attached;

esp_err_t board_spi_bus_init(void)
{
    if (!mutex) mutex = xSemaphoreCreateMutexStatic(&mutex_storage);
    return mutex ? ESP_OK : ESP_ERR_NO_MEM;
}

bool board_spi_bus_take(TickType_t timeout)
{
    return mutex && xSemaphoreTake(mutex, timeout) == pdTRUE;
}

void board_spi_bus_give(void)
{
    if (mutex) xSemaphoreGive(mutex);
}

void board_spi_bus_handoff(void)
{
    handed_off = true;
}

esp_err_t board_spi_bus_attach(void)
{
    if (attached) return ESP_OK;
    if (!handed_off) return ESP_ERR_INVALID_STATE;
    const spi_bus_config_t bus = {
        .mosi_io_num = NUROS_SPI_MOSI,
        .miso_io_num = NUROS_SD_MISO,
        .sclk_io_num = NUROS_SPI_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .data4_io_num = -1,
        .data5_io_num = -1,
        .data6_io_num = -1,
        .data7_io_num = -1,
    };
    const esp_err_t err = spi_bus_initialize(NUROS_SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(tag, "SPI host: %s", esp_err_to_name(err));
        return err;
    }
    attached = true;
    return ESP_OK;
}
