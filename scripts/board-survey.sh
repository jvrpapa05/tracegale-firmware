#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Builds Tracegale for every board Zephyr supports, for the list in docs/firmware/boards.md. A development tool,
# not part of CI: it needs a full Zephyr workspace, with every module, and most of the Zephyr SDK's toolchains, several
# gigabytes, and an hour or more on a 12-thread machine.
#
#   samples/hello    on every board: does the one line, CONFIG_TRACEGALE=y, build?
#   samples/connect  on every board with a network interface: the whole stack, with its image size.
#
# Toolchains are verified against the checksums kept in ci/zephyr-sdk/ where they're pinned, and otherwise against the SDK
# release's own sha256.sum. Audio DSP toolchains (the Xtensa ones for Intel, NXP, MediaTek and AMD audio DSPs) aren't
# installed, so those boards are reported as not surveyed.
#
# It builds the commit checked out when it starts, from a copy of that commit, never the working tree: a survey runs for hours,
# and edits made meanwhile would otherwise reach some boards and not others (found 2026-11-15, when 140 boards met a Kconfig
# loop that existed for a few minutes). The commit is in out/commit, and each stage's in out/commit-<stage>.
# --retry-errors builds again only the boards that ended in an error last time, from the current commit, for after a fix;
# --only hello or --only connect runs one of the two stages.
# Usage: scripts/board-survey.sh [zephyr-tag, default v4.5.1] [--retry-errors] [--only hello|connect]
set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
tag=v4.5.1
retry=no
apps=(hello connect)
while [ "$#" -gt 0 ]; do
  option=$1
  shift
  case "$option" in
    --retry-errors) retry=yes ;;
    --only)
      apps=("${1:-}")
      shift || true
      case "${apps[0]}" in hello | connect) ;; *) echo "--only takes hello or connect" >&2; exit 2 ;; esac
      ;;
    v*) tag=$option ;;
    *)
      echo "Unknown option: $option" >&2
      exit 2
      ;;
  esac
done
workspace="$HOME/.cache/tracegale/workspaces/survey-$tag"
out="$workspace/out"
jobs=$(nproc)

mkdir -p "$workspace"
cd "$workspace"
python3 -m venv .venv
# shellcheck disable=SC1091
source .venv/bin/activate
pip install --quiet --upgrade pip
pip install --quiet "west==1.5.0"
[ -d .west ] || west init -m https://github.com/zephyrproject-rtos/zephyr --mr "$tag"
west update --narrow -o=--depth=1 >"$workspace/west-update.log" 2>&1
pip install --quiet -r zephyr/scripts/requirements-base.txt -r zephyr/scripts/requirements-build-test.txt \
  -r zephyr/scripts/requirements-run-test.txt
[ -f modules/hal/espressif/zephyr/requirements.txt ] && pip install --quiet -r modules/hal/espressif/zephyr/requirements.txt
# Boards whose secure firmware (TF-M) build signs images need imgtool; NXP's LPC11U6x boards need lpc_checksum.
[ -f bootloader/mcuboot/scripts/requirements.txt ] && pip install --quiet -r bootloader/mcuboot/scripts/requirements.txt
pip install --quiet "lpc_checksum==3.0.0"
west zephyr-export >/dev/null

sdk_version=$(cat zephyr/SDK_VERSION)
sdk="$HOME/zephyr-sdk-$sdk_version"
if [ ! -x "$sdk/setup.sh" ]; then
  echo "Zephyr SDK $sdk_version isn't installed. Run scripts/ci/setup-zephyr.sh for a workspace on this version first." >&2
  exit 1
fi
sums=$(mktemp -d)
gh release download "v$sdk_version" --repo zephyrproject-rtos/sdk-ng --pattern sha256.sum --dir "$sums" --clobber
while read -r archive; do
  name=${archive#toolchain_gnu_linux-x86_64_}
  name=${name%.tar.xz}
  case "$name" in
    xtensa-*adsp* | xtensa-intel_* | xtensa-nxp_* | xtensa-mtk_* | xtensa-amd_* | xtensa-sample_controller*) continue ;;
  esac
  [ -d "$sdk/gnu/$name" ] && continue
  echo "Installing the $name toolchain"
  gh release download "v$sdk_version" --repo zephyrproject-rtos/sdk-ng --pattern "$archive" --dir "$sums" --clobber
  pinned="$repo/ci/zephyr-sdk/$sdk_version.sha256"
  if grep -q -F "  $archive" "$pinned"; then
    (cd "$sums" && grep -F "  $archive" "$pinned" | sha256sum --check --strict --quiet)
  else
    (cd "$sums" && grep -F "  $archive" sha256.sum | sha256sum --check --strict --quiet)
  fi
  tar --extract --xz --file "$sums/$archive" --directory "$sdk/gnu"
  rm -f "$sums/$archive"
done < <(grep -o 'toolchain_gnu_linux-x86_64_[a-z0-9_-]*\.tar\.xz' "$sums/sha256.sum" | sort -u)
rm -rf "$sums"
(cd "$sdk" && ./setup.sh -c >/dev/null)

