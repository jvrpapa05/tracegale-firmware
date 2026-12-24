# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# A device that's a Linux program, with Mbed TLS 3.6 or 4 from its repository, submodules included:
#
#   cmake -S firmware/port/posix -B build -DMBEDTLS_DIR=<mbedtls>
#   cmake --build build
#   mkdir -p state && TRACEGALE_PORT_FOLDER=state build/device <server> <port> ca.der device.der device.key.der
#
# The web app's "Add a device" gives those three files. Or, with an enrollment key, the program adds itself: give the key's build
# file with -DTRACEGALE_CONF=<tracegale.conf>, with its token in it or in TRACEGALE_ENROLL_TOKEN when the program runs.

cmake_minimum_required(VERSION 3.20)
project(tracegale_posix C)

set(MBEDTLS_DIR "" CACHE PATH "Mbed TLS's source tree")
set(TRACEGALE_CONF "" CACHE FILEPATH "An enrollment key's build file, if devices enroll")
option(MQTT "MQTT rather than HTTPS" OFF)

if(NOT EXISTS ${MBEDTLS_DIR}/include/mbedtls/ssl.h)
  message(FATAL_ERROR "Set MBEDTLS_DIR to Mbed TLS's source tree: git clone --recurse-submodules --branch v3.6.8 https://github.com/Mbed-TLS/mbedtls")
endif()
set(ENABLE_TESTING OFF CACHE BOOL "")
set(ENABLE_PROGRAMS OFF CACHE BOOL "")
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "")
add_subdirectory(${MBEDTLS_DIR} mbedtls EXCLUDE_FROM_ALL)

include(../CMakeLists.txt)
# The program's tracegale_config.h includes this one, with what an enrollment key's build file says, or nothing.
tracegale_header_from_conf("${TRACEGALE_CONF}" ${CMAKE_BINARY_DIR}/config/tracegale_enroll.h)
tracegale_add_library(tracegale ${CMAKE_CURRENT_LIST_DIR}/config)
target_include_directories(tracegale PUBLIC ${CMAKE_BINARY_DIR}/config)
target_compile_definitions(tracegale PUBLIC _GNU_SOURCE $<$<BOOL:${MQTT}>:TRACEGALE_EXAMPLE_MQTT>)
target_compile_options(tracegale PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-type-limits)
# For PSA Crypto, with which a device makes its key when it enrolls.
target_link_libraries(tracegale PRIVATE mbedtls)

find_package(Threads REQUIRED)
add_executable(device main.c port_posix.c tls_mbedtls.c ../check/tg_port_check.c)
target_compile_options(device PRIVATE -Wall -Wextra)
# The build ID tells the server which build this is.
target_link_options(device PRIVATE -Wl,--build-id=sha1)
target_link_libraries(device PRIVATE tracegale mbedtls Threads::Threads)
