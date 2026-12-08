#!/bin/bash
# Build loaf.pack with open-field's own tools.
#   ./build.sh            the pack into out/loaf.pack
#   ./build.sh host       the engine's host tests (build/loaf_host) and their checks
# OPEN_FIELD: an open-field checkout with its toolchain in open-xy/ (docs/build.md); LOAF_BREAKER: a LOAF BREAKER
# checkout (for the bank, made once into build/bank44.bin).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OF="${OPEN_FIELD:-$HOME/open-field-work/open-field}"
LB="${LOAF_BREAKER:-$HOME/open-field-work/loaf-breaker}"
VERSION="${LOAF_VERSION:-13}"
CYCLES="${LOAF_CYCLES:-14000}"        # the master input stage, which plays the break
OUT_CYCLES="${LOAF_OUT_CYCLES:-1000}" # the instrument stage, which only adds the block played (counted twice)
CACHE="${LOAF_CACHE:-5}"             # breaks decoded at once
mkdir -p "$HERE/build" "$HERE/out"

if [ "${1:-}" = host ]; then
    clang++ -std=c++17 -O2 -Wall -DLOAF_TRACE -o "$HERE/build/loaf_host" "$HERE/host/loaf_host.cpp" "$HERE/src/loaf_engine.cpp"
    mkdir -p "$HERE/build/wav"
    for s in loop stopped keys pads rolls rollback chaos pattern:1 pattern:3 pattern:19 pattern:27 swap filter; do
        "$HERE/build/loaf_host" "$HERE/build/bank44.bin" "$HERE/build/wav/${s/:/_}.wav" "$s" 10 | tail -1
    done
    python3 "$HERE/tools/check_host.py" "$HERE/build/bank44.bin" "$HERE/build/wav"
    exit 0
fi

# the breaks: LOAF BREAKER's whole library at 44,100 Hz (the OP-1 field's own rate, the WAVs' own: no resampling),
# levelled as its firmware's, then IMA ADPCM by tools/ima_encode.c (a look-ahead encoder any IMA decoder plays)
if [ ! -f "$HERE/build/bank44.bin" ]; then
    if [ ! -f "$HERE/build/bank44_pcm16.bin" ]; then
        (cd "$LB" && python3 tools/prep_breaks.py --list breaks/breaks.txt --all --break-slices 16 --transients \
            --rate 44100 --pcm16 --slots 255 --capacity 1000000000 --max-len 600000 -o "$HERE/build/bank44_pcm16.bin")
    fi
    clang -O2 -o "$HERE/build/ima_encode" "$HERE/tools/ima_encode.c" -lm
    "$HERE/build/ima_encode" "$HERE/build/bank44_pcm16.bin" "$HERE/build/bank44.bin" | tail -1
fi
BANK="$HERE/build/bank44.bin"
python3 "$HERE/tools/extract_tables.py" "$LB" >/dev/null
python3 "$HERE/tools/split_bank.py" "$BANK" "$HERE/build"
# the memory: CACHE places, each as long as the longest break, and the page's waveform picture (464 x 60 x 2 bytes)
PLACE=$(python3 - "$BANK" <<'PY'
import struct, sys
b = open(sys.argv[1], 'rb').read()
n = struct.unpack_from('<H', b, 6)[0]
print((max(struct.unpack_from('<I', b, 16 + 168 * i + 20)[0] for i in range(n)) * 2 + 31) & ~31)
PY
)
# and the kick: two places of 1.5 s (one played, one made: src/loaf.cpp kick_work)
KICK_ROOM=66176
MEMORY=$((CACHE * PLACE + 464 * 60 * 2 + 2 * KICK_ROOM * 2))   # (the waveform's picture: WAVE_W x WAVE_H)
printf '// made by build.sh\n#pragma once\n#define LOAF_MEMORY_BYTES %su\n#define LOAF_PLACE_BYTES %su\n#define LOAF_CACHE_BREAKS %s\n#define LOAF_KICK_ROOM %su\n' "$MEMORY" "$PLACE" "$CACHE" "$KICK_ROOM" > "$HERE/build/loaf_config.h"
bank_s() {   # symbol, bank file, assembly file
    printf '    .section .rodata\n    .align 4\n    .global %s\n    .type %s, STT_OBJECT\n%s:\n    .incbin "%s"\n    .align 4\n' "$1" "$1" "$1" "$2" > "$3"
}
bank_s loaf_bank "$HERE/build/bank_core.bin" "$HERE/build/loaf_bank.s"
[ ! -e "$HERE/build/bank_5.bin" ] || { echo "a fifth bank: loaf.cpp reads breaks 2-4.bin only" >&2; exit 1; }
# LOAF BREAKER's eleven built-in kicks, rendered by its own DSP (tools/render_kicks.c) into kicks.bin
LD="$LB/app/dsp"
mkdir -p "$HERE/build/kicks"
if [ ! -f "$HERE/build/kicks/kicks_ima.bin" ] || [ "$HERE/tools/render_kicks.c" -nt "$HERE/build/kicks/kicks_ima.bin" ]; then
    cc -std=c99 -O2 -w -I"$LD" "$HERE/tools/render_kicks.c" "$LD/brk.c" "$LD/brk_fx.c" "$LD/brk_synth.c" "$LD/adpcm.c" \
        "$LD/kick.c" "$LD/perc.c" "$LD/ovl.c" "$LD/brk_math.c" -lm -o "$HERE/build/render_kicks"
    "$HERE/build/render_kicks" "$HERE/build/kicks"
