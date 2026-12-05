#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Checks of the engine's host renders against the bank itself (numpy).

    python3 tools/check_host.py build/bank.bin build/wav

1. loop.wav (the break at its own tempo, pattern BREAK) is the break: each 16th of the render against the break
   resampled to 44.1 kHz at level 0.8, as an SNR.
2. The roles the engine heard (printed by loaf_host) against LOAF BREAKER's own Slice Map, in floats, as brk.c has it.
"""
import struct
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np

STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
        107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
        876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
        4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
        22385, 24623, 27086, 29794, 32767]
ADJ = [-1, -1, -1, -1, 2, 4, 6, 8]


def decode(data, n):
    pred, idx = 0, 0
    out = np.zeros(n, np.int16)
    for i in range(n):
        code = (data[i >> 1] >> (4 * (i & 1))) & 15
        step = STEP[idx]
        diff = step >> 3
        if code & 4: diff += step
        if code & 2: diff += step >> 1
        if code & 1: diff += step >> 2
        pred = max(-32768, min(32767, pred - diff if code & 8 else pred + diff))
        idx = max(0, min(88, idx + ADJ[code & 7]))
        out[i] = pred
    return out


def slots(bank):
    n = struct.unpack_from("<H", bank, 6)[0]
    for i in range(n):
        s = struct.unpack_from("<12sIIIIIBBH33I", bank, 16 + 168 * i)
        yield dict(name=s[0].rstrip(b"\0").decode(), bpm=s[1] / 100, rate=s[2], len=s[3], off=s[4], bars=s[6],
                   nslices=s[7], slice=list(s[9:9 + s[7] + 1]))


def roles_float(x, rate, sl):
    """brk.c brk_auto_roles, in numpy floats."""
    def a(hz):
        return 1.0 - 2.0 ** (-9.0647 * hz / rate)
    al, am1, am2, ah = a(120), a(250), a(4000), a(7000)
    n = len(sl) - 1
    lo, mid, hr, en = [], [], [], []
    w = rate * 3 // 50
    for s in range(n):
        z = min(sl[s + 1], sl[s] + w)
        l1 = m1 = m2 = h1 = el = em = eh = et = 0.0
        for v in x[sl[s]:z] / 32768.0:
            l1 += (v - l1) * al
            m1 += (v - m1) * am1
            m2 += (v - m2) * am2
            h1 += (v - h1) * ah
            m = m2 - m1
            h = v - h1
            el += l1 * l1
            em += m * m
            eh += h * h
            et += v * v
        lo.append(el); mid.append(em); en.append(et); hr.append(eh / et if et > 1e-9 else 0.0)
    mxe = max(en)
    hit = [en[s] >= 0.015 * mxe for s in range(n)]
    mxl = max(lo[s] for s in range(n) if hit[s])
    mxm = max(mid[s] for s in range(n) if hit[s])
    mxh = max(hr[s] for s in range(n) if hit[s])
    roles = [0] * n
    bs, best = [-1.0] * 3, [0] * 3
    for s in range(n):
        if not hit[s]:
            continue
        nk, ns, nh = lo[s] / mxl, mid[s] / mxm, hr[s] / mxh
        sc = [nk - 0.5 * ns, ns - 0.7 * nk, nh - 0.6 * max(nk, ns)]
        for r in range(3):
            if sc[r] > bs[r]:
                bs[r], best[r] = sc[r], s
        r = 0
        if nk >= 0.45 and nk >= 0.8 * ns: r |= 1
        if ns >= 0.5 and ns > nk: r |= 2
        if not r and nh >= 0.6 and nk < 0.3 and ns < 0.5: r |= 4
        if not r and en[s] >= 0.08 * mxe: r |= 8
        roles[s] = r
    for r in range(3):
        if not any(x >> r & 1 for x in roles):
            roles[best[r]] |= 1 << r
    return roles


def role_text(r):
    t = ("K" if r & 1 else "") + ("S" if r & 2 else "") + ("H" if r & 4 else "") + ("P" if r & 8 else "")
    return t or "."


def main():
    bank = Path(sys.argv[1]).read_bytes()
    wavs = Path(sys.argv[2])
    host = Path(__file__).resolve().parent.parent / "build" / "loaf_host"
    all_slots = list(slots(bank))

    # 1. the loop at its own tempo is the break
    s = all_slots[10]
    x = decode(bank[s["off"]:], s["len"]).astype(np.float64)
    with wave.open(str(wavs / "loop.wav")) as w:
        y = np.frombuffer(w.readframes(w.getnframes()), np.int16).reshape(-1, 2)[:, 0].astype(np.float64)
    ratio = s["rate"] / 44100.0
    n = int(len(x) / ratio)
    # as LOAF BREAKER plays it: slice k from its own start (the bank's, a whole sample) at its 16th, on until the next
    f16 = 44100.0 * 60.0 / s["bpm"] / 4.0
    per = s["bars"] * 16 // s["nslices"]
    ref = np.zeros(n)
    for k in range(s["nslices"]):
        a, b = int(round(k * per * f16)), min(n, int(round((k + 1) * per * f16)))
        t = s["slice"][k] + (np.arange(a, b) - a) * ratio
        ref[a:b] = np.interp(t, np.arange(len(x)), x) * 0.8
    seg = y[:n]
    err = seg - ref
    snr = 10 * np.log10(np.sum(ref ** 2) / max(np.sum(err ** 2), 1e-9))
    print(f"loop of {s['name']} at its own tempo against the break: SNR {snr:.1f} dB over {n} frames")
    worst = []
    step = n // 32
    for k in range(32):
        a, b = k * step, (k + 1) * step
        e = 10 * np.log10(np.sum(ref[a:b] ** 2) / max(np.sum(err[a:b] ** 2), 1e-9))
        worst.append(e)
    print("  per 16th, worst %.1f dB, best %.1f dB" % (min(worst), max(worst)))

    # 2. roles
    agree = total = 0
    diffs = []
    for i, s in enumerate(all_slots):
        x = decode(bank[s["off"]:], s["len"])
        want = roles_float(x, s["rate"], s["slice"])
        got = subprocess.run([str(host), sys.argv[1], "/dev/null", "loop", str(i), "400"], capture_output=True,
                             text=True).stdout.split("\n")[1].split()[1:]
        wt = [role_text(r) for r in want]
        for a, b in zip(wt, got):
            total += 1
            agree += a == b
        if wt != got:
            diffs.append((s["name"], " ".join(wt), " ".join(got)))
    print(f"roles: {agree} of {total} slices as LOAF BREAKER hears them ({100.0 * agree / total:.1f} %)")
    for d in diffs[:8]:
        print("  %-12s float %s\n  %-12s int   %s" % (d[0], d[1], "", d[2]))


if __name__ == "__main__":
    main()
