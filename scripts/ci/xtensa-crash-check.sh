#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Crash reports on Xtensa, end to end on emulated chips: builds the custom_link sample for the ESP32 and the ESP32-S3, runs
# each in Espressif's QEMU, crashes it at the shell, checks the crash is kept through the restart, and decodes it with the
# server's decoder image, expecting the test command's own functions in the backtrace. Espressif's QEMU has no ESP32-S2.
# Local only (the CI runner has no QEMU of Espressif's); firmware-check.sh runs it on the newest Zephyr.
#
# Usage, from a west workspace with its venv active: scripts/ci/xtensa-crash-check.sh <output folder>
set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
out=$1
mkdir -p "$out"

# Espressif's QEMU, pinned, and checked against its SHA-256 before it's unpacked.
qemu_release=esp-develop-9.2.2-20261109
qemu_file=qemu-xtensa-softmmu-esp_develop_9.2.2_20261109-x86_64-linux-gnu.tar.xz
qemu_sha256=fbc3bffa9fa71192847969a627a584aabe2e86d85bed4902a096ff06c2b8a815
qemu_dir="$HOME/.cache/tracegale/tools/esp-qemu-${qemu_release#esp-develop-}"
if [ ! -x "$qemu_dir/qemu/bin/qemu-system-xtensa" ]; then
  mkdir -p "$qemu_dir"
  curl -fsSL -o "$qemu_dir/$qemu_file" "https://github.com/espressif/qemu/releases/download/$qemu_release/$qemu_file"
  echo "$qemu_sha256  $qemu_dir/$qemu_file" | sha256sum --check --quiet
  tar -xJf "$qemu_dir/$qemu_file" -C "$qemu_dir"
  rm "$qemu_dir/$qemu_file"
fi
# QEMU's libraries come from Debian, in an image of their own, so nothing is installed here. Docker keeps that image, so they're downloaded once, and a
# download that arrives damaged is tried again.
debian=debian:trixie-slim@sha256:faa19aad47c2bab02ff384beff2e98af8a452d6a089015a639b502e123d48979
libraries=tracegale-check:esp-qemu
docker build --quiet --tag "$libraries" - >/dev/null <<EOF
FROM $debian
RUN for try in 1 2 3; do \
      apt-get -qq update && apt-get -qq install -y --no-install-recommends \
        python3 libsdl2-2.0-0 libslirp0 libgcrypt20 libpixman-1-0 libglib2.0-0t64 && exit 0; \
      rm -rf /var/lib/apt/lists/*; sleep 20; \
    done; exit 1
EOF
# The firmware's public repository has no server, so there the crash is kept and checked but not decoded.
decode=no
if [ -f "$repo/server/decoder/Dockerfile" ]; then
  decode=yes
  docker build --quiet --tag tracegale-decoder:xtensa --file "$repo/server/decoder/Dockerfile" "$repo/server" >/dev/null
fi

sdk_bin() { echo "$ZEPHYR_SDK_INSTALL_DIR/gnu/xtensa-espressif_$1_zephyr-elf/bin/xtensa-espressif_$1_zephyr-elf-$2"; }

# <board> <chip> <QEMU machine> <app offset in flash> [extra build options]
run() {
  local board=$1 chip=$2 machine=$3 offset=$4 dir store result
  shift 4
  dir="$out/${board//\//_}"
  west build -p always --no-sysbuild -b "$board" -d "$dir" "$repo/firmware/samples/custom_link" -- \
    -DCONFIG_TRACEGALE_SHELL_TEST=y "$@"
  python3 - "$dir/zephyr/zephyr.bin" "$dir/flash.bin" "$offset" "$dir/zephyr/.config" <<'EOF'
import re, sys
app, image, offset, config = sys.argv[1], sys.argv[2], int(sys.argv[3], 0), open(sys.argv[4]).read()
size = int(re.search(r'^CONFIG_ESPTOOLPY_FLASHSIZE="(\d+)MB"', config, re.M).group(1)) << 20
flash = bytearray(b"\xff" * size)
data = open(app, "rb").read()
flash[offset:offset + len(data)] = data
open(image, "wb").write(flash)
EOF
  store=$("$(sdk_bin "$chip" nm)" -S "$dir/zephyr/zephyr.elf" | awk '$4 == "store" && $3 ~ /[bB]/ {print $1, $2}')
  [ -n "$store" ] || { echo "$board: no crash store in the image" >&2; return 1; }
  local build_id
  build_id=$(python3 - "$dir/zephyr/zephyr.elf" <<'EOF'
import sys
# The note's ID through Tracegale's own symbols, as the server finds it: 16 bytes of note header, then the ID.
from elftools.elf.elffile import ELFFile
elf = ELFFile(open(sys.argv[1], "rb"))
symbols = {s.name: s["st_value"] for s in elf.get_section_by_name(".symtab").iter_symbols()}
start, end = symbols["__tg_build_id_start"], symbols["__tg_build_id_end"]
for segment in elf.iter_segments():
    if segment["p_type"] == "PT_LOAD" and segment["p_vaddr"] <= start and end <= segment["p_vaddr"] + segment["p_filesz"]:
        note = segment.data()[start - segment["p_vaddr"]:end - segment["p_vaddr"]]
        print(note[16:16 + int.from_bytes(note[4:8], "little")].hex())
        break
EOF
)
  [ -n "$build_id" ] || { echo "$board: the image's build ID isn't where the server looks" >&2; return 1; }
  # shellcheck disable=SC2086
  docker run --rm --network none -v "$dir:/b" -v "$qemu_dir:/q:ro" -v "$repo/scripts/ci:/s:ro" "$libraries" \
    python3 /s/xtensa_crash_check.py "$machine" $store "$build_id"
  if [ "$decode" = no ]; then
    echo "$board: not decoded, since this repository has no server"
    return 0
  fi
  # The decoder image's own GDB and the repository's decode.py, as the decoder runs them.
  result=$(docker run --rm --network none --entrypoint env -v "$dir:/b:ro" \
    -v "$repo/server/internal/decoder/decode.py:/opt/decode.py:ro" tracegale-decoder:xtensa -i PATH=/usr/bin:/bin HOME=/tmp \
    TG_ELF=/b/zephyr/zephyr.elf TG_DUMP=/b/crash.dump TG_SCRIPTS=/opt/zephyr-coredump gdb-multiarch -nx -nh -batch -q \
    -iex "set auto-load off" -iex "set debuginfod enabled off" -x /opt/decode.py /b/zephyr/zephyr.elf 2>/dev/null |
    sed -n 's/^TRACEGALE-RESULT //p')
  python3 - "$board" "$result" <<'EOF'
import json, sys
board, result = sys.argv[1], json.loads(sys.argv[2])
names = [f.get("function") for f in result["frames"]]
expected = ["test_crash_deepest", "test_crash_middle", "cmd_test_crash"]
if result.get("error") or names[1:4] != expected or len(result["registers"]) < 21:
    sys.exit(f"{board}: decoded {names}, error {result.get('error')!r}, {len(result['registers'])} registers")
print(f"{board}: decoded {' > '.join(names[:5])} ..., {len(result['registers'])} registers")
EOF
}

# QEMU reports chip revision 0, which Zephyr refuses on the ESP32 unless told otherwise; real chips don't need it.
run esp32_devkitc/esp32/procpu esp32 esp32 0x1000 -DCONFIG_ESP32_USE_UNSUPPORTED_REVISION=y
run esp32s3_devkitc/esp32s3/procpu esp32s3 esp32s3 0x0
echo "Xtensa crash check passed."
