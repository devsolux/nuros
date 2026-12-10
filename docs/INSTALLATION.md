# Installation and recovery

The upload, first boot and AUDIO chime below were validated on one reference unit (a relay board converted to audio, macOS workstation, PlatformIO CLI); recovery, recorded Adhan playback and the other steps are not yet validated on hardware. Flash only an identified board, preferably after backing up its original firmware. Keep the device isolated from mains loads and identify its memory and capability variant before uploading. [Hardware](HARDWARE.md)

## Workstation

1. Install Git, VS Code and the PlatformIO IDE extension. Open the nuros folder containing platformio.ini. The first dependency resolution needs network access. The PlatformIO terminal provides the pio command. [VS Code](https://code.visualstudio.com/download) · [PlatformIO IDE for VS Code](https://docs.platformio.org/en/latest/integration/ide/vscode.html) · [Git](https://git-scm.com/downloads)
2. Use a USB data cable. The reference board uses a CH340C USB-to-UART bridge. If it does not enumerate, check the cable, OS serial permissions and the driver for the identified bridge. [WCH driver downloads](https://www.wch-ic.com/downloads/category/30.html)
3. In the PlatformIO terminal run `pio device list`. Compare the port list before and after connecting the board. The CH340C reports USB ID 1A86:7523. Examples include COM5, /dev/ttyUSB0, /dev/cu.usbserial-* (macOS built-in driver) or /dev/cu.wchusbserial* (WCH driver). Close other serial monitors before upload. Outside VS Code, PlatformIO installs the CLI as `~/.platformio/penv/bin/pio` on macOS and Linux.
4. Choose **Project Tasks → nuros-unknown** by default. Choose **nuros-relay** or **nuros-audio** only after documenting the variant. A board product name alone cannot identify its amplifier or relay routing. A relay board becomes an audio board by fitting three 0 Ω links for the speaker connector P7 (moved from R25–R27 or added beside them), by replacing its daughterboard with an I²S amplifier module on H1 without soldering, or both; do this before uploading nuros-audio. [Audio fittings](HARDWARE.md#audio-fittings) · [Converting a relay board](HARDWARE.md#converting-a-relay-board-to-audio) · [Amplifier module on H1](HARDWARE.md#amplifier-module-on-h1)

## Back up the identified unit

Back up the board before the first firmware write and confirm that it can be recovered. Skipping the backup is the owner's decision; the factory firmware then cannot be restored from the workstation. Record its PCB markings, bridge, chip, flash size, security state and original boot behavior. Use the PlatformIO-packaged esptool 5 CLI or an equivalent matching installation. Replace PORT with the actual USB bridge port. The following example reads full flash to a new private file on the workstation.

```sh
esptool --chip esp32s3 --port PORT read-flash 0 ALL original-board.bin
```

Record the file size and SHA-256, store a protected second copy, and establish that the specific unit permits recovery. A backup may contain credentials. Secure boot, encryption or restricted ROM download can prevent usable backups or restoration. Stop in that case. For recovery on the **same identified, recoverable, unencrypted unit**, with separate authorization to overwrite its contents, restore the original full image at offset zero. For protected units use their manufacturer's recovery process. [Espressif read/write commands](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html)

```sh
esptool --chip esp32s3 --port PORT write-flash 0x0 original-board.bin
```

## Build, upload and monitor

In VS Code, select **Project Tasks → the chosen environment → General → Build**. Inspect the resolved SDK, targeted ESP32-S3, memory settings and partition table. After the backup and hardware checks, select **Upload** and then **Monitor** for that environment. Equivalent CLI commands for the default profile follow. Substitute nuros-relay or nuros-audio consistently when applicable.

```sh
pio run -e nuros-unknown
pio run -e nuros-unknown -t upload --upload-port PORT
pio device monitor --port PORT --baud 115200
```

PlatformIO writes firmware.bin, partitions.bin and bootloader.bin under .pio/build/ENVIRONMENT/. The upload task writes them at 0x0 (bootloader), 0x8000 (partition table) and 0x10000 (application), verifies each hash and resets the board through the CH340C auto-reset lines. A standalone firmware.bin is an application image. The partition plan assumes 16 MiB flash and includes a 64 KiB core-dump partition. [Partition layout](ARCHITECTURE.md#partition-layout)

The first upload replaces the factory firmware but leaves the rest of the flash, including the previous firmware's settings area, in place. On the reference unit this caused no settings error. If **Settings** reports a storage error after the first start, use **Factory reset**. Alternatively erase the whole chip once before uploading, which also removes any remaining factory data:

```sh
pio run -e nuros-unknown -t erase --upload-port PORT
```

A healthy first start logs, in this order: the 2nd stage bootloader with QIO at 80 MHz and 16 MB flash, the four partitions (nvs, phy_init, factory, coredump), `Found 8MB PSRAM device` and `SPI SRAM memory test OK`, `NurOS 1.0.0, profile UNKNOWN` (or the selected profile), the ST7701 panel and the GT911 touch ID, then the controller's reset reason and heap and stack diagnostics. Without a microSD card, `storage: Card initialization: ESP_ERR_TIMEOUT` is expected and may be followed by a GPIO driver warning about GPIO 42, the card's chip select.

If auto-reset fails on a documented CH340C revision, close the monitor and use the board's marked BOOT/RESET sequence for ROM download mode. Identify the buttons from the revision's documentation first. If flash size or PSRAM initialization disagrees with the build, stop and review the board profile. A blank panel or absent touch requires checking the board revision and panel/touch initialization log. Avoid exploratory shared-pin changes.

## First use

1. First-run setup starts automatically. Choose the language.
2. **Connect to Wi-Fi** lists the 2.4 GHz networks nearby with their signal strength and whether they are secured. Tap a network and enter its password on the touchscreen keyboard (the eye shows the characters), or choose **Other network…** to enter the name of a hidden network. After a successful connection, setup continues by itself: the clock is synchronized, and the device asks a location service once for its approximate position, city and time zone. **Almost done** then shows the place, time zone, date and time, and calculation method that setup will use, with the method customary in the detected country. Tap any row to change it, then **Done**. [Location detection](SECURITY.md#location-detection)

   Without Wi-Fi, choose **Skip**. Search the time zone by city or country code (UTC is the fallback), then on **Almost done** open **Location** to enter decimal latitude and longitude (with signs) and **Date and time** to turn the wheels to the current local date and time. Ambiguous or nonexistent local minutes are rejected. Prayer times work offline in either case. Setup cannot finish until the position is known and the clock is set.

   In the default build, the Wi-Fi password lasts until the next restart. After a power loss, choose the network again under **Settings → Wi-Fi and time sync**, or set the clock by hand. A build with NVS encryption keeps the network and reconnects by itself. [Credentials](SECURITY.md#credentials)
3. Later, the gear on the home screen opens **Settings**: each page has **Save** in its header, and the back arrow discards changes. **Minute adjustments**, **Notifications and sound** and **Display** (theme, 12-hour clock, brightness, dimming) are separate pages.
4. For audio hardware, prepare an existing FAT card on a workstation. Choose an Adhan on the device, which downloads it to the card, or copy your own permitted recording to the card. Back up files before any workstation formatting. The firmware accepts readable local files on a full or read-only card. It offers to format only a card it cannot read, such as an exFAT card, and erases it only after you confirm on the device. A replaced card is detected within a few seconds, and the settings menu shows its status under **Device**. [Audio preparation](AUDIO.md)
5. **Settings → Device → Factory reset** opens a confirmation screen. Confirming removes NurOS preferences and alert history and restarts setup. If the settings partition itself could not be initialized, the reset erases and reinitializes the whole NVS partition (this also clears PHY calibration, which is recreated). Files on SD remain untouched.

A missing schedule with a valid clock can indicate polar conditions, incompatible offsets or an unsuitable timezone for the coordinates. Check feedback in Settings. **Settings → Wi-Fi and time sync** shows the connection and whether the internet is reachable. A wrong password, a network out of range or a missing address is reported there; tap the network to try again. After a lost connection the device keeps reconnecting, at most every 5 minutes. For a clock gap or fold, enter an unambiguous minute or synchronize through Wi-Fi. For other failures record the firmware version, profile and non-sensitive UART log lines, and, if the device restarted after a panic, decode the stored core dump with Espressif's esp-coredump tool, for example `esp-coredump --chip esp32s3 --port PORT info_corefile .pio/build/ENVIRONMENT/firmware.elf`. [Core dump guide](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-guides/core_dump.html)
