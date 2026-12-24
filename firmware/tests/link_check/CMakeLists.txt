# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(tracegale_link_check_test)

target_include_directories(app PRIVATE ${ZEPHYR_TRACEGALE_MODULE_DIR}/firmware/src ../common)
target_sources(app PRIVATE src/main.c)
if(WAITS)
  target_compile_definitions(app PRIVATE TEST_TRANSPORT_THAT_WAITS)
endif()
