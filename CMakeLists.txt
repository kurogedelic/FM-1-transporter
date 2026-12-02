cmake_minimum_required(VERSION 3.13)

# --- Pico-PIO-USB: вендоренный сабмодуль + патч bulk-multi-xact (без изменений) ---
set(FM1T_PIO_USB_SRC ${CMAKE_CURRENT_LIST_DIR}/lib/Pico-PIO-USB)
set(FM1T_PIO_USB_PATCH ${CMAKE_CURRENT_LIST_DIR}/lib/pico-pio-usb-bulk-multi-xact.patch)
set(PICO_PIO_USB_PATH ${CMAKE_BINARY_DIR}/Pico-PIO-USB-patched)
file(REMOVE_RECURSE ${PICO_PIO_USB_PATH})
file(COPY ${FM1T_PIO_USB_SRC}/src DESTINATION ${PICO_PIO_USB_PATH})
execute_process(
    COMMAND patch -p1 --forward --quiet -i ${FM1T_PIO_USB_PATCH}
    WORKING_DIRECTORY ${PICO_PIO_USB_PATH}
    RESULT_VARIABLE FM1T_PATCH_RESULT)
if (NOT FM1T_PATCH_RESULT EQUAL 0)
    message(FATAL_ERROR "Applying ${FM1T_PIO_USB_PATCH} failed")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FM1T_PIO_USB_PATCH})

# --- Выбор платы: xiao | debugprobe | rp2040zero ---
set(FM1T_BOARD xiao CACHE STRING "Board: xiao, debugprobe or rp2040zero")
set_property(CACHE FM1T_BOARD PROPERTY STRINGS xiao debugprobe rp2040zero)
if (FM1T_BOARD STREQUAL "debugprobe")
    set(FM1T_PROBE_PATCH ${CMAKE_CURRENT_LIST_DIR}/lib/pico-pio-usb-debugprobe.patch)
    execute_process(
        COMMAND patch -p1 --forward --quiet -i ${FM1T_PROBE_PATCH}
        WORKING_DIRECTORY ${PICO_PIO_USB_PATH}
        RESULT_VARIABLE FM1T_PATCH_RESULT)
    if (NOT FM1T_PATCH_RESULT EQUAL 0)
        message(FATAL_ERROR "Applying ${FM1T_PROBE_PATCH} failed")
    endif()
    file(REMOVE ${PICO_PIO_USB_PATH}/src/usb_tx.pio.h ${PICO_PIO_USB_PATH}/src/usb_rx.pio.h)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FM1T_PROBE_PATCH})
    set(FM1T_BOARD_DEBUGPROBE 1)
    set(FM1T_BOARD_RP2040_ZERO 0)
elseif (FM1T_BOARD STREQUAL "xiao")
    set(FM1T_BOARD_DEBUGPROBE 0)
    set(FM1T_BOARD_RP2040_ZERO 0)
elseif (FM1T_BOARD STREQUAL "rp2040zero")
    # Waveshare RP2040-Zero: те же GP0/GP1 для D+/D-, WS2812B на GP16.
    # Патч PIO не нужен: D- ровно на один пин выше D+.
    set(FM1T_BOARD_DEBUGPROBE 0)
    set(FM1T_BOARD_RP2040_ZERO 1)
else()
    message(FATAL_ERROR "FM1T_BOARD must be xiao, debugprobe or rp2040zero, not ${FM1T_BOARD}")
endif()

# --- Целевое устройство: fm1 | smk37 ---
set(FM1T_TARGET fm1 CACHE STRING "Target unit: fm1 or smk37")
set_property(CACHE FM1T_TARGET PROPERTY STRINGS fm1 smk37)
if (FM1T_TARGET STREQUAL "smk37")
    set(FM1T_TARGET_SMK37 1)
elseif (FM1T_TARGET STREQUAL "fm1")
    set(FM1T_TARGET_SMK37 0)
else()
    message(FATAL_ERROR "FM1T_TARGET must be fm1 or smk37, not ${FM1T_TARGET}")
endif()

set(LOG 2)

include(pico_sdk_import.cmake)
project(fm1_transporter C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

function(fm1t_add_firmware TARGET)
    add_executable(${TARGET}
        src/main.c
        src/recovery.c
        src/pio_host.c
        src/usb_device.c
        src/log.c
        src/led.c                 # <-- новый модуль индикации
        src/jieli_uboot.c
        src/transporter_proto.c
    )

    pico_generate_pio_header(${TARGET} ${CMAKE_CURRENT_LIST_DIR}/pio/usb_key.pio)
    
    target_include_directories(${TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
    target_compile_definitions(${TARGET} PRIVATE
        FM1T_BOARD_DEBUGPROBE=${FM1T_BOARD_DEBUGPROBE}
        FM1T_BOARD_RP2040_ZERO=${FM1T_BOARD_RP2040_ZERO}
        FM1T_TARGET_SMK37=${FM1T_TARGET_SMK37})

    target_link_libraries(${TARGET}
        pico_stdlib pico_multicore pico_unique_id
        pico_usb_reset_interface_headers
        pico_status_led          # <-- WS2812 через штатную библиотеку SDK
        hardware_pio hardware_gpio hardware_clocks hardware_dma
        tinyusb_device tinyusb_host tinyusb_pico_pio_usb)

    pico_enable_stdio_usb(${TARGET} 0)
    pico_enable_stdio_uart(${TARGET} 0)
    pico_add_extra_outputs(${TARGET})
endfunction()

fm1t_add_firmware(fm1_transporter)
fm1t_add_firmware(fm1_transporter_hostonly)
target_compile_definitions(fm1_transporter_hostonly PRIVATE FM1T_HOST_ONLY=1)

# Автономный тест светодиода: без USB_KEY и без PIO-USB host.
# Собирается той же платой и тем же драйвером LED, что и боевая прошивка.
add_executable(fm1_led_test
    src/led_test.c
    src/led.c
)
target_include_directories(fm1_led_test PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
target_compile_definitions(fm1_led_test PRIVATE
    FM1T_BOARD_DEBUGPROBE=${FM1T_BOARD_DEBUGPROBE}
    FM1T_BOARD_RP2040_ZERO=${FM1T_BOARD_RP2040_ZERO}
    FM1T_TARGET_SMK37=${FM1T_TARGET_SMK37})
target_link_libraries(fm1_led_test
    pico_stdlib
    hardware_pio
    hardware_gpio
    hardware_clocks
    pico_status_led
)
# Здесь stdio можно вывести в UART (GP0/GP1 свободны, клавиатуры нет).
pico_enable_stdio_usb(fm1_led_test 0)
pico_enable_stdio_uart(fm1_led_test 1)
pico_add_extra_outputs(fm1_led_test)
