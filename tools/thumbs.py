#!/usr/bin/env python3
"""The catalog's tile pictures: SVG line art written here, PNG by tools/thumbs.sh (headless Chrome).

The install page's rules: PNG with transparency, exactly 5:4, at most 600x480 and 100 KB. Drawn for light mode
(the page inverts lightness in dark mode, keeping hue), in the colours the other tiles use: black lines, the OP-1's
blue, ochre and red, a light fill.
"""
import math, os, random, sys

INK, BLUE, OCHRE, RED, FILL, GREY = "#111111", "#3c6087", "#8a653c", "#e52817", "#efe6d6", "#b7b7b3"
W, H = 300, 240

# A slice of bread, 180 wide and 193 tall, its top left at (0, 0): straight sides, a crown wider than the body.
SLICE = ("M 25 193 L 155 193 Q 165 193 165 183 L 165 78 "
         "C 182 73, 188 53, 180 38 C 168 10, 130 0, 90 0 C 50 0, 12 10, 0 38 "
         "C -8 53, -2 73, 15 78 L 15 183 Q 15 193 25 193 Z")


def waveform(x0, x1, mid, hits, seed, step=3.0, scale=1.0):
    """A drum loop's overview: one vertical stroke every `step` px, each hit (x, height) decaying to the next."""
    rnd = random.Random(seed)
    parts, x = [], x0
    while x <= x1:
        a = 1.5
        for hx, h in hits:
            if x >= hx:
                a = max(a, h * math.exp(-(x - hx) / 14.0))
        a *= scale * (0.75 + 0.25 * rnd.random())
        parts.append("M %.1f %.1f V %.1f" % (x, mid - a, mid + a))
        x += step
    return " ".join(parts)


BREAK = [(2, 34), (24, 20), (46, 30), (69, 22), (91, 34), (113, 18), (124, 24), (136, 30), (158, 20), (170, 26)]


def defs(extra=""):
    return ('<defs><path id="slice" d="%s"/><clipPath id="in"><use href="#slice"/></clipPath>%s</defs>'
            % (SLICE, extra))


def chopped():
    """loaf: the slice cut in four, the pieces apart, the second one lifted (played out of order)."""
    pieces, bands = [], [(-10, 45), (45, 90), (90, 135), (135, 190)]
    moves = [(-15, 0), (-5, -14), (5, 0), (15, 6)]
    wave = waveform(6, 174, 128, BREAK, 7, scale=1.2)
    body = []
    for i, ((a, b), (dx, dy)) in enumerate(zip(bands, moves)):
        body.append(
            '<clipPath id="b%d"><rect x="%d" y="-10" width="%d" height="220"/></clipPath>' % (i, a, b - a))
        pieces.append(
            '<g transform="translate(%d %d)"><g clip-path="url(#b%d)"><g clip-path="url(#in)">'
            '<use href="#slice" fill="%s"/>'
            '<path d="%s" stroke="%s" stroke-width="2" stroke-linecap="round"/>'
            '<use href="#slice" fill="none" stroke="%s" stroke-width="12"/>'
            '<path d="M %d -10 V 210 M %d -10 V 210" stroke="%s" stroke-width="10"/>'
            '</g></g></g>' % (dx, dy, i, FILL, wave, BLUE, INK, a, b, INK))
    head = 'M 62 -14 V 206'   # the playhead, over the lifted piece
    art = "".join(pieces) + (
        '<path d="%s" stroke="%s" stroke-width="5" stroke-linecap="round"/>'
        '<path d="M 53 -22 L 71 -22 L 62 -11 Z" fill="%s"/>' % (head, RED, RED))
    return defs("".join(body)), art


def whole(inner):
    return ('<use href="#slice" fill="%s"/><g clip-path="url(#in)">%s'
            '<use href="#slice" fill="none" stroke="%s" stroke-width="12"/></g>' % (FILL, inner, INK))


def kick():
    """loaf kicks: one slice, one kick inside it: a low sine that falls in pitch and dies away."""
    pts = []
    for i in range(0, 600):
        t = i / 600.0
        x = 14 + 152 * t
        phase = 2 * math.pi * (1.2 * t + 1.6 * (1 - math.exp(-t * 6)))   # fast at the click, slow in the body
        a = 40 * math.exp(-t * 2.3) * min(1.0, t * 60)
        pts.append("%.1f %.1f" % (x, 122 - a * math.sin(phase)))
    inner = '<path d="M %s" fill="none" stroke="%s" stroke-width="5" stroke-linejoin="round" stroke-linecap="round"/>' % (
        " L ".join(pts), RED)
    return defs(), whole(inner)


def breaks(n):
    """loaf breaks n: a stack of slices (the library), the front one with its loop, the volume's number on it."""
    back = ""
    for k in range(2, 0, -1):
        back += ('<g transform="translate(%d %d)"><use href="#slice" fill="%s" stroke="%s" stroke-width="6"/></g>'
                 % (14 * k, -10 * k, FILL, INK))
    inner = '<path d="%s" stroke="%s" stroke-width="2" stroke-linecap="round"/>' % (
        waveform(14, 166, 128, BREAK, 11 + n, scale=0.9), BLUE)
    badge = ('<circle cx="160" cy="178" r="27" fill="%s" stroke="%s" stroke-width="5"/>'
             '<text x="160" y="190.5" text-anchor="middle" font-family="Helvetica Neue, Helvetica, Arial" '
             'font-weight="700" font-size="35" fill="#ffffff">%d</text>' % (OCHRE, INK, n))
    return defs(), back + whole(inner) + badge


SCALE = 0.88   # one size for the slice in every picture


def page(d, art, bounds):
    """The art, drawn within `bounds` (x0, y0, x1, y1) in its own units, at SCALE in the middle of the picture."""
    x0, y0, x1, y1 = bounds
    assert (x1 - x0) * SCALE <= W - 16 and (y1 - y0) * SCALE <= H - 16, "the art leaves the picture"
    tx = (W - (x1 - x0) * SCALE) / 2.0 - x0 * SCALE
    ty = (H - (y1 - y0) * SCALE) / 2.0 - y0 * SCALE
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d">%s'
            '<g transform="translate(%.1f %.1f) scale(%g)" stroke-linejoin="round">%s</g></svg>\n'
            % (W, H, W, H, d, tx, ty, SCALE, art))


def main(out):
    os.makedirs(out, exist_ok=True)
    # each with where it is drawn: the slice's crown reaches x -4 and 184; the strokes of the cut pieces lie inside
    pictures = {"loaf": (chopped(), (-19, -23, 199, 207)),
                "loaf kicks": (kick(), (-4, 0, 184, 193))}
    for n in (2, 3, 4):
        pictures["loaf breaks %d" % n] = (breaks(n), (-7, -23, 215, 208))
    for name, ((d, art), bounds) in pictures.items():
        with open(os.path.join(out, name + ".svg"), "w") as f:
            f.write(page(d, art, bounds))
        print(name)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "thumbs")
