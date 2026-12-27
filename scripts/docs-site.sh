#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Builds the docs site into out/site with Zensical: scripts/docs_site.py assembles its pages from website/, the in-app Help
# guides, the firmware, server and protocol guides, the board list and the test reports; Zensical turns them into a static
# site, and scripts/protocol-pdf.sh prints the protocol's specification beside it. Zensical and its dependencies are
# installed from website/requirements.txt, pinned by hash.
# scripts/docs_finish.py then makes the site load nothing from anywhere else.
# Usage: scripts/docs-site.sh [--serve|--server]
#   --serve    serves it at http://127.0.0.1:8000 while you edit
#   --server   builds it into out/site-server instead, for the server's image, which has it under /docs/
set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
tools=${TRACEGALE_TOOLS:-$HOME/.cache/tracegale/tools}
venv="$tools/docs-venv"
stamp=$(sha256sum "$repo/website/requirements.txt" | cut -d' ' -f1)
if [ "$(cat "$venv/.stamp" 2>/dev/null)" != "$stamp" ]; then
  rm -rf "$venv"
  python3 -m venv "$venv"
  "$venv/bin/pip" install --quiet --require-hashes --no-deps -r "$repo/website/requirements.txt"
  echo "$stamp" >"$venv/.stamp"
fi

python3 "$repo/scripts/api_docs.py" --check
work="$repo/out/site-src"
out="$repo/out/site" kind=()
if [ "${1:-}" = "--server" ]; then
  out="$repo/out/site-server" kind=(--server)
fi
python3 "$repo/scripts/docs_site.py" "$repo" "$work" "${kind[@]}"
PYTHON="$venv/bin/python" "$repo/scripts/protocol-pdf.sh" "$work/docs/reference/protocol/tracegale-device-protocol-1.pdf"
cd "$work"
if [ "${1:-}" = "--serve" ]; then
  exec "$venv/bin/zensical" serve
fi
# Strict: a broken link or a page missing from the navigation fails the build.
"$venv/bin/zensical" build --clean --strict
python3 "$repo/scripts/docs_finish.py" "$work/site" "$tools/npm" "${kind[@]}"
rm -rf "$out"
mv "$work/site" "$out"
echo "The docs site is in $out: $(find "$out" -name '*.html' | wc -l) pages."
