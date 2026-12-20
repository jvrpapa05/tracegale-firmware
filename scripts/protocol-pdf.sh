#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Prints the device protocol's specification, docs/protocol/specification.md, as a PDF: scripts/protocol_spec.py lays it out
# as one HTML page for A4, and headless Chrome prints it. Chrome comes from $CHROME, the PATH (as on GitHub's runners), or
# else the Playwright image the screenshot script uses, pinned by digest, through Docker.
# Usage: scripts/protocol-pdf.sh <out.pdf>     $PYTHON is a Python with Python-Markdown, by default the docs site's.
set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
out=${1:?Usage: $0 <out.pdf>}
python=${PYTHON:-${TRACEGALE_TOOLS:-$HOME/.cache/tracegale/tools}/docs-venv/bin/python}
playwright=mcr.microsoft.com/playwright/python@sha256:42e251ec3238672c931be6c3565ff279690ae072c3e22058128d0412494f6866

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"$python" "$repo/scripts/protocol_spec.py" --html "$work/spec.html"

chrome=${CHROME:-$(command -v google-chrome || command -v chromium || command -v chromium-browser || true)}
flags=(--headless --no-sandbox --disable-gpu --no-pdf-header-footer --run-all-compositor-stages-before-draw
  --virtual-time-budget=10000)
if [ -n "$chrome" ]; then
  "$chrome" "${flags[@]}" --print-to-pdf="$work/spec.pdf" "file://$work/spec.html" 2>/dev/null
else
  chmod 777 "$work"
  docker run --rm --network none -v "$work:/work" "$playwright" \
    bash -c 'exec /ms-playwright/chromium-*/chrome-linux/chrome "$@"' chrome "${flags[@]}" \
    --print-to-pdf=/work/spec.pdf file:///work/spec.html 2>/dev/null
fi
[ -s "$work/spec.pdf" ] || { echo "Chrome made no PDF" >&2; exit 1; }
mkdir -p "$(dirname "$out")"
cp "$work/spec.pdf" "$out"
echo "The protocol specification is in $out."
