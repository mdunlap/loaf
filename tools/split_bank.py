#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Cut LOAF BREAKER's whole bank (brk_bank.h's layout) into the bank built into loaf.pack and the banks of the packs
of more breaks (as few as fit: each pack's body at most MOST bytes, a pack's room being 0x1f0000), each a bank of the
same layout. Writes bank_core.bin, bank_2.bin .. bank_K.bin and prints K.

    python3 tools/split_bank.py build/bank44.bin build/
"""
import struct
import sys
import zlib
from pathlib import Path

# the breaks in loaf.pack itself: LOAF BREAKER's own built-ins, the records most chopped, the best-known Amens
CORE = ['AMEN10 135', 'AMEN20 164', 'UPDOWN 165', 'AMEN19 172', 'AMEN14 175', 'FOCUZ 175', 'DETEST 175',
        'AMEN 145', 'THINK 114', 'APACHE 115', 'DRUMMER 100',
        'JUNGLE 175', 'NUSKOOL 140', 'CHOPPER 172', 'BREAKIN 175', 'AMEN04 170', 'AMEN13 173', 'AMEN15 174',
        'LO-FI 165', 'IDM 169', 'SATAN 200', 'PANTHER 170', 'SHUFFLE 190', 'NIGHT 175', 'TIMES 175',
        'BANGPHS 155', 'AKIRA 190']
# (27 breaks: ~0.89 MB at 22,050 Hz, ~1.78 MB at 44,100 Hz)
MOST = 1_940_000                     # a pack of breaks' bank, bytes: under a pack's room with its header and lists
SLOT = "<12sIIIIIBBH33I"


def read(path):
    b = Path(path).read_bytes()
    magic, ver, n, size, crc = struct.unpack_from("<IHHII", b, 0)
    assert magic == 0x31424843 and zlib.crc32(b[16:]) == crc, "not a sound bank"
    out = []
    for i in range(n):
        s = list(struct.unpack_from(SLOT, b, 16 + 168 * i))
        off, nbytes = s[4], s[5]
        out.append((s, b[off:off + nbytes]))
    return out


def write(path, slots):
    table, data = bytearray(), bytearray()
    off = 16 + 168 * len(slots)
    for s, d in slots:
        data += b"\0" * ((-len(data)) % 4)
        s = list(s)
        s[4] = off + len(data)
        table += struct.pack(SLOT, *s)
        data += d
    body = bytes(table + data)
    Path(path).write_bytes(struct.pack("<IHHII", 0x31424843, 1, len(slots), len(body), zlib.crc32(body)) + body)
    return len(body) + 16


def main():
    src, out = sys.argv[1], Path(sys.argv[2])
    slots = read(src)
    name = lambda s: s[0][0].rstrip(b"\0").decode()
    core = [s for s in slots if name(s) in CORE]
    assert len(core) == len(CORE), sorted(set(CORE) - {name(s) for s in core})
    rest = [s for s in slots if name(s) not in CORE]
    total = sum(len(d) + 168 for _, d in rest)
    k = 1
    while True:                                     # the fewest packs that each take their share
        parts = [[] for _ in range(k)]
        for i, s in enumerate(rest):                # by tempo, round the packs, so that each runs the whole range
            parts[i % k].append(s)
        if all(16 + sum(len(d) + 168 + 3 for _, d in p) <= MOST for p in parts):
            break
        k += 1
    for old in out.glob("bank_[0-9]*.bin"):
        old.unlink()
    n = write(out / "bank_core.bin", core)
    print(f"bank_core.bin: {len(core)} breaks, {n} bytes")
    for j, part in enumerate(parts):
        n = write(out / f"bank_{j + 2}.bin", part)
        print(f"bank_{j + 2}.bin: {len(part)} breaks, {n} bytes")
    print(f"packs of breaks: {k}")


if __name__ == "__main__":
    main()
