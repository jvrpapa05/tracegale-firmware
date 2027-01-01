#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Runs the firmware tests and size check in a workspace made by setup-zephyr.sh.
#
# --ci is the short check GitHub runs, to save CI minutes: what only a clean machine proves (setup from nothing, the unit tests,
# the end-to-end run on the simulator, the sysbuild checks and the tracked sizes). The rest, which needs QEMU or many more
# builds (the QEMU and RISC-V end-to-end runs, the MQTT simulator builds the server's end-to-end test uses, other hardware
# families, and the real-MCUboot update test), runs in the maintainers' full local check before every push.
# Usage: scripts/ci/firmware-check.sh <zephyr-tag> [--update-size-baseline] [--ci]
set -euo pipefail

if [ "$#" -lt 1 ]; then
  echo "Usage: $0 <zephyr-tag> [--update-size-baseline] [--ci]" >&2
  exit 2
fi
tag=$1
update=()
ci=no
for option in "${@:2}"; do
  case "$option" in
    --update-size-baseline) update=(--update) ;;
    --ci) ci=yes ;;
    *)
      echo "Unknown option: $option" >&2
      exit 2
      ;;
  esac
done

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
# The exact Zephyr SDK this workspace's Zephyr asks for, which setup-zephyr.sh installed. Left to itself, Zephyr picks the
# newest installed SDK it accepts, and on a machine with several, an older Zephyr then built with a newer SDK's C library
# and failed (found 2026-11-16, when the nRF Connect SDK v2.9 picked up SDK 0.17.4).
ZEPHYR_SDK_INSTALL_DIR="$HOME/zephyr-sdk-$(cat "$(dirname "$repo")/zephyr/SDK_VERSION")"
export ZEPHYR_SDK_INSTALL_DIR
# The nRF Connect SDK has checks of its own, for what it adds to the Zephyr release it's built on.
case "$tag" in
  ncs-*) exec "$repo/scripts/ci/ncs-check.sh" "$@" ;;
esac
workspace=$(dirname "$repo")
out="$workspace/out"

cd "$workspace"
# shellcheck disable=SC1091
source .venv/bin/activate
export ZEPHYR_BASE="$workspace/zephyr"

rm -rf "$out"
mkdir -p "$out"

# A signing key for builds whose updates are checked. With MCUboot's own development key, Tracegale turns updates off.
imgtool="$workspace/bootloader/mcuboot/scripts/imgtool.py"
signing_key="$out/test-signing-key.pem"
python3 "$imgtool" keygen -k "$signing_key" -t ecdsa-p256
key_arg=("-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=\"$signing_key\"")

# Checks that one prj.conf line behaves correctly under sysbuild.
# Usage: check_sysbuild <board> <expect MCUboot: yes or no>
check_sysbuild() {
  local board=$1 expected=$2 dir config
  dir="$out/sysbuild/${board//\//_}"
  config="$dir/zephyr/.config"
  west build -p always --sysbuild -b "$board" -d "$dir" "$repo/firmware/samples/hello"

  if [ "$expected" = yes ]; then
    grep -q '^SB_CONFIG_BOOTLOADER_MCUBOOT=y' "$config" || {
      echo "$board: expected MCUboot to be on" >&2
      return 1
    }
    grep -q '^SB_CONFIG_BOOT_SIGNATURE_TYPE_ECDSA_P256=y' "$config" || {
      echo "$board: expected ECDSA P-256 signatures" >&2
      return 1
    }
    ls "$dir"/hello/zephyr/zephyr.signed.* >/dev/null || {
      echo "$board: expected a signed image" >&2
      return 1
    }
  elif grep -q '^SB_CONFIG_BOOTLOADER_MCUBOOT=y' "$config"; then
    echo "$board: expected MCUboot to be off" >&2
    return 1
  fi
  echo "Sysbuild check passed for $board (MCUboot expected: $expected)."
}

