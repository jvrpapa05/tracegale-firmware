# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Tracegale for a project without Zephyr:
#
#   set(TRACEGALE_CONFIG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/config)  # has your tracegale_config.h
#   add_subdirectory(tracegale/firmware/port)
#   target_link_libraries(my_application PRIVATE tracegale)
#
# With another build system, add every file in src/ here to the project, and these three folders to its include paths:
# firmware/include, firmware/port/include, and the one with your tracegale_config.h. README.md has the rest.

cmake_minimum_required(VERSION 3.20)

set(TRACEGALE_PORT_DIR ${CMAKE_CURRENT_LIST_DIR})

# Adds Tracegale as a library of this name, for the tracegale_config.h in config_dir. An object library, because parts such as
# metrics register themselves, and a linker leaves such parts of an archive out.
function(tracegale_add_library name config_dir)
  file(GLOB sources CONFIGURE_DEPENDS ${TRACEGALE_PORT_DIR}/src/*.c)
  add_library(${name} OBJECT ${sources})
  target_include_directories(${name}
    PUBLIC ${TRACEGALE_PORT_DIR}/../include ${config_dir}
    PRIVATE ${TRACEGALE_PORT_DIR}/include)
  target_compile_features(${name} PRIVATE c_std_11)
endfunction()

# Writes a header with what an enrollment key's build file, tracegale.conf, says. With no build file, an empty one.
function(tracegale_header_from_conf conf header)
  set(text "/* Made by CMake from an enrollment key's build file. */\n")
  if(conf)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${conf}")
    file(STRINGS "${conf}" lines REGEX "^CONFIG_[A-Z0-9_]+=")
    foreach(line IN LISTS lines)
      string(REGEX REPLACE "^(CONFIG_[A-Z0-9_]+)=(.*)$" "#define \\1 \\2" line "${line}")
      string(REGEX REPLACE " y$" " 1" line "${line}")
      string(APPEND text "${line}\n")
    endforeach()
  endif()
  file(CONFIGURE OUTPUT "${header}" CONTENT "${text}" @ONLY)
endfunction()

if(TRACEGALE_CONFIG_DIR)
  if(NOT EXISTS ${TRACEGALE_CONFIG_DIR}/tracegale_config.h)
    message(FATAL_ERROR
      "Tracegale: ${TRACEGALE_CONFIG_DIR} has no tracegale_config.h. Copy firmware/port/tracegale_config.example.h there.")
  endif()
  tracegale_add_library(tracegale ${TRACEGALE_CONFIG_DIR})
endif()