# A copy of the commit being surveyed.
commit=$(git -C "$repo" rev-parse HEAD)
snapshot="$workspace/tracegale-snapshot"
rm -rf "$snapshot"
mkdir -p "$snapshot" "$out"
git -C "$repo" archive "$commit" | tar --extract --directory "$snapshot"
echo "$commit" >"$out/commit"
# Each stage keeps its own, since --only can rebuild one stage from a later commit than the other.
for app in "${apps[@]}"; do echo "$commit" >"$out/commit-$app"; done

# The samples, with survey settings of their own, outside the repository so CI's runs never pick them up.
rm -rf "$out/apps"
mkdir -p "$out/apps"
cp -r "$snapshot/firmware/samples/hello" "$out/apps/hello"
cp -r "$snapshot/firmware/samples/connect" "$out/apps/connect"
cat >"$out/apps/hello/sample.yaml" <<'EOF'
tests:
  survey.tracegale.hello:
    build_only: true
EOF
# The connect sample keeps its settings in a flash partition labelled storage_partition, as most boards name it. A board
# without one is built with settings off, which Tracegale supports: it then keeps credentials in RAM until a restart.
# Its network: Zephyr turns a board's Ethernet driver on by itself, but a Wi-Fi board needs CONFIG_WIFI=y and a board whose
# network is a cellular modem needs the modem driver and PPP (overlay-cellular.conf), so those are built a second time with
# their link, which is what docs/firmware/boards.md reports for them. Thread and serial links aren't v1 links.
# The size of Mbed TLS's heap is Tracegale's default, set here because Zephyr's own wins when Tracegale is an extra module, as
# it is here. It only matters on boards where Mbed TLS has a heap of its own, such as those with a memory management unit.
cat >"$out/apps/connect/sample.yaml" <<'EOF'
common:
  build_only: true
  depends_on: netif
tests:
  survey.tracegale.connect:
    filter: dt_nodelabel_enabled("storage_partition")
    extra_configs:
      # Vendors' radio binaries aren't downloaded; boards that need them build without them.
      - CONFIG_BUILD_ONLY_NO_BLOBS=y
      - CONFIG_MBEDTLS_HEAP_SIZE=16384
  survey.tracegale.connect.no_settings:
    filter: not dt_nodelabel_enabled("storage_partition")
    extra_configs:
      - CONFIG_BUILD_ONLY_NO_BLOBS=y
      - CONFIG_MBEDTLS_HEAP_SIZE=16384
      - CONFIG_SETTINGS=n
      - CONFIG_SETTINGS_NVS=n
      - CONFIG_NVS=n
  survey.tracegale.connect.wifi:
    depends_on: netif:wifi
    filter: dt_nodelabel_enabled("storage_partition")
    extra_configs:
      - CONFIG_BUILD_ONLY_NO_BLOBS=y
      - CONFIG_MBEDTLS_HEAP_SIZE=16384
      - CONFIG_WIFI=y
  survey.tracegale.connect.wifi.no_settings:
    depends_on: netif:wifi
    filter: not dt_nodelabel_enabled("storage_partition")
    extra_configs:
      - CONFIG_BUILD_ONLY_NO_BLOBS=y
      - CONFIG_MBEDTLS_HEAP_SIZE=16384
      - CONFIG_WIFI=y
      - CONFIG_SETTINGS=n
      - CONFIG_SETTINGS_NVS=n
      - CONFIG_NVS=n
  survey.tracegale.connect.cellular:
    depends_on: netif:modem
    filter: dt_nodelabel_enabled("storage_partition")
    extra_args: EXTRA_CONF_FILE=overlay-cellular.conf
    extra_configs:
      - CONFIG_BUILD_ONLY_NO_BLOBS=y
      - CONFIG_MBEDTLS_HEAP_SIZE=16384
  survey.tracegale.connect.cellular.no_settings:
    depends_on: netif:modem
    filter: not dt_nodelabel_enabled("storage_partition")
    extra_args: EXTRA_CONF_FILE=overlay-cellular.conf
    extra_configs:
      - CONFIG_BUILD_ONLY_NO_BLOBS=y
      - CONFIG_MBEDTLS_HEAP_SIZE=16384
      - CONFIG_SETTINGS=n
      - CONFIG_SETTINGS_NVS=n
      - CONFIG_NVS=n
EOF

export ZEPHYR_BASE="$workspace/zephyr"
# The snapshot is a module of this workspace, so the samples find Tracegale.
export ZEPHYR_EXTRA_MODULES="$snapshot"
for app in "${apps[@]}"; do
  echo "== Survey: $app on every board, commit $commit"
  if [ "$retry" = yes ]; then
    # Twister reads the last report in the output folder and builds only what failed or errored, keeping the old folder as
    # twister-$app.1 and so on. The full results are the last full run's report with these replacing their entries.
    selection=(--only-failed)
  else
    selection=(--all)
  fi
  west twister -T "$out/apps/$app" "${selection[@]}" --build-only -j "$jobs" --outdir "$out/twister-$app" \
    --runtime-artifact-cleanup all >"$out/twister-$app.log" 2>&1 || true
  grep -E 'INFO.*(executed|Total complete|test configurations)' "$out/twister-$app.log" | tail -3
done
echo "Results: $out/twister-hello/twister.json and $out/twister-connect/twister.json"