# Builds the connect sample for a board of another hardware family, and checks that the one line turned everything on.
# The application here also has Zephyr's connection manager, so the network wake builds against real drivers.
# Usage: check_family <board> [extra CMake arguments]
check_family() {
  local board=$1 dir config option transport=TRACEGALE_TRANSPORT_HTTPS
  shift
  dir="$out/family/${board//\//_}"
  config="$dir/zephyr/.config"
  case " $* " in
    *" -DCONFIG_TRACEGALE_TRANSPORT_MQTT=y "*) transport=TRACEGALE_TRANSPORT_MQTT ;;
  esac
  west build -p always --no-sysbuild -b "$board" -d "$dir" "$repo/firmware/samples/connect" -- \
    -DCONFIG_NET_CONNECTION_MANAGER=y "$@"
  for option in "$transport" TRACEGALE_CRASH TRACEGALE_NET_WAKE TRACEGALE_RESET_REASON; do
    grep -q "^CONFIG_$option=y" "$config" || {
      echo "$board: expected CONFIG_$option to be on" >&2
      return 1
    }
  done
  # Espressif's image tool copies only ordinary sections: one the linker made a NOTE leaves its data out, and the image
  # faults at its first read. Tracegale's build ID note once did that to all read-only data on the Xtensa chips.
  case "$board" in
    esp32*)
      if readelf -SW "$dir/zephyr/zephyr.elf" | grep -E '\.flash\.rodata +NOTE' >/dev/null; then
        echo "$board: the read-only data became a NOTE section, which the image tool leaves out" >&2
        return 1
      fi
      ;;
  esac
  echo "Family check passed for $board."
}

west twister \
  --testsuite-root "$repo/firmware" \
  --platform native_sim \
  --platform qemu_cortex_m3 \
  --platform qemu_riscv32 \
  --inline-logs \
  --outdir "$out/twister"

# A device with its own connection, provisioned at runtime, against a real TLS server.
# The simulator's options were renamed in Zephyr v4.2; before that, the older names. Found on v4.1 on 2026-12-24.
sim_overlay=overlay-sim.conf
if [ ! -f "$ZEPHYR_BASE/drivers/ethernet/Kconfig.native_tap" ]; then
  sim_overlay=overlay-sim-v3.conf
fi
west build -p always --no-sysbuild -b native_sim -d "$out/e2e" "$repo/firmware/samples/connect" -- \
  -DEXTRA_CONF_FILE="$sim_overlay"
# Tracegale's options together with those of every board this Zephyr has: a dependency loop would stop the build on some of them.
python3 "$repo/scripts/ci/kconfig_loops.py" "$out/e2e"
python3 "$repo/firmware/tests/e2e/run_e2e.py" "$out/e2e/zephyr/zephyr.exe"
# In CI mode, the MQTT simulator builds and the QEMU run are left to the local check.
if [ "$ci" = no ]; then
# The same run by the application's own loop, with no thread of Tracegale's but the one that connects; and without that one too.
for blocking in n y; do
  options=()
  if [ "$blocking" = y ]; then
    options=(--connect-blocking)
  fi
  west build -p always --no-sysbuild -b native_sim -d "$out/e2e-own-loop-$blocking" "$repo/firmware/samples/connect" -- \
    -DEXTRA_CONF_FILE="$sim_overlay;overlay-own-loop.conf" -DCONFIG_TRACEGALE_CONNECT_BLOCKING=$blocking
  python3 "$repo/firmware/tests/e2e/run_e2e.py" "$out/e2e-own-loop-$blocking/zephyr/zephyr.exe" "${options[@]}"
done
# The same device with the MQTT binding, which the server's end-to-end test runs against the broker in its Docker stack.
# Both MQTT builds have updates on, with a stand-in for MCUboot as in the unit tests, so the server's test can download a
# real image through the broker with several requests in flight. Their first slot is empty, so they take older images.
# Only on the newest Zephyr, whose builds that test uses: before v4.5, MCUboot on native_sim stops the build with a Kconfig
# warning about the code partition.
ota_sim=()
if [ "$(printf '%s\n' "$repo"/ci/manifests/west-v*.yml | sort -V | tail -n 1)" = "$repo/ci/manifests/west-$tag.yml" ]; then
  ota_sim=(-DCONFIG_BOOTLOADER_MCUBOOT=y -DCONFIG_TRACEGALE_OTA_DOWNGRADE=y)
