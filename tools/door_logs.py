# Read-only: hello, logs, logread through open-field's door (builder/door.mjs's framing). Saves the newest logs.
import sys, time, mido

OUT = sys.argv[1] if len(sys.argv) > 1 else "."
HDR = [0x7D, 0x4F, 0x46]
HELLO, LOGS, LOGREAD = 0x20, 0x2B, 0x2C


def pack(p):
    out = []
    for g in range(0, len(p), 7):
        grp = p[g:g + 7]
        head = 0
        for i, b in enumerate(grp):
            if b & 0x80:
                head |= 1 << i
        out.append(head)
        out += [b & 0x7F for b in grp]
    return out


def unpack(p):
    out, i = [], 0
    while i < len(p):
        head = p[i]
        n = min(7, len(p) - i - 1)
        for k in range(n):
            out.append(p[i + 1 + k] | (((head >> k) & 1) << 7))
        i += 1 + n
    return bytes(out)


name = [n for n in mido.get_output_names() if "op-1" in n.lower()][0]
outp = mido.open_output(name)
inp = mido.open_input([n for n in mido.get_input_names() if "op-1" in n.lower()][0])
seq = 0


def ask(cmd, payload, timeout=3.0):
    global seq
    seq = (seq + 1) & 0x3F
    outp.send(mido.Message("sysex", data=HDR + [cmd, seq] + pack(list(payload))))
    t = time.time()
    while time.time() - t < timeout:
        for m in inp.iter_pending():
            if m.type != "sysex":
                continue
            d = list(m.data)
            if d[:3] == HDR and d[3] == cmd + 0x40 and d[4] == seq:
                return d[5], unpack(d[6:])
        time.sleep(0.005)
    raise SystemExit(f"no answer to {cmd:#x}")


st, p = ask(HELLO, [5])
print("hello status", st, "bytes", len(p), "build?", p[:16].hex())
names = []
st, p = ask(LOGS, [0])
count, first, n = p[0] | p[1] << 8, p[2], p[3]
o = 4
for k in range(n):
    size = int.from_bytes(p[o:o + 4], "little")
    L = p[o + 4]
    nm = p[o + 5:o + 5 + L].decode()
    names.append((nm, size))
    o += 5 + L
print("logs:", count, names)
for nm, size in names[:2]:
    data = b""
    while len(data) < size:
        want = min(2048, size - len(data))
        st, p = ask(LOGREAD, list(len(data).to_bytes(4, "little")) + list(want.to_bytes(2, "little")) + list(nm.encode()))
        if st != 0:
            print("logread status", st)
            break
        chunk = p[8:]
        if not chunk:
            break
        data += chunk
    fn = f"{OUT}/{nm.replace('/', '_')}"
    open(fn, "wb").write(data)
    print("saved", fn, len(data))
