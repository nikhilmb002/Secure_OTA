# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(secure_ota LANGUAGES C)

# Portable update policy; shared with the ztest suite.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../lib/ota_policy
                 ${CMAKE_CURRENT_BINARY_DIR}/ota_policy)

target_sources(app PRIVATE
    src/main.c
    src/boot_guard.c
    src/fw_info.c
    src/self_test.c
    src/ota_manager.c
    src/smp_ble.c
    src/wifi_sta.c
)

if(CONFIG_APP_SHELL)
    target_sources(app PRIVATE src/ota_shell.c)
endif()

target_include_directories(app PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../lib/ota_policy/include
)
