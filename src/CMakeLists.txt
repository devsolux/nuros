idf_component_register(
    SRCS main.cpp
         board/display.c board/spi_bus.c
         prayer/prayer_settings.cpp prayer/prayer_calculator.cpp prayer/prayer_time.cpp
         app/clock.cpp app/place.cpp app/schedule.cpp app/controller.cpp
         storage/preferences.cpp storage/sd_policy.cpp storage/sd_card.cpp
         network/station.cpp network/locate.cpp
         audio/adhan_catalog.cpp audio/media.cpp
         ui/screens.cpp ui/home.cpp ui/settings.cpp ui/theme.cpp ui/strings.cpp
         ui/nuros_font_20.c ui/nuros_font_28.c ui/nuros_clock_96.c
    INCLUDE_DIRS "." "prayer" "storage"
    REQUIRES esp_app_format esp_system esp_driver_gpio esp_driver_i2c esp_driver_ledc
             esp_driver_i2s esp_driver_spi esp_driver_sdspi esp_lcd esp_timer
             esp_event esp_netif esp_wifi esp_http_client fatfs sdmmc nvs_flash
             mbedtls esp-tls lwip)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
