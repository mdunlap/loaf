#!/bin/bash
# Build loaf.pack with open-field's own tools.
#   ./build.sh            the pack into out/loaf.pack
#   ./build.sh host       the engine's host tests (build/loaf_host) and their checks
# OPEN_FIELD: an open-field checkout with its toolchain in open-xy/ (docs/build.md); LOAF_BREAKER: a LOAF BREAKER
# checkout (for the bank, made once into build/bank.bin).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OF="${OPEN_FIELD:-$HOME/open-field-work/open-field}"
LB="${LOAF_BREAKER:-$HOME/open-field-work/loaf-breaker}"
VERSION="${LOAF_VERSION:-2}"
BREAKS_VERSION="${LOAF_BREAKS_VERSION:-1}"   # the packs of breaks: their content, not loaf's code
CYCLES="${LOAF_CYCLES:-30000}"
mkdir -p "$HERE/build" "$HERE/out"

if [ "${1:-}" = host ]; then
    clang++ -std=c++17 -O2 -Wall -DLOAF_TRACE -o "$HERE/build/loaf_host" "$HERE/host/loaf_host.cpp" "$HERE/src/loaf_engine.cpp"
    mkdir -p "$HERE/build/wav"
    for s in loop stopped keys pads rolls chaos pattern:1 pattern:3 pattern:19 pattern:27 swap filter; do
        "$HERE/build/loaf_host" "$HERE/build/bank.bin" "$HERE/build/wav/${s/:/_}.wav" "$s" 10 | tail -1
    done
    python3 "$HERE/tools/check_host.py" "$HERE/build/bank.bin" "$HERE/build/wav"
    exit 0
fi

if [ ! -f "$HERE/build/bank.bin" ]; then
    (cd "$LB" && python3 tools/prep_breaks.py --list breaks/breaks.txt --all --break-slices 16 --transients \
        --slots 255 --capacity 100000000 --max-len 400000 -o "$HERE/build/bank.bin")
fi
python3 "$HERE/tools/extract_tables.py" "$LB" >/dev/null
python3 "$HERE/tools/split_bank.py" "$HERE/build/bank.bin" "$HERE/build"
# the memory: every break of the three banks decoded (the whole bank's breaks, 32-byte aligned each)
MEMORY=$(python3 - "$HERE/build/bank.bin" <<'PY'
import struct, sys
b = open(sys.argv[1], 'rb').read()
n = struct.unpack_from('<H', b, 6)[0]
print(sum((struct.unpack_from('<I', b, 16 + 168 * i + 20)[0] * 2 + 31) & ~31 for i in range(n)))
PY
)
printf '// made by build.sh\n#pragma once\n#define LOAF_MEMORY_BYTES %su\n' "$MEMORY" > "$HERE/build/loaf_config.h"
bank_s() {   # symbol, bank file, assembly file
    printf '    .section .rodata\n    .align 4\n    .global %s\n    .type %s, STT_OBJECT\n%s:\n    .incbin "%s"\n    .align 4\n' "$1" "$1" "$1" "$2" > "$3"
}
bank_s loaf_bank "$HERE/build/bank_core.bin" "$HERE/build/loaf_bank.s"
bank_s loaf_bank_2 "$HERE/build/bank_2.bin" "$HERE/build/loaf_bank_2.s"
bank_s loaf_bank_3 "$HERE/build/bank_3.bin" "$HERE/build/loaf_bank_3.s"
for k in 2 3; do
    cat > "$HERE/build/recipe_$k.json" <<JSON
{
  "about": "More of LOAF BREAKER's breaks for loaf.pack (part $k of 3): a bank and nothing else, its name loaf_bank_$k offered to loaf, which reads it when it is here. It changes no place of the firmware and needs nothing.",
  "name": "loaf breaks $k",
  "version": $BREAKS_VERSION,
  "interface": 1,
  "build": "loaf_breaks_$k",
  "sources": ["$HERE/build/loaf_bank_$k.s"],
  "works_with": [],
  "serves": [],
  "exports": ["loaf_bank_$k"],
  "pictures": [],
  "marks": [],
  "named": true,
  "sum": false,
  "path": null
}
JSON
done
sed -e "s|@ROOT@|$HERE|g" -e "s|@VERSION@|$VERSION|" -e "s|@MEMORY@|$MEMORY|" -e "s|@CYCLES@|$CYCLES|" \
    "$HERE/pack/recipe.in.json" > "$HERE/build/recipe.json"
cd "$OF"
rm -f "$HERE/build/loaf_card.s" "$HERE/out/loaf.pack"
python3 -I tools/pack_build.py card --recipe "$HERE/build/recipe.json" --out "$HERE/build/loaf_card.s"
rm -f "$HERE/out/loaf breaks 2.pack" "$HERE/out/loaf breaks 3.pack"
# (an include path for loaf_config.h: the build compiles with module/ only, so the header sits beside the source)
cp "$HERE/build/loaf_config.h" "$HERE/src/loaf_config.h"
python3 -I tools/pack_build.py build3 --build-dir "$HERE/build/obj" --recipe "$HERE/build/recipe.json" --profile profiles/op1f-1.7.3.json --out "$HERE/out/loaf.pack"
for k in 2 3; do
    python3 -I tools/pack_build.py build3 --build-dir "$HERE/build/obj$k" --recipe "$HERE/build/recipe_$k.json" --profile profiles/op1f-1.7.3.json --out "$HERE/out/loaf breaks $k.pack"
done
python3 -I tools/pack_build.py check --pack "$HERE/out/loaf.pack" | head -70
ls -la "$HERE/out"
