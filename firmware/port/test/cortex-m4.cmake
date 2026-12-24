# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Builds the tests for a Cortex-M4 with no operating system, and runs them on QEMU's: with a GCC for Arm that has picolibc, such as a
# Zephyr SDK's.
#
#   cmake -S firmware/port/test -B build -DCMAKE_TOOLCHAIN_FILE=cortex-m4.cmake -DCMAKE_C_COMPILER=<arm-zephyr-eabi-gcc> -DSANITIZE=OFF

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_FLAGS_INIT "-mcpu=cortex-m4 -mthumb --specs=picolibc.specs")
# Where QEMU's board has its memory. What the tests print, and their result, go to QEMU through semihosting.
set(CMAKE_EXE_LINKER_FLAGS_INIT
  "--crt0=semihost --oslib=semihost -Tpicolibc.ld -Wl,--defsym=__flash=0,--defsym=__flash_size=4M,--defsym=__ram=0x20000000,--defsym=__ram_size=4M,--defsym=__stack_size=64K")
set(CMAKE_CROSSCOMPILING_EMULATOR
  qemu-system-arm;-machine;mps2-an386;-nographic;-monitor;none;-serial;none;-semihosting-config;enable=on,target=native;-kernel)
