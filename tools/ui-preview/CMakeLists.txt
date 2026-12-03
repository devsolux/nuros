# Host-side preview renderer for the NurOS UI (no hardware required).
#
#   pio run -e nuros-unknown            # once, downloads LVGL into managed_components
#   cmake -S tools/ui-preview -B build/ui-preview
#   cmake --build build/ui-preview
#   ./build/ui-preview/nuros_ui_preview build/ui-preview
#   ./build/ui-preview/nuros_ui_preview_audio build/ui-preview

cmake_minimum_required(VERSION 3.22)
project(nuros_ui_preview LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 99)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(LVGL ${ROOT}/managed_components/lvgl__lvgl)
if(NOT EXISTS ${LVGL}/lvgl.h)
    message(FATAL_ERROR "LVGL not found in managed_components. Run a firmware build once to fetch it.")
endif()

find_package(ZLIB REQUIRED)

file(GLOB_RECURSE LVGL_SOURCES ${LVGL}/src/*.c)
add_library(lvgl_host STATIC ${LVGL_SOURCES})
target_include_directories(lvgl_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/conf ${LVGL})
target_compile_definitions(lvgl_host PUBLIC LV_CONF_INCLUDE_SIMPLE LV_KCONFIG_IGNORE)

set(SRC ${ROOT}/src)
set(PREVIEW_SOURCES
    main.cpp
    ${SRC}/ui/screens.cpp ${SRC}/ui/home.cpp ${SRC}/ui/settings.cpp ${SRC}/ui/theme.cpp ${SRC}/ui/strings.cpp
    ${SRC}/ui/nuros_font_20.c ${SRC}/ui/nuros_font_28.c ${SRC}/ui/nuros_clock_96.c
    ${SRC}/app/clock.cpp ${SRC}/app/place.cpp ${SRC}/app/schedule.cpp ${SRC}/storage/sd_policy.cpp ${SRC}/audio/adhan_catalog.cpp
    ${SRC}/prayer/prayer_settings.cpp ${SRC}/prayer/prayer_calculator.cpp ${SRC}/prayer/prayer_time.cpp)

# Default (UNKNOWN) profile: every page. The AUDIO build adds the sound and
# Adhan controls to the notifications page and renders only that page.
foreach(target nuros_ui_preview nuros_ui_preview_audio)
    add_executable(${target} ${PREVIEW_SOURCES})
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/stubs ${SRC} ${SRC}/prayer ${SRC}/storage)
    target_link_libraries(${target} PRIVATE lvgl_host ZLIB::ZLIB)
endforeach()
target_compile_definitions(nuros_ui_preview_audio PRIVATE NUROS_BOARD_AUDIO)
