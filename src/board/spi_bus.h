#pragma once

// Shared serial bus on SCK 48, MOSI 47 and MISO 41. During boot the ST7701S
// 3-wire command interface bit-bangs SCK and MOSI; afterwards the SPI2 host
// drives them for the microSD socket and for any later peripheral on the same
// lines. One board-level mutex arbitrates every transaction sequence on these
// lines, whatever its driver. A device-specific mutex is not sufficient.
//
// Rules for bus users:
//  - Hold the mutex for the whole sequence that must not interleave (a panel
//    command batch, an SD card initialization, one sector transfer).
//  - Always take it with a bounded timeout and handle failure.
//  - Never take it from an ISR, a timer callback or the LVGL task.
// FreeRTOS mutexes apply priority inheritance, so a low-priority holder is
// boosted while a higher-priority task waits.

#include <stdbool.h>
#include "driver/spi_common.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NUROS_SPI_HOST SPI2_HOST

// Creates the bus mutex. Call once from app_main before any bus user starts.
// Idempotent.
esp_err_t board_spi_bus_init(void);

// Returns false on timeout or when board_spi_bus_init() has not succeeded.
bool board_spi_bus_take(TickType_t timeout);
void board_spi_bus_give(void);

// Called by the display with the mutex held, after the panel command interface
// has been deleted and has released SCK and MOSI.
void board_spi_bus_handoff(void);

// Initializes the SPI2 host on the shared lines. Requires the mutex to be held.
// Returns ESP_ERR_INVALID_STATE until the panel handoff has happened, so SD
// access stays disabled when the display failed to start. Idempotent.
esp_err_t board_spi_bus_attach(void);

#ifdef __cplusplus
}
#endif
