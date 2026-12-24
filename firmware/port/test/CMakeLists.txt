# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# The tests in firmware/tests, on this machine and without Zephyr: the same files, with a port to a clock, storage and flash that
# are only simulated.
#
#   cmake -S firmware/port/test -B build && cmake --build build && ctest --test-dir build

cmake_minimum_required(VERSION 3.20)
project(tracegale_port_test C)
enable_testing()
include(../CMakeLists.txt)

set(tests ${CMAKE_CURRENT_LIST_DIR}/../../tests)
set(CMAKE_C_EXTENSIONS OFF)
add_compile_options(-g -O1 -Wall -Werror)
add_compile_definitions(_POSIX_C_SOURCE=200809L)
option(SANITIZE "Look for wrong memory accesses and undefined behaviour" ON)
if(SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

# A suite with its own tracegale_config.h here, and its sources in firmware/tests. LIKE another, it has both of that one's.
function(add_suite name)
  cmake_parse_arguments(PARSE_ARGV 1 suite "" "LIKE" "")
  if(NOT suite_LIKE)
    set(suite_LIKE ${name})
  endif()
  tracegale_add_library(tracegale_${name} ${CMAKE_CURRENT_LIST_DIR}/${suite_LIKE})
  set(sources)
  foreach(source IN LISTS suite_UNPARSED_ARGUMENTS)
    list(APPEND sources ${tests}/${suite_LIKE}/src/${source})
  endforeach()
  add_executable(${name} ${sources} ztest.c port_sim.c)
  # More warnings for what goes into products. The tests are written for a 32-bit system's sizes, in their messages too.
  target_compile_options(tracegale_${name} PRIVATE -Wextra -Wno-type-limits)
  target_compile_options(${name} PRIVATE -Wno-format)
  # What the tests look at is inside Tracegale, so they need its private headers too.
  target_include_directories(${name} PRIVATE include ../include ../../src ${tests}/common ${tests}/${suite_LIKE}/src)
  target_link_libraries(${name} PRIVATE tracegale_${name})
  add_test(NAME ${name} COMMAND ${name})
  # And on devices that have been up for 49.7 days, after which a clock of 32 bits in milliseconds starts again from 0: shortly before
  # it does, by more and more, so that it happens in the middle of every test, and long after it.
  if(NOT CMAKE_CROSSCOMPILING)
    set(n 0)
    foreach(uptime 4294967295 4294967276 4294967196 4294966296 4294962296 4294947296 4294907296 4294847296 4294667296 4293967296
            4291367296 4294967296 100000000000)
      math(EXPR n "${n} + 1")
      add_test(NAME ${name}_old_${n} COMMAND ${name})
      set_tests_properties(${name}_old_${n} PROPERTIES ENVIRONMENT TG_SIM_UPTIME_MS=${uptime})
    endforeach()
  endif()
endfunction()

# The fake servers of these suites are of the first kind of link, whose calls wait.
function(link_v1 name)
  target_sources(tracegale_${name} PRIVATE ../../src/link_v1.c)
  target_compile_definitions(tracegale_${name} PRIVATE TG_LINK_V1)
endfunction()

# firmware/port/check, on this port and on the same with mistakes in it.
add_suite(check)
target_sources(check PRIVATE check.c ../check/tg_port_check.c)

add_suite(steps main.c)
add_suite(link_check main.c)
add_suite(link_check_waits LIKE link_check main.c)
target_compile_definitions(link_check_waits PRIVATE TEST_TRANSPORT_THAT_WAITS)
link_v1(link_check_waits)
add_suite(core main.c)
link_v1(core)
add_suite(engine main.c)
link_v1(engine)
add_suite(metrics main.c fake.c)
link_v1(metrics)
add_suite(logs main.c fake.c)
link_v1(logs)
add_suite(crash main.c fake.c)
link_v1(crash)
add_suite(ota main.c fake.c steps.c)
link_v1(ota)
