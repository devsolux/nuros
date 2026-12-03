#pragma once

// Central GPIO ownership for the Guition ESP32-S3-4848S040. Every pin used by
// the firmware is defined here. The capability profile is selected at build
// time; UNKNOWN is the default and leaves GPIO 1, 2 and 40 unconfigured.

#include "driver/gpio.h"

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

// microSD (SDSPI, no card-detect line)
#define NUROS_SD_CS GPIO_NUM_42
#define NUROS_SD_MISO GPIO_NUM_41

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

// NS4168 amplifier input. Defined only for an identified AUDIO board; on RELAY
// and UNKNOWN boards these lines may drive relay hardware and stay untouched.
#ifdef NUROS_BOARD_AUDIO
#define NUROS_I2S_BCLK GPIO_NUM_1
#define NUROS_I2S_WS GPIO_NUM_2
#define NUROS_I2S_DATA GPIO_NUM_40
#endif