fi
west build -p always --no-sysbuild -b native_sim -d "$out/e2e-mqtt" "$repo/firmware/samples/connect" -- \
  -DEXTRA_CONF_FILE="$sim_overlay" -DCONFIG_TRACEGALE_TRANSPORT_MQTT=y "${ota_sim[@]}"
if [ "${#ota_sim[@]}" -gt 0 ] && ! grep -q '^CONFIG_TRACEGALE_OTA=y' "$out/e2e-mqtt/zephyr/.config"; then
  echo "expected updates in the MQTT build" >&2
  exit 1
fi
grep -q '^CONFIG_TRACEGALE_TRANSPORT_MQTT=y' "$out/e2e-mqtt/zephyr/.config" || {
  echo "expected the MQTT binding in the MQTT build" >&2
  exit 1
}
# And with Zephyr's MQTT library, which Tracegale uses when the application has it on.
west build -p always --no-sysbuild -b native_sim -d "$out/e2e-mqtt-zephyr" "$repo/firmware/samples/connect" -- \
  -DEXTRA_CONF_FILE="$sim_overlay" -DCONFIG_TRACEGALE_TRANSPORT_MQTT=y -DCONFIG_MQTT_LIB=y "${ota_sim[@]}"
grep -q '^CONFIG_TRACEGALE_MQTT_CLIENT_ZEPHYR=y' "$out/e2e-mqtt-zephyr/zephyr/.config" || {
  echo "expected Zephyr's MQTT library with CONFIG_MQTT_LIB=y" >&2
  exit 1
}

# The same on Zephyr's own TCP stack and 64 KB of RAM. This also boots with real stack sizes, which the simulator doesn't check.
# Zephyr v3.7's older TLS library doesn't fit in that RAM, so it's left out.
case "$tag" in
  v3.*) ;;
  *)
    # Mbed TLS 3.6, in Zephyr v4.1 to v4.3, needs a bigger heap for the handshake than Mbed TLS 4 from v4.4. Measured on
    # 2026-12-24: 12,000 bytes failed the handshake on v4.1 and v4.3, and 14,000 passed on v4.1, v4.2 and v4.3. Giving
    # every version 14,000 would leave no room on v4.5.
    qemu_heap=()
    if grep -qs '^#define MBEDTLS_VERSION_MAJOR  *3$' "$workspace/modules/crypto/mbedtls/include/mbedtls/build_info.h"; then
      qemu_heap=(-DCONFIG_MBEDTLS_HEAP_SIZE=14000)
    fi
    west build -p always --no-sysbuild -b qemu_cortex_m3 -d "$out/e2e-qemu" "$repo/firmware/samples/connect" -- \
      -DEXTRA_CONF_FILE=overlay-qemu.conf "${qemu_heap[@]}"
    python3 "$repo/firmware/tests/e2e/run_e2e.py" --qemu "$out/e2e-qemu/zephyr/zephyr.elf"
    # And run by the application's own loop, where the connecting thread's stack fits beside the smaller heap.
    if [ "${#qemu_heap[@]}" -eq 0 ]; then
      west build -p always --no-sysbuild -b qemu_cortex_m3 -d "$out/e2e-qemu-own-loop" "$repo/firmware/samples/connect" -- \
        "-DEXTRA_CONF_FILE=overlay-qemu.conf;overlay-own-loop.conf" -DCONFIG_TRACEGALE_CONNECT_STACK_SIZE=4000 -DCONFIG_MAIN_STACK_SIZE=2048
      python3 "$repo/firmware/tests/e2e/run_e2e.py" --qemu "$out/e2e-qemu-own-loop/zephyr/zephyr.elf"
    fi
    ;;
esac
fi

check_sysbuild nrf52840dk/nrf52840 yes
check_sysbuild qemu_cortex_m3 no
check_sysbuild native_sim no
# Listed in mcuboot-unsupported-boards.txt.
check_sysbuild nrf52840dongle/nrf52840 no

