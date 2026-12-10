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
| nuros-audio | One of the [audio fittings](#audio-fittings): R21–R23 fitted with a passive speaker on P7 (factory audio board or [converted relay board](#converting-a-relay-board-to-audio)), an [I²S amplifier module on H1](#amplifier-module-on-h1) in place of the relay daughterboard, or both | Enables one media worker. It configures I²S on GPIO 1, 2 and 40 when it starts and runs the clocks only while sound plays. |

On the reference schematic R21–R23 route signals to the NS4168 amplifier. R25–R27 provide alternate routing to the relay connector. The daughterboard driver polarity is absent from the controller schematic. Assembly variants and software examples disagree on polarity. Both passive profiles leave the pins untouched. External biasing and reset-time behavior require bench qualification. Firmware cannot guarantee relay state before or during initialization. Keep mains loads disconnected. Select AUDIO only with independent evidence of amplifier routing and of speaker impedance, power and pinout for that unit.

## Converting a relay board to audio

Relay and audio boards share the same controller board. GPIO 40, 2 and 1 reach either the relay header H1 or the NS4168 amplifier (U4) through 0 Ω links, and the variant is only a matter of which links are fitted. The amplifier, its supply and the `Speak` connector (P7) are already on a relay board, so moving three links makes it an audio board without an extra audio module. Only a passive speaker is needed. Until R21–R23 are fitted, a speaker on P7 stays silent: in the factory relay fitting the amplifier's inputs are not connected to the ESP32, and no firmware or profile setting can change that. [Reference pinout](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/02-pinout.md) · [Hardware overview](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/01-hardware-overview.md)

| GPIO | Relay link | Relay on H1 | Audio link | NS4168 input |
| --- | --- | --- | --- | --- |
| 40 | R25 | Relay 1, pin 3 | R21 | DIN (serial data) |
| 2 | R26 | Relay 2, pin 5 | R22 | LRCLK (word select) |
| 1 | R27 | Relay 3, pin 7 | R23 | BCLK (bit clock) |

The nuros-audio profile already uses this assignment. [Pin ownership](../src/board/pins.h) The amplifier's CTRL input is pulled high through R24, so it is always enabled and plays the right channel. NurOS writes the same mono signal to both channels, so no further change is needed.

Never run nuros-audio while the relay daughterboard sits on H1 and R25–R27 are fitted: the I²S clocks would then switch the relays.

### Audio fittings

One nuros-audio build serves every fitting below. It sends the same signal on GPIO 40, 2 and 1 whichever amplifier receives it, so no setting chooses between them.

| Fitting | R21–R23 | R25–R27 | Speaker on P7 | [Module on H1](#amplifier-module-on-h1) | Relay daughterboard on H1 |
| --- | --- | --- | --- | --- | --- |
| Relay (factory) | Empty | Fitted | Silent | Plays | Only with nuros-relay or nuros-unknown |
| Audio (links moved) | Fitted | Removed | Plays | Silent | Relays no longer driven |
| Bridged (P7 and H1) | Fitted | Fitted | Plays | Plays | Never |

The bridged fitting adds R21–R23 and keeps R25–R27, so each pin drives the NS4168 and H1 together and nothing has to be removed. A speaker on P7 and a module on H1 then play the same sound at the same time, and either can be used alone. It is safe only while the relay daughterboard stays off H1 for good. This fitting follows the schematic and has not yet been tested on a unit.

### Before you start

- Disconnect mains. The relay daughterboard carries a 110–240 V supply. Open the case only with mains disconnected, and unplug the daughterboard from H1 if it is socketed.
- Disconnect USB, and unplug a Li-ion cell from P6 (`BAT`); its boost converter otherwise keeps the board powered.
- You need a fine soldering iron or hot air, flux, tweezers, magnification and a multimeter. Back up the factory firmware before the first NurOS upload. [Installation](INSTALLATION.md#back-up-the-identified-unit)

### Rework

1. Find R21–R23 (empty pads) and R25–R27 (fitted 0 Ω parts) by their silkscreen designators. On the V1.0 board in the [reference photo](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/images/esp32-4848S040C-back.jpg) they form two columns to the right of the amplifier U4 (marked NS4168, beside P7): R21, R23 and R22 on the left, empty, next to R25, R27 and R26 on the right, marked `0`. For the audio fitting each link moves one footprint to the left within its row: R25 to R21, R27 to R23 and R26 to R22. For the bridged fitting the right column stays and the left column is filled. Other board revisions may differ, so compare with sheet 2 of the vendor schematic.
2. Audio fitting: remove R25, R26 and R27. All three must go: a pin with both links fitted drives H1 and the amplifier together. Bridged fitting: leave them in place.
3. Fit 0 Ω parts on R21, R22 and R23: the three removed parts for the audio fitting, new parts of the same size for the bridged fitting. A solder bridge across each footprint also works but is harder to inspect.
4. Remove flux residue and check under magnification for bridges to neighbouring pads.

### Check with power off

- Each of R21, R22 and R23 measures below 1 Ω, and none of their pads shows continuity to ground (H1 pin 1 or 2).
- Audio fitting: each R25, R26 and R27 footprint is open, and H1 pins 3, 5 and 7 show no continuity to either pad of R21, R22 or R23. No pad of R21, R22 or R23 shows continuity to a pad of another of the three.
- Bridged fitting: R25, R26 and R27 still measure below 1 Ω. H1 pin 3 reaches R21, pin 5 reaches R22 and pin 7 reaches R23 below 1 Ω, and pins 3, 5 and 7 show no continuity to each other or to pin 1 or 2.

### Speaker and first start

1. Connect a passive speaker to P7 (JST 1.25 mm, 2 pins). P7 is marked `speak` and sits directly below the microSD slot. P6 (`BAT`, beside H1) takes the same plug: never connect a speaker there. A 2.0 mm plug (JST PH) does not fit P7; do not force it, but fit a 1.25 mm plug or use an adapter lead. Use a 4 Ω or 8 Ω speaker within the NS4168 datasheet ratings (2.5 W into 4 Ω at 5 V, less into 8 Ω); 8 Ω draws less current, and a speaker rated 2 W at 8 Ω is within these limits. The output is bridge-tied: neither wire may touch ground, the case or another device's input. [NS4168 datasheet](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/tree/main/docs/datasheets)
2. Audio fitting: leave the relay outputs disconnected. If the daughterboard stays fitted for its supply, the ESP32 no longer drives its relay inputs, and their resting state is unknown. Bridged fitting: H1 holds nothing or an [amplifier module](#amplifier-module-on-h1), never the relay daughterboard.
3. Power the board from USB-C only and upload nuros-audio. The boot log must report the AUDIO profile.
4. Under **Settings → Notifications and sound**, set the volume to about 20 % and tap **Test sound**. Without Wi-Fi or a card copy, the chime plays. Then raise the volume gradually.
5. Record the fitting and the speaker type with the unit's identification notes. Sound is on by default, so the selected Adhan plays at the next prayer time.

Removing R21–R23 and fitting R25–R27 restores a relay board from either fitting; flash nuros-relay or nuros-unknown first.

The build assumes 16 MiB flash, QIO at 80 MHz and 8 MiB octal PSRAM at 80 MHz. The boot configuration expects external RAM. No battery-backed calendar RTC appears in the referenced profile. A powered ESP32 RTC timer can retain time across some resets. A cold start therefore needs manual time or SNTP; a warm reset keeps a previously valid clock. The manufacturer's demo sources in the data pack use the same RGB, backlight, touch, microSD (CS 42, MOSI 47, MISO 41, SCK 48) and I²S (BCLK 1, WS 2, DOUT 40) assignments. Memory sizes and the capability variant of a specific unit still need verification on that board. [Clock authority](ARCHITECTURE.md#clock-authority)

## Amplifier module on H1

A relay board can play sound without soldering once its daughterboard is removed. In the factory relay fitting (R25–R27 fitted, R21–R23 open), GPIO 40, 2 and 1 reach H1 pins 3, 5 and 7, so an I²S amplifier module wired to H1 receives the signals the on-board NS4168 would get. The NS4168 stays unconnected, and P7 stays silent. In the [bridged fitting](#audio-fittings) the module and a speaker on P7 play together; in the audio fitting (R25–R27 removed) H1 carries no signal and a module stays silent. nuros-audio needs no change: it sends standard (Philips) I²S at 48 kHz in 32-bit slots with the same mono signal in both, which a MAX98357A accepts (8–96 kHz). [MAX98357A datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX98357A-MAX98357B.pdf) · [Adafruit MAX98357A guide](https://learn.adafruit.com/adafruit-max98357-i2s-class-d-mono-amp/pinouts) · [H1 pinout](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab/blob/main/docs/01-hardware-overview.md)

This setup follows the schematic and the datasheets. It has not yet been verified on a unit.

| Module pin | H1 pin | Signal |
| --- | --- | --- |
| VIN | 8 (`5V`) | 5 V supply |
| GND | 1 or 2 | Ground |
| DIN | 3 | GPIO 40, serial data |
| LRC | 5 | GPIO 2, word select |
| BCLK | 7 | GPIO 1, bit clock |
| SD, GAIN | Open | Amplifier on, 9 dB gain |

H1 pins 4 and 6 carry the serial console (U0RXD, U0TXD); leave them free. Keep the wires as short as practical, especially in the bridged fitting, where the clock line also feeds the NS4168.

### Before connecting

- Remove the relay daughterboard. It carries a 110–240 V supply, so disconnect mains first. The module takes its place on H1; never fit both.
- Disconnect USB and any cell on P6, then check with a multimeter: H1 pins 3, 5 and 7 each measure below 1 Ω to one pad of R25, R26 and R27, and pin 8 shows no short to pin 1 or 2.
- Common breakouts, including Adafruit's, pull SD up through a resistor, so the amplifier plays both channels mixed while SD is open. A module without that pull-up stays shut down: tie its SD pin to VIN, which selects the left channel. Both channels carry the same signal.

### Speaker and first start

1. Connect a passive 4 Ω or 8 Ω speaker to the module's output terminals; 8 Ω draws less from the 5 V supply. The output is bridge-tied: neither wire may touch ground or the case. A speaker with a JST 1.25 mm plug made for P7 needs an adapter lead or bare wire ends to fit a module's terminal.
2. Power the board from USB-C only. If it restarts when sound starts, the 5 V supply sags: lower the volume or use a stronger USB power supply. In the bridged fitting both amplifiers draw from this supply, so the limit comes sooner.
3. Under **Settings → Notifications and sound**, set the volume to about 20 % and tap **Test sound**, then raise the volume gradually. The volume applies to both amplifiers; the module's GAIN pin sets its loudness relative to P7.

Before refitting the relay daughterboard, flash nuros-relay or nuros-unknown and remove the module. In the bridged fitting, also remove R21–R23 first.

## No sound

A speaker on P7 of a board still in the factory relay fitting (R25–R27 fitted, R21–R23 empty) is always silent, whatever the log shows: fit R21–R23 first, in the [audio or bridged fitting](#audio-fittings).

The output stage gives the firmware no feedback: GPIO 1, 2 and 40 are outputs only, so NurOS cannot detect which links are fitted, whether the amplifier has power or whether a speaker is connected. The serial log (tag `media`) shows how far the sound got. Play a recording, for example with **Test sound**, then read the lines of that playback:

| Log | Meaning | Cause |
| --- | --- | --- |
| `MP3 stopped at byte …`, `Stream not opened`, `Connection failed` or `Request refused` | The recording failed before or while it was decoded. | Software or network. The line names the failed step. [Audio](AUDIO.md#decoding-and-output) |
| `I2S clock`, `I2S enable` or `I2S write` warning, or `I2S output unavailable` | The I²S driver could not run. | Software: driver state or internal memory. |
| `I2S… NOT routed`, followed by one line per pin | Another function drives an amplifier pin. | Software: GPIO conflict. Each line names the pin, the signal that drives it and the one expected. |
| `Output off after … ms, peak N of 32767` with N close to 0 | The output ran but carried silence. | Software: the source or the volume. |
| `I2S… routed`, a peak in the thousands, no warning | The firmware delivered audio to GPIO 1, 2 and 40. | Hardware: check the board as below. |

Tapping **Chime only** in the Adhan picker plays the chime, a 500 Hz tone at 16 kHz that bypasses the decoder. If it is audible but a recording is not, the hardware works and the fault is in software. If neither is audible while the log shows routed pins and a peak, check with power off:

- R21, R22 and R23 measure below 1 Ω, and the other checks for your fitting pass. [Check with power off](#check-with-power-off)
- R24 is fitted. It pulls the amplifier's CTRL input high; without it the amplifier can stay shut down.
- The speaker plug sits fully in P7, and the speaker measures close to its rated impedance (4 Ω or 8 Ω) when unplugged.
- Neither speaker wire touches ground or the case. The bridge-tied output must float.

With an [amplifier module on H1](#amplifier-module-on-h1), the on-board checks above do not apply. Instead, H1 pins 3, 5 and 7 must reach R25, R26 and R27, VIN must read about 5 V with power on, SD must not be pulled to ground, and the speaker must sit on the module's output.
