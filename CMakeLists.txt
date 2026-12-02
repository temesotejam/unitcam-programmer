cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")
include(pico_sdk_import.cmake)

project(unitcam_programmer C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(unitcam_programmer
    main.c
    usb_descriptors.c
)

target_include_directories(unitcam_programmer PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(unitcam_programmer
    pico_stdlib
    hardware_uart
    hardware_gpio
    tinyusb_device
    tinyusb_board
)

pico_add_extra_outputs(unitcam_programmer)