for board in qemu_cortex_m3 qemu_riscv32; do
  west build -p always --no-sysbuild -b "$board" -d "$out/size/$board/on" "$repo/firmware/samples/hello"
  west build -p always --no-sysbuild -b "$board" -d "$out/size/$board/off" "$repo/firmware/samples/hello" \
    -- -DCONFIG_TRACEGALE=n

  python3 "$repo/scripts/ci/size_report.py" \
    --baseline "$repo/ci/size-baseline.json" \
    --key "$tag/$board" \
    --on "$out/size/$board/on/zephyr/zephyr.elf" \
    --off "$out/size/$board/off/zephyr/zephyr.elf" \
    "${update[@]}"
done

# What the one line costs an application that already has a network stack, on real hardware's toolchain and libraries.
board=nrf52840dk/nrf52840
west build -p always --no-sysbuild -b "$board" -d "$out/size/connect/on" "$repo/firmware/samples/connect"
west build -p always --no-sysbuild -b "$board" -d "$out/size/connect/off" "$repo/firmware/samples/connect" \
  -- -DCONFIG_TRACEGALE=n
python3 "$repo/scripts/ci/size_report.py" \
  --baseline "$repo/ci/size-baseline.json" \
  --key "$tag/$board/connect" \
  --on "$out/size/connect/on/zephyr/zephyr.elf" \
  --off "$out/size/connect/off/zephyr/zephyr.elf" \
  "${update[@]}"

# The same, with the MQTT binding in place of HTTPS, so the two figures compare directly.
west build -p always --no-sysbuild -b "$board" -d "$out/size/mqtt/on" "$repo/firmware/samples/connect" \
  -- -DCONFIG_TRACEGALE_TRANSPORT_MQTT=y
grep -q '^CONFIG_TRACEGALE_TRANSPORT_MQTT=y' "$out/size/mqtt/on/zephyr/.config" || {
  echo "$board: expected the MQTT binding" >&2
  exit 1
}
python3 "$repo/scripts/ci/size_report.py" \
  --baseline "$repo/ci/size-baseline.json" \
  --key "$tag/$board/mqtt" \
  --on "$out/size/mqtt/on/zephyr/zephyr.elf" \
  --off "$out/size/connect/off/zephyr/zephyr.elf" \
  "${update[@]}"

# And with Zephyr's MQTT library, which an application that already uses it shares with Tracegale.
west build -p always --no-sysbuild -b "$board" -d "$out/size/mqtt-zephyr/on" "$repo/firmware/samples/connect" \
  -- -DCONFIG_TRACEGALE_TRANSPORT_MQTT=y -DCONFIG_MQTT_LIB=y
grep -q '^CONFIG_TRACEGALE_MQTT_CLIENT_ZEPHYR=y' "$out/size/mqtt-zephyr/on/zephyr/.config" || {
  echo "$board: expected Zephyr's MQTT library" >&2
  exit 1
}
python3 "$repo/scripts/ci/size_report.py" \
  --baseline "$repo/ci/size-baseline.json" \
  --key "$tag/$board/mqtt-zephyr" \
  --on "$out/size/mqtt-zephyr/on/zephyr/zephyr.elf" \
  --off "$out/size/connect/off/zephyr/zephyr.elf" \
  "${update[@]}"

# What metrics cost the same application: its build above has them, as the one line gives, and this one doesn't.
west build -p always --no-sysbuild -b "$board" -d "$out/size/metrics/off" "$repo/firmware/samples/connect" \
  -- -DCONFIG_TRACEGALE_METRICS=n
grep -q '^CONFIG_TRACEGALE_METRICS=y' "$out/size/connect/on/zephyr/.config" || {
  echo "$board: expected metrics to be on with CONFIG_TRACEGALE=y" >&2
  exit 1
}
python3 "$repo/scripts/ci/size_report.py" \
  --baseline "$repo/ci/size-baseline.json" \
  --key "$tag/$board/metrics" \
  --on "$out/size/connect/on/zephyr/zephyr.elf" \
  --off "$out/size/metrics/off/zephyr/zephyr.elf" \
  "${update[@]}"

# What sending logs costs the same application, which has Zephyr's logging on.
west build -p always --no-sysbuild -b "$board" -d "$out/size/logs/off" "$repo/firmware/samples/connect" \
  -- -DCONFIG_TRACEGALE_LOGS=n
