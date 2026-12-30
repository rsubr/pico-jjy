cmake_minimum_required(VERSION 3.13...3.31)

set(PICO_BOARD pico2_w CACHE STRING "Board type")

# Fallback for processes started before PICO_SDK_PATH was added to the environment
if (NOT DEFINED PICO_SDK_PATH AND NOT DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH "$ENV{HOME}/pico/pico-sdk")
endif ()

# Must come before project()
include(pico_sdk_import.cmake)

project(pico_jjy C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

pico_sdk_init()

# Credentials: turned into a header under build/; values never appear in flags or output
set(WIFI_FILE "${CMAKE_CURRENT_LIST_DIR}/wifi-credentials.txt")
if (NOT EXISTS "${WIFI_FILE}")
    set(WIFI_FILE "${CMAKE_CURRENT_LIST_DIR}/wifi-details.txt")
endif ()
if (NOT EXISTS "${WIFI_FILE}")
    message(FATAL_ERROR "Create wifi-details.txt with WIFI= and PASS= lines")
endif ()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(WIFI_HEADER "${CMAKE_CURRENT_BINARY_DIR}/secrets/wifi_secrets.h")
add_custom_command(
    OUTPUT "${WIFI_HEADER}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_LIST_DIR}/scripts/gen_wifi_header.py" "${WIFI_FILE}" "${WIFI_HEADER}"
    DEPENDS "${WIFI_FILE}" "${CMAKE_CURRENT_LIST_DIR}/scripts/gen_wifi_header.py"
    VERBATIM)

add_executable(pico_jjy src/main.c src/jjy.c src/carrier.c src/ntp.c "${WIFI_HEADER}")
pico_generate_pio_header(pico_jjy ${CMAKE_CURRENT_LIST_DIR}/src/tx.pio)
target_include_directories(pico_jjy PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/secrets")
target_compile_options(pico_jjy PRIVATE -Wall -Wextra)
target_link_libraries(pico_jjy pico_stdlib pico_multicore pico_rand pico_cyw43_arch_lwip_threadsafe_background
    hardware_pio hardware_dma hardware_clocks)
pico_enable_stdio_usb(pico_jjy 1)
pico_enable_stdio_uart(pico_jjy 0)
pico_add_extra_outputs(pico_jjy)
