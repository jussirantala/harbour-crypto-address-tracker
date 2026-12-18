#!/usr/bin/env python3
"""Generate the app icon PNGs (no dependencies). Usage: make_icon.py [OUTDIR]

Orange disc with a blocky white "B" (stem, three bars, two bowls).
"""
import math
import os
import struct
import sys
import zlib

SIZES = [86, 108, 128, 172]
NAME = "harbour-crypto-address-tracker"
ORANGE = (247, 147, 26)
WHITE = (255, 255, 255)

# (x0, x1, y0, y1) boxes in unit coordinates
B_BOXES = [
    (0.34, 0.42, 0.26, 0.74),   # stem
    (0.34, 0.60, 0.26, 0.34),   # top bar
    (0.34, 0.60, 0.46, 0.54),   # middle bar
    (0.34, 0.62, 0.66, 0.74),   # bottom bar
    (0.58, 0.66, 0.30, 0.50),   # upper bowl
    (0.60, 0.68, 0.50, 0.70),   # lower bowl
    (0.40, 0.44, 0.18, 0.26),   # top tick
    (0.52, 0.56, 0.18, 0.26),
    (0.40, 0.44, 0.74, 0.82),   # bottom tick
    (0.52, 0.56, 0.74, 0.82),
]


def png(path, w, h, rgba):
    raw = b"".join(b"\x00" + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        f.write(chunk(b"IEND", b""))


def shade(u, v):
    if math.hypot(u - 0.5, v - 0.5) > 0.48:
        return (0, 0, 0), 0.0
    for x0, x1, y0, y1 in B_BOXES:
        if x0 <= u <= x1 and y0 <= v <= y1:
            return WHITE, 1.0
    return ORANGE, 1.0


def render(size):
    ss = 4
    out = bytearray(size * size * 4)
    for y in range(size):
        for x in range(size):
            acc = [0.0, 0.0, 0.0]
            a_acc = 0.0
            for sy in range(ss):
                for sx in range(ss):
                    c, a = shade((x + (sx + 0.5) / ss) / size, (y + (sy + 0.5) / ss) / size)
                    acc = [p + q * a for p, q in zip(acc, c)]
                    a_acc += a
            i = (y * size + x) * 4
            if a_acc > 0:
                out[i:i + 3] = bytes(int(min(255, c / a_acc)) for c in acc)
            out[i + 3] = int(255 * a_acc / (ss * ss))
    return out


def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else "icons"
    for s in SIZES:
        d = os.path.join(outdir, "%dx%d" % (s, s))
        os.makedirs(d, exist_ok=True)
        png(os.path.join(d, NAME + ".png"), s, s, render(s))


if __name__ == "__main__":
    main()
