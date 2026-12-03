# Guition ESP32-S3-4848S040

The design reference is the 4-inch 480 × 480 capacitive-touch Guition/Jingcai board. The Espressif Jingcai board definition and vendor drawings describe the common display assembly. Module population, installed memory, speaker, relay daughterboard and electrical polarity still require independent identification on the actual unit. [Espressif board definition](https://github.com/esp-arduino-libs/ESP32_Display_Panel/blob/master/src/board/supported/jingcai/BOARD_JINGCAI_ESP32_4848S040C_I_Y_3.h) · [Manufacturer data pack](http://pan.jczn1688.com/directlink/1/ESP32%20module/4.0inch_ESP32-4848S040.zip) · [Vendor drawing mirrors](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/tree/main/docs/vendor)

| Function | GPIO or configuration | Owner |
| --- | --- | --- |
| ST7701S command CS, clock, data | 39, 48, 47 | LCD initialization |
| HSYNC, VSYNC, DE, PCLK | 16, 17, 18, 21 | RGB peripheral |
| RGB D0 through D15 | 4, 5, 6, 7, 15, 8, 20, 3, 46, 9, 10, 11, 12, 13, 14, 0 | RGB peripheral |
| Backlight enable | 38, active high, 1 kHz PWM | Display |
| GT911 SDA, SCL | 19, 45, 400 kHz, address 0x5D | I²C master |
| microSD CS, clock, MOSI, MISO | 42, 48, 47, 41 | SDSPI after panel commands finish |
| Audio BCLK, WS, data | 1, 2, 40 | AUDIO profile only |
| Relay connector | Shared 40, 2, 1 according to stuffing | Unconfigured |
| Console | UART0 TX 43, RX 44 via USB-C CH340C | UART monitor |

The reference display has a 16-line RGB565 bus and uses the panel's RGB666 command setting. Timing follows Espressif's board definition at 26 MHz, with horizontal pulse/back/front of 10/10/20 clocks and vertical 10/10/10 lines. The panel and touch use board reset circuitry. Touch is polled. SD CS is held inactive during LCD commands. The LCD control interface then releases the SD clock and MOSI while retaining inactive LCD CS. The card socket has no dedicated card-detect input. RGB and touch occupy the native USB data pins. [Pin ownership](../src/board/pins.h) · [Vendor reference pinout](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/02-pinout.md)

## Profiles

| Environment | Selection prerequisite | Firmware behavior |
| --- | --- | --- |
| nuros-unknown | Default for an unidentified capability variant of this board family | Display, touch, SD and visual alerts. GPIO 1/2/40 remain untouched. |
| nuros-relay | Identified relay board | Same passive shared-pin policy. There are no relay controls or I²S allocations. |
| nuros-audio | Confirmed amplifier routing, identified output connector and compatible speaker | Enables one media worker. I²S opens on demand. |

On the reference schematic R21–R23 route signals to the NS4168 amplifier. R25–R27 provide alternate routing to the relay connector. The daughterboard driver polarity is absent from the controller schematic. Assembly variants and software examples disagree on polarity. Both passive profiles leave the pins untouched. External biasing and reset-time behavior require bench qualification. Firmware cannot guarantee relay state before or during initialization. Keep mains loads disconnected. Select AUDIO only with independent evidence of amplifier routing and of speaker impedance, power and pinout for that unit.

The build assumes 16 MiB flash, QIO at 80 MHz and 8 MiB octal PSRAM at 80 MHz. The boot configuration expects external RAM. No battery-backed calendar RTC appears in the referenced profile. A powered ESP32 RTC timer can retain time across some resets. A cold start therefore needs manual time or SNTP; a warm reset keeps a previously valid clock. All pin assignments, memory sizes and capability variants above still need verification on the actual board revision. [Clock authority](ARCHITECTURE.md#clock-authority)
