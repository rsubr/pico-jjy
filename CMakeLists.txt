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

add_executable(pico_jjy src/main.c src/jjy.c src/carrier.c src/ntp.c
    src/config.c src/led.c src/schedule.c src/power.c
    src/fat.c src/storage.c src/usb_descriptors.c)
pico_generate_pio_header(pico_jjy ${CMAKE_CURRENT_LIST_DIR}/src/tx.pio)
target_include_directories(pico_jjy PRIVATE src)
# USB: serial + reset interface (as pico_stdio_usb) + mass storage, with our descriptors
target_compile_definitions(pico_jjy PRIVATE
    PICO_STDIO_USB_USE_DEFAULT_DESCRIPTORS=0
    CFG_TUD_MSC=1
    CFG_TUD_MSC_EP_BUFSIZE=512)
# hardware test builds, never for normal use
option(JJY_TEST_FALLBACK "Bogus primary Wi-Fi network" OFF)
if (JJY_TEST_FALLBACK)
    target_compile_definitions(pico_jjy PRIVATE JJY_TEST_FALLBACK=1)
endif ()
option(JJY_TEST_SLEEP "Sleep cycle of a few minutes" OFF)
if (JJY_TEST_SLEEP)
    target_compile_definitions(pico_jjy PRIVATE JJY_TEST_SLEEP=1)
endif ()
target_compile_options(pico_jjy PRIVATE -Wall -Wextra)
target_link_libraries(pico_jjy pico_stdlib pico_multicore pico_rand pico_cyw43_arch_lwip_threadsafe_background
    hardware_pio hardware_dma hardware_clocks
    hardware_flash hardware_watchdog pico_flash pico_unique_id
    hardware_powman pico_aon_timer pico_low_power)
pico_enable_stdio_usb(pico_jjy 1)
pico_enable_stdio_uart(pico_jjy 0)
pico_add_extra_outputs(pico_jjy)
