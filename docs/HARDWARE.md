# Guition ESP32-S3-4848S040

The design reference is the 4-inch 480 × 480 capacitive-touch Guition/Jingcai board. The Espressif Jingcai board definition and vendor drawings describe the common display assembly. Module population, installed memory, speaker, relay daughterboard and electrical polarity still require independent identification on the actual unit. [Espressif board definition](https://github.com/esp-arduino-libs/ESP32_Display_Panel/blob/master/src/board/supported/jingcai/BOARD_JINGCAI_ESP32_4848S040C_I_Y_3.h) · [Manufacturer data pack](http://pan.jczn1688.com/directlink/1/ESP32%20module/4.0inch_ESP32-4848S040.zip) ([mirror](https://github.com/devsolux/nuros/releases/tag/esp32-module-2026-06-19)) · [Vendor drawing mirrors](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/tree/main/docs/vendor)

| Function | GPIO or configuration | Owner |
| --- | --- | --- |
| ST7701S command CS, clock, data | 39, 48, 47 | LCD initialization |
| HSYNC, VSYNC, DE, PCLK | 16, 17, 18, 21 | RGB peripheral |
| RGB D0 through D15 | 4, 5, 6, 7, 15, 8, 20, 3, 46, 9, 10, 11, 12, 13, 14, 0 | RGB peripheral |
| Backlight enable | 38, active high, 1 kHz PWM | Display |
| GT911 SDA, SCL | 19, 45, 400 kHz, address 0x5D or 0x14 | I²C master |
| microSD CS, clock, MOSI, MISO | 42, 48, 47, 41 | SDSPI after panel commands finish |
| Audio BCLK, WS, data | 1, 2, 40 | AUDIO profile only |
| Relay header H1, relays 1/2/3 | Shared 40, 2, 1 according to stuffing | Unconfigured |
| Console | UART0 TX 43, RX 44 via USB-C CH340C | UART monitor |

The reference display has a 16-line RGB565 bus and uses the panel's RGB666 command setting. Timing follows the manufacturer's verified demo for the HSD040BPN1 panel: 16 MHz pixel clock, horizontal pulse/back/front porch 8/50/10 clocks and vertical 8/20/10 lines (about 56 Hz). The lower clock than Espressif's 26 MHz board definition reduces PSRAM bandwidth while Wi-Fi is active. Two 4,800-pixel internal bounce buffers feed the RGB peripheral. The panel and touch use board reset circuitry. Touch is polled; because the GT911 reset and interrupt lines are not connected, its I²C address depends on the power-up state, so the driver tries 0x5D and then 0x14. SD CS is held inactive during LCD commands. The LCD control interface then releases the SD clock and MOSI while retaining inactive LCD CS. The card socket has no dedicated card-detect input, and no spare GPIO remains for one; the storage manager detects removal with status probes instead. [Storage](STORAGE.md#card-detection) RGB and touch occupy the native USB data pins. [Pin ownership](../src/board/pins.h) · [Vendor reference pinout](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/02-pinout.md)

## Profiles

| Environment | Selection prerequisite | Firmware behavior |
| --- | --- | --- |
| nuros-unknown | Default for an unidentified capability variant of this board family | Display, touch, SD and visual alerts. GPIO 1/2/40 remain untouched. |
| nuros-relay | Identified relay board | Same passive shared-pin policy. There are no relay controls or I²S allocations. |
| nuros-audio | R21–R23 fitted and R25–R27 removed (factory audio board or [converted relay board](#converting-a-relay-board-to-audio)), passive speaker on P7 | Enables one media worker. It configures I²S on GPIO 1, 2 and 40 when it starts and runs the clocks only while sound plays. |

On the reference schematic R21–R23 route signals to the NS4168 amplifier. R25–R27 provide alternate routing to the relay connector. The daughterboard driver polarity is absent from the controller schematic. Assembly variants and software examples disagree on polarity. Both passive profiles leave the pins untouched. External biasing and reset-time behavior require bench qualification. Firmware cannot guarantee relay state before or during initialization. Keep mains loads disconnected. Select AUDIO only with independent evidence of amplifier routing and of speaker impedance, power and pinout for that unit.

## Converting a relay board to audio

Relay and audio boards share the same controller board. GPIO 40, 2 and 1 reach either the relay header H1 or the NS4168 amplifier (U4) through 0 Ω links, and the variant is only a matter of which links are fitted. The amplifier, its supply and the `Speak` connector (P7) are already on a relay board, so moving three links makes it an audio board without an extra audio module. Only a passive speaker is needed. [Reference pinout](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/02-pinout.md) · [Hardware overview](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/01-hardware-overview.md)

| GPIO | Relay link (remove) | Relay on H1 | Audio link (fit) | NS4168 input |
| --- | --- | --- | --- | --- |
| 40 | R25 | Relay 1, pin 3 | R21 | DIN (serial data) |
| 2 | R26 | Relay 2, pin 5 | R22 | LRCLK (word select) |
| 1 | R27 | Relay 3, pin 7 | R23 | BCLK (bit clock) |

The nuros-audio profile already uses this assignment. [Pin ownership](../src/board/pins.h) The amplifier's CTRL input is pulled high through R24, so it is always enabled and plays the right channel. NurOS writes the same mono signal to both channels, so no further change is needed.

Never flash nuros-audio before the links are moved: the I²S clocks would then switch the relays.

### Before you start

- Disconnect mains. The relay daughterboard carries a 110–240 V supply. Open the case only with mains disconnected, and unplug the daughterboard from H1 if it is socketed.
- Disconnect USB, and unplug a Li-ion cell from P6 (`BAT`); its boost converter otherwise keeps the board powered.
- You need a fine soldering iron or hot air, flux, tweezers, magnification and a multimeter. Back up the factory firmware before the first NurOS upload. [Installation](INSTALLATION.md#back-up-the-identified-unit)

### Rework

1. Find R21–R23 (empty pads) and R25–R27 (fitted 0 Ω parts) by their silkscreen designators. Compare with sheet 2 of the vendor schematic.
2. Remove R25, R26 and R27. All three must go: a pin with both links fitted drives its relay and the amplifier together.
3. Fit 0 Ω parts on R21, R22 and R23. The three removed parts can be reused. A solder bridge across each footprint also works but is harder to inspect.
4. Remove flux residue and check under magnification for bridges to neighbouring pads.

### Check with power off

- Each of R21, R22 and R23 measures below 1 Ω.
- Each R25, R26 and R27 footprint is open.
- H1 pins 3, 5 and 7 show no continuity to either pad of R21, R22 or R23.
- Neither pad of R21, R22 or R23 shows continuity to ground (H1 pin 1 or 2) or to a pad of another link.

### Speaker and first start

1. Connect a passive speaker to P7 (JST 1.25 mm, 2 pins). Use a 4 Ω or 8 Ω speaker within the NS4168 datasheet ratings; 8 Ω draws less current. The output is bridge-tied: neither wire may touch ground, the case or another device's input. [NS4168 datasheet](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/tree/main/docs/datasheets)
2. Leave the relay outputs disconnected. If the daughterboard stays fitted for its supply, the ESP32 no longer drives its relay inputs, and their resting state is unknown.
3. Power the board from USB-C only and upload nuros-audio. The boot log must report the AUDIO profile.
4. Under **Settings → Notifications and sound**, set the volume to about 20 % and tap **Test sound**. Without Wi-Fi or a card copy, the chime plays. Then raise the volume gradually.
5. Record the change (links moved, speaker type) with the unit's identification notes. Sound is on by default, so the selected Adhan plays at the next prayer time.

Moving the links back (R21–R23 removed, R25–R27 fitted) restores a relay board; flash nuros-relay or nuros-unknown before moving them back.

The build assumes 16 MiB flash, QIO at 80 MHz and 8 MiB octal PSRAM at 80 MHz. The boot configuration expects external RAM. No battery-backed calendar RTC appears in the referenced profile. A powered ESP32 RTC timer can retain time across some resets. A cold start therefore needs manual time or SNTP; a warm reset keeps a previously valid clock. The manufacturer's demo sources in the data pack use the same RGB, backlight, touch, microSD (CS 42, MOSI 47, MISO 41, SCK 48) and I²S (BCLK 1, WS 2, DOUT 40) assignments. Memory sizes and the capability variant of a specific unit still need verification on that board. [Clock authority](ARCHITECTURE.md#clock-authority)

## No sound

The output stage gives the firmware no feedback: GPIO 1, 2 and 40 are outputs only, so NurOS cannot detect which links are fitted, whether the amplifier has power or whether a speaker is connected. The serial log (tag `media`) shows how far the sound got. Play a recording, for example with **Test sound**, then read the lines of that playback:

| Log | Meaning | Cause |
| --- | --- | --- |
| `MP3 stopped at byte …`, `Stream not opened`, `Connection failed` or `Request refused` | The recording failed before or while it was decoded. | Software or network. The line names the failed step. [Audio](AUDIO.md#decoding-and-output) |
| `I2S clock`, `I2S enable` or `I2S write` warning, or `I2S output unavailable` | The I²S driver could not run. | Software: driver state or internal memory. |
| `I2S… NOT routed`, followed by one line per pin | Another function drives an amplifier pin. | Software: GPIO conflict. Each line names the pin, the signal that drives it and the one expected. |
| `Output off after … ms, peak N of 32767` with N close to 0 | The output ran but carried silence. | Software: the source or the volume. |
| `I2S… routed`, a peak in the thousands, no warning | The firmware delivered audio to GPIO 1, 2 and 40. | Hardware: check the board as below. |

Tapping **Chime only** in the Adhan picker plays the chime, a 500 Hz tone at 16 kHz that bypasses the decoder. If it is audible but a recording is not, the hardware works and the fault is in software. If neither is audible while the log shows routed pins and a peak, check with power off:

- R21, R22 and R23 measure below 1 Ω, and the R25, R26 and R27 footprints are open. [Check with power off](#check-with-power-off)
- R24 is fitted. It pulls the amplifier's CTRL input high; without it the amplifier can stay shut down.
- The speaker plug sits fully in P7, and the speaker measures close to its rated impedance (4 Ω or 8 Ω) when unplugged.
- Neither speaker wire touches ground or the case. The bridge-tied output must float.
