#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Cut LOAF BREAKER's whole bank (build/bank.bin, brk_bank.h's layout) into the bank built into loaf.pack and the
banks of the two packs of more breaks, each a bank of the same layout, so that each pack fits one pack's room.

    python3 tools/split_bank.py build/bank.bin build/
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
# (27 breaks, ~0.89 MB: with base.pack's ~1.0 MB it fits the loader N1's whole room of 2,031,616 bytes)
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
    a, b = [], []
    for i, s in enumerate(rest):                    # by tempo, one each way, so that both run the whole range
        (a if i % 2 == 0 else b).append(s)
    for file, part in (("bank_core.bin", core), ("bank_2.bin", a), ("bank_3.bin", b)):
        n = write(out / file, part)
        print(f"{file}: {len(part)} breaks, {n} bytes")


if __name__ == "__main__":
    main()
