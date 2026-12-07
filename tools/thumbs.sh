#!/bin/bash
# The catalog's tile pictures: tools/thumbs.py writes thumbs/*.svg, headless Chrome draws each at 300x240 on a
# transparent background.
set -euo pipefail
cd "$(dirname "$0")/.."
CHROME="${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}"
python3 tools/thumbs.py thumbs
for svg in thumbs/*.svg; do
    png="${svg%.svg}.png"
    "$CHROME" --headless=new --disable-gpu --hide-scrollbars --force-device-scale-factor=1 \
        --default-background-color=00000000 --window-size=300,240 \
        --screenshot="$PWD/$png" "file://$PWD/$svg" >/dev/null 2>&1
    echo "$png $(wc -c < "$png") bytes"
done