grep -q '^CONFIG_TRACEGALE_LOGS=y' "$out/size/connect/on/zephyr/.config" || {
  echo "$board: expected logs to be on in an application with CONFIG_LOG=y" >&2
  exit 1
}
python3 "$repo/scripts/ci/size_report.py" \
  --baseline "$repo/ci/size-baseline.json" \
  --key "$tag/$board/logs" \
  --on "$out/size/connect/on/zephyr/zephyr.elf" \
  --off "$out/size/logs/off/zephyr/zephyr.elf" \
  "${update[@]}"

# What over-the-air updates cost, on a build that has MCUboot: the same application with and without them.
west build -p always --sysbuild -b "$board" -d "$out/size/ota/on" "$repo/firmware/samples/connect" -- "${key_arg[@]}"
west build -p always --sysbuild -b "$board" -d "$out/size/ota/off" "$repo/firmware/samples/connect" \
  -- -DCONFIG_TRACEGALE_OTA=n "${key_arg[@]}"
grep -q '^CONFIG_TRACEGALE_OTA=y' "$out/size/ota/on/connect/zephyr/.config" || {
  echo "$board: expected updates to be on in a build with MCUboot and a signing key of its own" >&2
  exit 1
}
# With MCUboot's public development key, anyone could sign what the device runs, so Tracegale leaves updates off.
west build -p always --sysbuild -b "$board" -d "$out/ota-dev-key" "$repo/firmware/samples/connect"
if grep -q '^CONFIG_TRACEGALE_OTA=y' "$out/ota-dev-key/connect/zephyr/.config"; then
  echo "$board: expected updates to be off with MCUboot's development key" >&2
  exit 1
fi
# A product's build must stop, not only warn, when its updates turn out to be off.
if west build -p always --no-sysbuild --cmake-only -b "$board" -d "$out/ota-required" "$repo/firmware/samples/connect" -- \
  -DCONFIG_TRACEGALE_OTA_REQUIRED=y >"$out/ota-required.log" 2>&1; then
  echo "$board: expected CONFIG_TRACEGALE_OTA_REQUIRED to stop a build without updates" >&2
  exit 1
fi
grep -q "CONFIG_TRACEGALE_OTA_REQUIRED is set, but OTA updates are off" "$out/ota-required.log" || {
  cat "$out/ota-required.log" >&2
  exit 1
}
# Writing the log out after a fault can hang on a USB console, so the crash handler does it only on other consoles.
west build -p always --no-sysbuild -b nrf52840dongle/nrf52840 -d "$out/usb-console" "$repo/firmware/samples/connect"
for pair in "size/connect/on=yes" "usb-console=no"; do
  # Zephyr has files of this name too, and the workspace's own path may hold any word.
  object=$(find "$out/${pair%=*}/modules/tracegale" -name fatal.c.obj)
  if [ ! -f "$object" ]; then
    echo "${pair%=*}: expected one fatal.c.obj from Tracegale, found: ${object:-none}" >&2
    exit 1
  fi
  found=no
  if grep -aq log_panic "$object"; then found=yes; fi
  if [ "$found" != "${pair##*=}" ]; then
    echo "${pair%=*}: expected the crash handler to write the log out: ${pair##*=}" >&2
    exit 1
  fi
done
python3 "$repo/scripts/ci/size_report.py" \
  --baseline "$repo/ci/size-baseline.json" \
  --key "$tag/$board/ota" \
  --on "$out/size/ota/on/connect/zephyr/zephyr.elf" \
  --off "$out/size/ota/off/connect/zephyr/zephyr.elf" \
  "${update[@]}"

# Builds one image of the update test. The version is the application's VERSION file, so each image gets a copy of the sample.
# With own_loop set, the application's own loop runs Tracegale.
# Usage: build_ota_image <name> <minor version> [extra CMake arguments]
build_ota_image() {
  local name=$1 minor=$2 rig="$repo/firmware/tests/e2e/ota"
  shift 2
  mkdir -p "$out/ota"
  cp -r "$repo/firmware/samples/connect" "$out/ota/src-$name"
  sed -i "s/^VERSION_MINOR = .*/VERSION_MINOR = $minor/" "$out/ota/src-$name/VERSION"
  # The emulated board's flash isn't where its linker script expects it, which the linker's section check objects to.
  west build -p always --sysbuild -b mps2/an385 -d "$out/ota/$name" "$out/ota/src-$name" -- \
    "-DEXTRA_CONF_FILE=$rig/app.conf${own_loop:+;overlay-own-loop.conf}" -DEXTRA_DTC_OVERLAY_FILE="$rig/app.overlay" \
    -DEXTRA_LDFLAGS=-Wl,--no-check-sections \
    -Dmcuboot_EXTRA_CONF_FILE="$rig/mcuboot.conf" -Dmcuboot_EXTRA_DTC_OVERLAY_FILE="$rig/mcuboot.overlay" \
    -Dmcuboot_EXTRA_LDFLAGS=-Wl,--no-check-sections "${key_arg[@]}" "$@"
}