fi
# the files the install page puts in loaf's folder with the pack (version 12 on; before, packs of their own): the
# other breaks, a bank a file, and the kicks. loaf.cpp reads the kicks whole and splits each bank into a file per break
# at its first start (the bank read into the cache's places), keeping the slot tables in an index (breaks.idx)
cp "$HERE/build/bank_2.bin" "$HERE/out/breaks 2.bin"
cp "$HERE/build/bank_3.bin" "$HERE/out/breaks 3.bin"
cp "$HERE/build/bank_4.bin" "$HERE/out/breaks 4.bin"
cp "$HERE/build/kicks/kicks_ima.bin" "$HERE/out/kicks.bin"
FACTS=$(python3 - "$HERE/out" "$((CACHE * PLACE))" <<'PY'
import struct, sys
out, scratch = sys.argv[1], int(sys.argv[2])
def fnv(b):
    h = 2166136261
    for x in b:
        h = ((h ^ x) * 16777619) & 0xffffffff
    return h
stage, total, hashes = 0, 0, []
for k in (2, 3, 4):
    b = open("%s/breaks %d.bin" % (out, k), "rb").read()
    n = struct.unpack_from("<H", b, 6)[0]
    assert b[:4] == b"CHB1" and 0 < n <= 32, "bank %d: %d breaks" % (k, n)
    assert len(b) <= scratch, "bank %d (%d bytes) is larger than the cache's places (%d)" % (k, len(b), scratch)
    for i in range(n):
        ln, off = struct.unpack_from("<II", b, 16 + 168 * i + 20)
        assert off + (ln + 1) // 2 <= len(b)
        stage = max(stage, (ln + 1) // 2)
    total += n
    hashes.append("0x%08xu" % fnv(b))
kicks = open("%s/kicks.bin" % out, "rb").read()
r = lambda v: (v + 31) & ~31
print(" ".join(hashes), r(stage), total, r(len(kicks)))
PY
)
read -r H2 H3 H4 STAGE SPLIT_TOTAL KICKS_ROOM <<< "$FACTS"
INDEX=$(( (64 + 3 * (16 + 168 * 32) + 31) & ~31 ))
AT_KICKS=$MEMORY
AT_STAGE=$((AT_KICKS + KICKS_ROOM))
AT_INDEX=$((AT_STAGE + STAGE))
MEMORY=$((AT_INDEX + INDEX))
cat >> "$HERE/build/loaf_config.h" <<CFG
#define LOAF_HASH_2 $H2
#define LOAF_HASH_3 $H3
#define LOAF_HASH_4 $H4
#define LOAF_SPLIT_TOTAL ${SPLIT_TOTAL}u
#define LOAF_KICKS_ROOM ${KICKS_ROOM}u
#define LOAF_STAGE_BYTES ${STAGE}u
#define LOAF_INDEX_BYTES ${INDEX}u
#define LOAF_AT_KICKS ${AT_KICKS}u
#define LOAF_AT_STAGE ${AT_STAGE}u
#define LOAF_AT_INDEX ${AT_INDEX}u
CFG
sed -i '' -e "s/#define LOAF_MEMORY_BYTES [0-9]*u/#define LOAF_MEMORY_BYTES ${MEMORY}u/" "$HERE/build/loaf_config.h"
sed -e "s|@ROOT@|$HERE|g" -e "s|@VERSION@|$VERSION|" -e "s|@MEMORY@|$MEMORY|" -e "s|@CYCLES@|$CYCLES|" -e "s|@OUT_CYCLES@|$OUT_CYCLES|" \
    "$HERE/pack/recipe.in.json" > "$HERE/build/recipe.json"
cd "$OF"
rm -f "$HERE/build/loaf_card.s" "$HERE/out/loaf.pack"
python3 -I tools/pack_build.py card --recipe "$HERE/build/recipe.json" --out "$HERE/build/loaf_card.s"
rm -f "$HERE"/out/loaf*.pack
# (an include path for loaf_config.h: the build compiles with module/ only, so the header sits beside the source)
cp "$HERE/build/loaf_config.h" "$HERE/src/loaf_config.h"
python3 -I tools/pack_build.py build3 --build-dir "$HERE/build/obj" --recipe "$HERE/build/recipe.json" --profile profiles/op1f-1.7.3.json --out "$HERE/out/loaf.pack"
python3 -I tools/pack_build.py check --pack "$HERE/out/loaf.pack" | head -70
ls -la "$HERE/out"
