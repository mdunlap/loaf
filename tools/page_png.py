#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The page as host/glue_test painted it (RGB565 + its texts) as PNG files, scaled 2x. The texts are drawn in a
monospace font standing in for the base's own 5x7 one, so the letters look a little different on the unit."""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

FONT = "/System/Library/Fonts/Menlo.ttc"


def rgb(c):
    return (((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)


def main():
    folder = Path(sys.argv[1])
    for raw in sorted(folder.glob("*.rgb565")):
        data = raw.read_bytes()
        img = Image.new("RGB", (480, 224))
        px = img.load()
        for i in range(480 * 224):
            c = data[2 * i] | data[2 * i + 1] << 8
            px[i % 480, i // 480] = rgb(c)
        img = img.resize((960, 448), Image.NEAREST)
        d = ImageDraw.Draw(img)
        for line in raw.with_suffix(".texts").read_text().splitlines():
            x, y, colour, scale, text = line.split("\t", 4)
            x, y, scale = int(x), int(y), int(scale)
            font = ImageFont.truetype(FONT, int(9.5 * scale * 2 / 1.2))
            d.text((2 * x, 2 * y - scale * 2), text, fill=rgb(int(colour)), font=font)
        out = raw.with_suffix(".png")
        img.save(out)
        print(out)


if __name__ == "__main__":
    main()