# The one line on unrelated hardware families: other vendors' drivers, entropy sources and links. Only the newest Zephyr
# version's manifest has these vendors' modules, which keeps the other versions' checks short.
newest=$(printf '%s\n' "$repo"/ci/manifests/west-v*.yml | sort -V | tail -n 1)
if [ "$ci" = no ] && [ "$newest" = "$repo/ci/manifests/west-$tag.yml" ]; then
  # STMicroelectronics, Arm Cortex-M7, Ethernet.
  check_family nucleo_f767zi
  # NXP, Arm Cortex-M4, Ethernet.
  check_family frdm_k64f
  # Espressif, RISC-V, Wi-Fi. Built without the vendor's radio binaries, so CI downloads none. Such an image doesn't run.
  check_family esp32c3_devkitm -DCONFIG_WIFI=y -DCONFIG_BUILD_ONLY_NO_BLOBS=y
  # Espressif, Xtensa, Wi-Fi: the original ESP32 and the ESP32-S3, then a real crash on each in Espressif's QEMU, kept
  # through the restart and decoded by the server's decoder.
  check_family esp32_devkitc/esp32/procpu -DCONFIG_WIFI=y -DCONFIG_BUILD_ONLY_NO_BLOBS=y
  check_family esp32s3_devkitc/esp32s3/procpu -DCONFIG_WIFI=y -DCONFIG_BUILD_ONLY_NO_BLOBS=y
  "$repo/scripts/ci/xtensa-crash-check.sh" "$out/xtensa-crash"
  # Cellular, through Zephyr's generic modem driver and PPP, on a board whose own devicetree describes its modem, and over
  # MQTT, so the binding builds with a real vendor toolchain and libraries too. The overlay names no board or modem.
  check_family rak5010/nrf52840 -DEXTRA_CONF_FILE=overlay-cellular.conf -DCONFIG_TRACEGALE_TRANSPORT_MQTT=y
  # LTE Cat 1 bis: a module driven over UART, PPP over CMUX through the same generic driver, with TLS and the device's key on
  # the host MCU. Also with enrollment, from a stand-in build file, since keeping the key on the host is why it's done this way.
  check_family nrf93m1dk/nrf54l15/cpuapp -DEXTRA_CONF_FILE=overlay-cellular.conf
  check_family nrf93m1dk/nrf54l15/cpuapp -DEXTRA_CONF_FILE=overlay-cellular.conf -DCONFIG_TRACEGALE_ENROLL=y \
    -DCONFIG_TRACEGALE_SERVER_HOST=\"fleet.example.com\" -DCONFIG_TRACEGALE_SERVER_CA=\"MAA=\" -DCONFIG_TRACEGALE_ENROLL_CERT=\"MAA=\"

  # The end-to-end run on RISC-V, with Tracegale's default stack: a TLS handshake, then a real crash through a restart.
  # Zephyr's qemu_riscv32 board has a network device only from v4.5. Logging is on here, unlike the 64 KB Arm run, so the
  # log records from just before the crash are checked to be still waiting after the restart.
  west build -p always --no-sysbuild -b qemu_riscv32 -d "$out/e2e-qemu-riscv" "$repo/firmware/samples/connect" -- \
    -DEXTRA_CONF_FILE=overlay-qemu-riscv.conf -DCONFIG_LOG=y
  python3 "$repo/firmware/tests/e2e/run_e2e.py" --qemu "$out/e2e-qemu-riscv/zephyr/zephyr.elf"

  # Real updates through the real MCUboot, on an emulated board whose flash is a file: an update interrupted by a power
  # cut, a downgrade, an image that can't reach the server and is rolled back, and an image signed with another key.
  # See firmware/tests/e2e/run_ota.py. The newest version only, because it takes several builds. It runs in both of
  # MCUboot's swap modes that need no scratch partition: swap using offset, Zephyr's default since v4.3, and swap using
  # move, the default of Zephyr v3.7 and the nRF Connect SDK, where most devices in production are.
  mkdir -p "$out/ota"
  python3 "$imgtool" keygen -k "$out/ota/other-key.pem" -t ecdsa-p256
  python3 "$imgtool" keygen -k "$out/ota/encryption-key.pem" -t ecdsa-p256
  # The last run encrypts its updates, and MCUboot decrypts them: what runs then isn't the bytes that were downloaded. In the second,
  # the application's own loop runs Tracegale; in the others, Tracegale's thread does.
  for mode in offset move encrypted; do
    swap=$mode
    # Where MCUboot looks for a new image in the second slot: swap using offset keeps the first sector free.
    image_start=4096
    own_loop=""
    if [ "$mode" = move ]; then
      image_start=0
      own_loop=yes
    fi
    signed=zephyr.signed.bin
    encrypt=()
    mode_args=()
    if [ "$mode" = encrypted ]; then
      swap=offset
      signed=zephyr.signed.encrypted.bin
      encrypt=(--encrypt "$out/ota/encryption-key.pem")
      mode_args=(-DSB_CONFIG_BOOT_ENCRYPTION=y "-DSB_CONFIG_BOOT_ENCRYPTION_KEY_FILE=\"$out/ota/encryption-key.pem\"")
      # As the guide says for encrypted images: without this, a power cut at the swap's last sector can leave a board that never starts.
      git -C bootloader/mcuboot checkout --quiet -- boot/bootutil/src/swap_offset.c
      git -C bootloader/mcuboot apply "$repo/firmware/patches/mcuboot-swap-offset-last-sector.patch"
      trap 'git -C bootloader/mcuboot checkout --quiet -- boot/bootutil/src/swap_offset.c' EXIT
    fi
    mode_args+=("-DSB_CONFIG_MCUBOOT_MODE_SWAP_USING_${swap^^}=y")
    build_ota_image "base-$mode" 2 "${mode_args[@]}"
    grep -q "^SB_CONFIG_MCUBOOT_MODE_SWAP_USING_${swap^^}=y" "$out/ota/base-$mode/zephyr/.config" || {
      echo "expected MCUboot's swap using $swap in the update test" >&2
      exit 1
    }
    build_ota_image "next-$mode" 3 "${mode_args[@]}"
    # An address that can't reach the server, and a short trial so the test doesn't wait 15 minutes.
    build_ota_image "bad-$mode" 4 '-DCONFIG_NET_CONFIG_MY_IPV4_ADDR="192.0.2.15"' \
      '-DCONFIG_NET_CONFIG_MY_IPV4_GW="192.0.2.1"' -DCONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S=30 "${mode_args[@]}"
    # The same firmware as "next", signed with a key made here, which the device's MCUboot has never seen.
    python3 "$imgtool" sign --version 1.5.0+0 --header-size 0x200 --slot-size 1048576 --align 4 \
      --key "$out/ota/other-key.pem" "${encrypt[@]}" "$out/ota/next-$mode/src-next-$mode/zephyr/zephyr.bin" "$out/ota/wrong-key-$mode.bin"
    echo "== The update test: $mode, with MCUboot's swap using $swap"
    python3 "$repo/firmware/tests/e2e/run_ota.py" \
      --mcuboot "$out/ota/base-$mode/mcuboot/zephyr/zephyr.bin" \
      --base "$out/ota/base-$mode/src-base-$mode/zephyr/zephyr.signed.bin" \
      --next "$out/ota/next-$mode/src-next-$mode/zephyr/$signed" \
      --bad "$out/ota/bad-$mode/src-bad-$mode/zephyr/$signed" \
      --wrong-key "$out/ota/wrong-key-$mode.bin" \
      --image-start "$image_start"
  done
fi
