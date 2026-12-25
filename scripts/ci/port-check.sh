#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Checks Tracegale without Zephyr (firmware/port): the firmware's own tests on this machine with GCC and with Clang, under the address
# and undefined-behaviour sanitizers, and on an emulated Cortex-M4 with no operating system; and the sizes there. Takes about
# 30 seconds. Needs CMake, Ninja, GCC and Clang, and for the Cortex-M4 a Zephyr SDK and QEMU.
#
# With --example, it builds the example device instead, in a folder that it leaves, with Mbed TLS from its source tree, and runs it
# against a real TLS server. TF-PSA-Crypto is given only where it isn't in Mbed TLS 4's own tree.
# Usage: scripts/ci/port-check.sh [--example <folder> <Mbed TLS> [<TF-PSA-Crypto>]]
set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
port="$repo/firmware/port"

if [ "${1:-}" = --example ] && [ "$#" -ge 3 ]; then
  echo "== Without Zephyr: the example device, against a real TLS server"
  folder=$2
  crypto=()
  if [ "$#" -gt 3 ]; then
    crypto=(-DTF_PSA_CRYPTO_DIR="$4")
  fi
  mkdir -p "$folder"
  cmake -S "$port/posix" -B "$folder" -G Ninja -DGEN_FILES=OFF -DMBEDTLS_DIR="$3" "${crypto[@]}" >"$folder/build.log"
  cmake --build "$folder" >"$folder/build.log" 2>&1 || {
    cat "$folder/build.log" >&2
    exit 1
  }
  python3 "$port/test/run_device.py" "$folder"
  exit 0
elif [ "$#" -gt 0 ]; then
  sed -n 's/^# Usage: /Usage: /p' "$0" >&2
  exit 2
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

echo "== Without Zephyr: the example's defaults are Kconfig's"
python3 "$port/test/check_config.py"

for compiler in gcc clang; do
  echo "== Without Zephyr: the firmware's tests, $compiler"
  cmake -S "$port/test" -B "$work/$compiler" -G Ninja -DCMAKE_C_COMPILER="$compiler" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >"$work/$compiler.log"
  cmake --build "$work/$compiler" >"$work/$compiler.log" 2>&1 || {
    cat "$work/$compiler.log" >&2
    exit 1
  }
  # Each suite also runs as on a device that has been up for 49.7 days, when a clock of 32 bits in milliseconds starts over.
  ctest --test-dir "$work/$compiler" --parallel 8 --output-on-failure | sed -n '/_old_/d; /Test *#/p; /tests passed/p; /FAIL/p; /expected that/p'
done

echo "== Without Zephyr: Clang's static analyzer"
python3 "$repo/scripts/ci/analyze.py" "$work/clang"

arm=$(find "$HOME" -maxdepth 6 -path '*zephyr-sdk*' -name arm-zephyr-eabi-gcc 2>/dev/null | sort -V | tail -1)
if [ -z "$arm" ] || ! command -v qemu-system-arm >/dev/null; then
  echo "No Zephyr SDK or no qemu-system-arm, so nothing is checked for a microcontroller." >&2
else
  echo "== Without Zephyr: the firmware's tests, on a Cortex-M4 with no operating system"
  cmake -S "$port/test" -B "$work/cortex-m4" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$port/test/cortex-m4.cmake" -DCMAKE_C_COMPILER="$arm" \
    -DSANITIZE=OFF >"$work/cortex-m4.log"
  cmake --build "$work/cortex-m4" >"$work/cortex-m4.log" 2>&1 || {
    cat "$work/cortex-m4.log" >&2
    exit 1
  }
  ctest --test-dir "$work/cortex-m4" --timeout 120 --output-on-failure |
    sed -n '/Test *#/p; /tests passed/p; /FAIL/p; /expected that/p'

  echo "== Without Zephyr: Tracegale's own size on a Cortex-M4, GCC $("$arm" -dumpversion), -Os"
  mkdir "$work/arm"
  # Sizes of Tracegale's own code. Usage: arm_size <what> [options...]
  arm_size() {
    local what=$1 objects="$work/arm/objects"
    shift
    rm -rf "$objects"
    mkdir "$objects"
    for source in "$port"/src/*.c; do
      "$arm" -std=c11 -Os -mcpu=cortex-m4 -mthumb -ffunction-sections -fdata-sections -Wall -Wextra -Werror \
        -Wno-unused-parameter -Wno-type-limits "$@" -I"$work/arm" -I"$port/include" -I"$repo/firmware/include" \
        -c "$source" -o "$objects/$(basename "$source" .c).o"
    done
    "${arm%gcc}size" --totals "$objects"/*.o |
      awk -v what="$what" 'END {printf "  %-40s %6d bytes of flash, %5d of RAM\n", what, $1 + $2, $2 + $3}'
  }
  # The example, with the features that its comments leave out given as options.
  printf '#include "%s"\n' "$port/tracegale_config.example.h" >"$work/arm/tracegale_config.h"
  arm_size "check-ins, metrics and logs over HTTPS"
  arm_size "and updates" -DCONFIG_TRACEGALE_OTA=1
  arm_size "and crash reports" -DCONFIG_TRACEGALE_OTA=1 -DCONFIG_TRACEGALE_CRASH=1
  cat >>"$work/arm/tracegale_config.h" <<'END'
#undef CONFIG_TRACEGALE_TRANSPORT_HTTPS
#define CONFIG_TRACEGALE_TRANSPORT_MQTT 1
#undef TRACEGALE_PORT_THREADS
#define TRACEGALE_PORT_THREADS 1
END
  arm_size "all of it over MQTT, with threads" -DCONFIG_TRACEGALE_OTA=1 -DCONFIG_TRACEGALE_CRASH=1
fi

echo "Tracegale without Zephyr: all passed."
