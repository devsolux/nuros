# Host-side unit tests for platform-independent NurOS logic.
#
#   cmake -S test -B build/host-tests
#   cmake --build build/host-tests
#   ctest --test-dir build/host-tests --output-on-failure

cmake_minimum_required(VERSION 3.22)
project(nuros_host_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NUROS_SANITIZE "Build host tests with AddressSanitizer and UBSan" ON)

set(NUROS_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

add_executable(nuros_host_tests
    host/main.cpp
    host/test_prayer.cpp
    host/test_schedule.cpp
    host/test_strings.cpp
    host/test_sd_policy.cpp
    host/test_adhan_catalog.cpp
    host/test_place.cpp
    host/test_resample.cpp
    ${NUROS_SRC}/prayer/prayer_settings.cpp
    ${NUROS_SRC}/prayer/prayer_calculator.cpp
    ${NUROS_SRC}/prayer/prayer_time.cpp
    ${NUROS_SRC}/app/clock.cpp
    ${NUROS_SRC}/app/place.cpp
    ${NUROS_SRC}/app/schedule.cpp
    ${NUROS_SRC}/storage/sd_policy.cpp
    ${NUROS_SRC}/audio/adhan_catalog.cpp
    ${NUROS_SRC}/ui/strings.cpp)

target_include_directories(nuros_host_tests PRIVATE ${NUROS_SRC} ${NUROS_SRC}/prayer)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(nuros_host_tests PRIVATE -Wall -Wextra -Wpedantic)
    if(NUROS_SANITIZE)
        target_compile_options(nuros_host_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(nuros_host_tests PRIVATE -fsanitize=address,undefined)
    endif()
endif()

enable_testing()
add_test(NAME host_unit_tests COMMAND nuros_host_tests)
