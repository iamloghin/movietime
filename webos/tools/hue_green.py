#!/usr/bin/env python3
"""Hue-shift purple launcher art to vibrant green #33BE61, keeping near-white pixels (play triangle)."""
import colorsys, sys
from PIL import Image

TARGET = (0x33 / 255.0, 0xBE / 255.0, 0x61 / 255.0)
TH, TS, TV = colorsys.rgb_to_hsv(*TARGET)

def shift(im):
    im = im.convert("RGBA")
    px = im.load()
    w, h = im.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a == 0:
                continue
            mx, mn = max(r, g, b), min(r, g, b)
            # crisp white / near-white play triangle stays white
            if mn >= 220 and (mx - mn) <= 28:
                continue
            if mx >= 245 and (mx - mn) <= 18:
                continue
            rf, gf, bf = r / 255.0, g / 255.0, b / 255.0
            h0, s0, v0 = colorsys.rgb_to_hsv(rf, gf, bf)
            if s0 < 0.08:
                continue  # greys / near white
            # pull hue to the target green; keep value, lift saturation toward the brand green
            ns = min(1.0, max(s0, TS * 0.85))
            nv = v0
            nr, ng, nb = colorsys.hsv_to_rgb(TH, ns, nv)
            px[x, y] = (int(nr * 255 + 0.5), int(ng * 255 + 0.5), int(nb * 255 + 0.5), a)
    return im

def main():
    for p in sys.argv[1:]:
        im = Image.open(p)
        shift(im).save(p)
        print("green", p)

if __name__ == "__main__":
    main()
