#pragma once
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
// Initializes backlight PWM, the RGB panel, LVGL and touch. Must be called from
// the task that will own LVGL. Touch failure is logged and is not fatal.
esp_err_t board_display_start(void);
// Sets backlight duty in percent (clamped to 0-100).
void board_brightness(unsigned percent);
#ifdef __cplusplus
}
#endif
