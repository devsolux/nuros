# Notices

NurOS project code is distributed under the MIT license. The astronomical calculator, calculation method data and calendar arithmetic derive from InkSalah, copyright (c) 2026 limengdu, also under the MIT license. Both copyright notices apply to their respective portions. [License](LICENSE) · [InkSalah](https://github.com/limengdu/reTerminal_Sticky_InkSalah)

The ST7701 initialization table is adapted from Espressif's Jingcai board definition, copyright 2023–2025 Espressif Systems (Shanghai) CO LTD, under the Apache License 2.0. NurOS expresses the command list as component-native C data and adds the display-on command. [Source](https://github.com/esp-arduino-libs/ESP32_Display_Panel/blob/master/src/board/supported/jingcai/BOARD_JINGCAI_ESP32_4848S040C_I_Y_3.h) · [Apache License 2.0](LICENSES/Apache-2.0.txt)

Roboto, Noto Sans Arabic and Noto Sans SC glyphs retain the SIL Open Font License 1.1 and their original copyright notices. NurOS embeds a combined raster subset. LVGL's built-in Montserrat fonts are distributed with LVGL under the SIL Open Font License 1.1. [Font sources and licenses](assets/fonts/README.md)

ESP-IDF, its FreeRTOS port, LVGL and the managed Espressif components retain their own licenses; the dependency lock identifies the exact packages and hashes. Espressif's `esp_audio_codec`, copyright 2025 Espressif Systems (Shanghai) CO., LTD, decodes MP3 on the AUDIO profile. It ships as prebuilt libraries under the Espressif Modified MIT License, which permits use only with Espressif products. [Dependency lock](dependencies.lock) · [esp_audio_codec](https://components.espressif.com/components/espressif/esp_audio_codec/versions/2.6.2) · [Espressif Modified MIT License](LICENSES/Espressif-Modified-MIT.txt)

The notification chime is synthesized in code. The firmware contains no Adhan recording. It embeds a catalog of titles, sizes and SHA-256 digests of recordings published as release assets of this repository, and it downloads or streams only the recording a user selects. Rights in those recordings remain with their creators; the catalog does not record licenses. [Audio sources](docs/AUDIO.md) · [Collection](docs/adhan/README.md)
