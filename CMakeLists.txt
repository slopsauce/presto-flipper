# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

# Pimoroni Presto (RP2350B + RM2/CYW43439): board header shipped with
# pico-sdk >= 2.3.0 (src/boards/include/boards/pimoroni_presto.h).
set(PICO_BOARD pimoroni_presto)

include(pico_sdk_import.cmake)
if(PICO_SDK_VERSION_STRING VERSION_LESS "2.3.0")
  message(FATAL_ERROR "pico-sdk >= 2.3.0 required (pimoroni_presto board), found ${PICO_SDK_VERSION_STRING}")
endif()

project(presto_flipper C CXX ASM)
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_BUILD_TYPE)
  # The display ISRs rely on SDK static inlines being inlined into RAM code.
  set(CMAKE_BUILD_TYPE Release)
endif()

pico_sdk_init()

add_executable(presto_flipper
  src/main.c
  src/display.c
  src/touch.c
  src/gfx.c
  src/font_flipper.c
  src/buzzer.c
  src/rpc.c
  src/flipper_ble.c
  src/ble_scan.c
  src/gamepad_ble.c
  src/settings.c
  src/ui.c
  src/ui_common.c
  src/clock.c
  src/tz.c
  src/config.c
  src/sntp.c
  src/wifi_ntp.c
  src/time_offset.c
  src/timescreen.c
  src/sounds.c
  src/png1.c
  src/gif1.c
  src/gifrec.c
  src/imgread.c
  src/gallery.c
  src/leds.c
  src/usb_desc.c
  src/usb_disk.c
  src/screenshot.c
  src/sd_spi.c
  third_party/fatfs/ff.c
  third_party/fatfs/ffunicode.c
)

pico_generate_pio_header(presto_flipper ${CMAKE_CURRENT_LIST_DIR}/src/st7701_timing.pio)
pico_generate_pio_header(presto_flipper ${CMAKE_CURRENT_LIST_DIR}/src/st7701_parallel.pio)
pico_generate_pio_header(presto_flipper ${CMAKE_CURRENT_LIST_DIR}/src/st7701_palette.pio)
pico_generate_pio_header(presto_flipper ${CMAKE_CURRENT_LIST_DIR}/src/ws2812.pio)

# btstack_config.h lives in src/
target_include_directories(presto_flipper PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src ${CMAKE_CURRENT_LIST_DIR}/third_party/fatfs)

target_compile_definitions(presto_flipper PRIVATE
  PICO_STACK_SIZE=0x1000          # whole SCRATCH_Y for core0 (uECC, BTstack)
  PICO_FLASH_BANK_TOTAL_SIZE=8192 # BTstack TLV: bonding keys + our settings
  PICO_FLASH_ASSUME_CORE1_SAFE=1  # core 1 only runs RAM code (see display.c)
  # We provide TinyUSB config + descriptors (CDC + MSC + reset interface);
  # pico_stdio_usb still inits TinyUSB and runs tud_task() in the background.
  PICO_STDIO_USB_ENABLE_IRQ_BACKGROUND_TASK=1
  PICO_STDIO_USB_ENABLE_TINYUSB_INIT=1
  PICO_ENABLE_USB_RESET_VIA_BAUD_RATE=1
  PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE=1
  PICO_USB_RESET_SUPPORT_MS_OS_20_DESCRIPTOR=0
)

target_compile_options(presto_flipper PRIVATE -Wall -Wextra -Wno-unused-parameter)
set_source_files_properties(third_party/fatfs/ff.c third_party/fatfs/ffunicode.c PROPERTIES COMPILE_OPTIONS "-w")

target_link_libraries(presto_flipper
  pico_stdlib
  pico_multicore
  hardware_pio
  hardware_dma
  hardware_spi
  hardware_i2c
  hardware_pwm
  pico_cyw43_arch_lwip_threadsafe_background # lwIP for the NTP sync (src/lwipopts.h)
  pico_btstack_ble
  pico_btstack_cyw43
  tinyusb_device
)

# GPIO0/1 are not free on the Presto (GPIO1 = LCD D0): logs over USB only.
pico_enable_stdio_usb(presto_flipper 1)
pico_enable_stdio_uart(presto_flipper 0)

pico_add_extra_outputs(presto_flipper)
