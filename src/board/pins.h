#pragma once

// Central GPIO ownership for the Guition ESP32-S3-4848S040. Every pin used by
// the firmware is defined here. The capability profile is selected at build
// time; UNKNOWN is the default and leaves GPIO 1, 2 and 40 unconfigured.

#include "driver/gpio.h"
#include "sdkconfig.h"

#if defined(NUROS_BOARD_AUDIO) && defined(NUROS_BOARD_RELAY)
#error "Select exactly one Guition capability profile"
#endif

#if defined(NUROS_BOARD_AUDIO)
#define NUROS_PROFILE_NAME "AUDIO"
#elif defined(NUROS_BOARD_RELAY)
#define NUROS_PROFILE_NAME "RELAY"
#else
#define NUROS_PROFILE_NAME "UNKNOWN"
#endif

// ST7701S 3-wire command bus. SCK and MOSI are released after panel
// initialization and reused by the microSD SPI bus.
#define NUROS_LCD_CS GPIO_NUM_39
#define NUROS_SPI_SCK GPIO_NUM_48
#define NUROS_SPI_MOSI GPIO_NUM_47

// microSD (SDSPI)
#define NUROS_SD_CS GPIO_NUM_42
#define NUROS_SD_MISO GPIO_NUM_41

// Optional microSD card-detect switch and supply switch (menuconfig: NurOS
// microSD). The reference socket has neither. Every GPIO of this module is
// already owned in this file, by the flash and PSRAM (26-37) or by the console
// (43, 44); GPIO 22-25 do not exist on the ESP32-S3. A board revision that
// routes either signal to a GPIO must list it as spare here, for example
// ((n) == 43) after moving the console, and remove its previous owner.
#define NUROS_GPIO_SPARE(n) 0
#if defined(CONFIG_NUROS_SD_CD_GPIO) && CONFIG_NUROS_SD_CD_GPIO >= 0
#if !NUROS_GPIO_SPARE(CONFIG_NUROS_SD_CD_GPIO)
#error "NUROS_SD_CD_GPIO is not a spare line; release it in src/board/pins.h first"
#endif
#define NUROS_SD_CD ((gpio_num_t)CONFIG_NUROS_SD_CD_GPIO)
#ifdef CONFIG_NUROS_SD_CD_ACTIVE_LOW
#define NUROS_SD_CD_PRESENT_LEVEL 0  // Switch closes to ground; internal pull-up
#else
#define NUROS_SD_CD_PRESENT_LEVEL 1  // Switch closes to 3.3 V; internal pull-down
#endif
#endif
#if defined(CONFIG_NUROS_SD_POWER_GPIO) && CONFIG_NUROS_SD_POWER_GPIO >= 0
#if !NUROS_GPIO_SPARE(CONFIG_NUROS_SD_POWER_GPIO) || CONFIG_NUROS_SD_POWER_GPIO == CONFIG_NUROS_SD_CD_GPIO
#error "NUROS_SD_POWER_GPIO is not a spare line or equals the card-detect line"
#endif
#define NUROS_SD_POWER ((gpio_num_t)CONFIG_NUROS_SD_POWER_GPIO)
#ifdef CONFIG_NUROS_SD_POWER_ACTIVE_HIGH
#define NUROS_SD_POWER_ON_LEVEL 1
#else
#define NUROS_SD_POWER_ON_LEVEL 0
#endif
#endif

// Backlight PWM, active high
#define NUROS_BACKLIGHT GPIO_NUM_38

// 16-bit RGB565 parallel interface
#define NUROS_HSYNC GPIO_NUM_16
#define NUROS_VSYNC GPIO_NUM_17
#define NUROS_DE GPIO_NUM_18
#define NUROS_PCLK GPIO_NUM_21
#define NUROS_RGB_DATA {GPIO_NUM_4, GPIO_NUM_5, GPIO_NUM_6, GPIO_NUM_7, GPIO_NUM_15, GPIO_NUM_8, GPIO_NUM_20, GPIO_NUM_3, GPIO_NUM_46, GPIO_NUM_9, GPIO_NUM_10, GPIO_NUM_11, GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_0}

// GT911 capacitive touch (I2C, polled; reset and interrupt not connected)
#define NUROS_TOUCH_SDA GPIO_NUM_19
#define NUROS_TOUCH_SCL GPIO_NUM_45

// I2S output. Defined only for an identified AUDIO board. The 0 ohm links route
// these lines to the on-board NS4168 (R21-R23), to an amplifier module on the
// relay header H1 (R25-R27) or to both; the signal is the same for every
// fitting (docs/HARDWARE.md, "Audio fittings"). On RELAY and UNKNOWN boards
// these lines may drive relay hardware and stay untouched.
#ifdef NUROS_BOARD_AUDIO
#define NUROS_I2S_BCLK GPIO_NUM_1
#define NUROS_I2S_WS GPIO_NUM_2
#define NUROS_I2S_DATA GPIO_NUM_40
#endif
