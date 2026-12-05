#!/usr/bin/env python3
"""
mkico.py - make the Windows CE frontend's icon from the CDE icons.

    mkico.py OUT.ico 32x32.pm 16x16.pm

frontend/wince/2048.ico is made this way from xm2048's CDE pixmaps:

    python3 dist/wince/mkico.py frontend/wince/2048.ico \\
        frontend/x11/motif/cde/icons/2048.m.pm frontend/x11/motif/cde/icons/2048.t.pm

so that both desktops show the same design, drawn for each: on the way,
the board's outer edge turns black, for the hard black edges of Windows'
own icons, and the board between the tiles turns black at 16x16 and the
game's text grey at 32x32, where black gaps looked heavy (CDE's icons
keep their bevelled board).  Each size goes in twice: in 16 colours (the
VGA palette, each pixel to its nearest) and in 256 (the pixmap's own
colours).  The pixmaps' transparent colour ("none") becomes the icon's
mask.

The file is laid out as SQLite/CE's and Palmweaver's icons are, which an
HP 620LX (CE 2.0) shows everywhere: 32x32/16, 16x16/16, 16x16/256,
32x32/256, with the directory's planes and bit counts left 0 (VC++'s icon
editor writes them so) and each image's size in its header.  One thing
matters for certain: under the mask, the colour must be black.  If it
isn't, the pixel inverts the screen ("inverse" in VC++'s icon editor,
shown in magenta), and CE 2.0's shell draws the small icon blank in
Explorer and the Start menu.

Python 3, standard library only.

Author: Claude Opus 5.5 (claude-opus-5-5), December 2026.
MIT License; see LICENSE.
"""

import re
import struct
import sys

VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128),
       (0, 128, 128), (192, 192, 192), (128, 128, 128), (255, 0, 0), (0, 255, 0),
       (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def readxpm(path):
    """An XPM's width, height, and rows of (r, g, b), None where transparent."""
    strs = re.findall(r'"((?:[^"\\]|\\.)*)"', open(path).read())
    w, h, nc, cpp = map(int, strs[0].split()[:4])
    colors = {}
    for line in strs[1:1 + nc]:
        v = re.search(r"\bc\s+(\S+)", line[cpp:]).group(1)
        colors[line[:cpp]] = (None if v.lower() == "none"
                              else tuple(int(v[i:i + 2], 16) for i in (1, 3, 5)))
    rows = strs[1 + nc:1 + nc + h]
    return w, h, [[colors[r[x * cpp:(x + 1) * cpp]] for x in range(w)] for r in rows]


BOARD = (0xbb, 0xad, 0xa0)          # the board between the tiles
GAPS = {16: (0, 0, 0), 32: (0x77, 0x6e, 0x65)}     # what it becomes, by size


def windows(pix, gaps):
    """The pixmap with its board's edge black and the board between the tiles gaps."""
    pix = [row[:] for row in pix]
    ys = [y for y, row in enumerate(pix) if any(row)]
    xs = [x for x in range(len(pix[0])) if any(row[x] for row in pix)]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            if x in (x0, x1) or y in (y0, y1):
                pix[y][x] = (0, 0, 0)
            elif pix[y][x] == BOARD:
                pix[y][x] = gaps
    return pix


def nearest(c, pal):
    return min(range(len(pal)), key=lambda i: sum((a - b) ** 2 for a, b in zip(c, pal[i])))


def image(w, h, pix, bpp):
    """One icon image: BITMAPINFOHEADER, palette, colour (XOR) bits, mask (AND) bits."""
    if bpp == 8:
        # black first: transparent pixels are index 0, black under the mask
        pal = [(0, 0, 0)] + sorted({c for row in pix for c in row if c} - {(0, 0, 0)})
        if len(pal) > 256:
            sys.exit("mkico: more than 255 colours")
        pal += [(0, 0, 0)] * (256 - len(pal))
        index = {c: i for i, c in enumerate(pal) if i == 0 or c != (0, 0, 0)}
        idx = index.get
    else:
        pal = VGA
        idx = lambda c: nearest(c, VGA)
    xor = b""
    stride = (w * bpp + 31) // 32 * 4
    for y in range(h - 1, -1, -1):                  # bottom row first
        bits = [idx(c) if c else 0 for c in pix[y]]
        if bpp == 8:
            row = bytes(bits)
        else:
            row = bytes((bits[i] << 4) | bits[i + 1] for i in range(0, w, 2))
        xor += row + b"\0" * (stride - len(row))
    andb = b""
    mstride = (w + 31) // 32 * 4
    for y in range(h - 1, -1, -1):
        row = bytearray(mstride)
        for x in range(w):
            if pix[y][x] is None:
                row[x // 8] |= 0x80 >> (x % 8)
        andb += bytes(row)
    hdr = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, bpp, 0, len(xor) + len(andb),
                      0, 0, 0, 0)
    palb = b"".join(struct.pack("BBBB", b, g, r, 0) for r, g, b in pal)
    return hdr + palb + xor + andb


def main():
    if len(sys.argv) != 4:
        sys.exit("usage: mkico.py OUT.ico 32x32.pm 16x16.pm")
    out, big, small = sys.argv[1:]
    sizes = {}
    for path in (big, small):
        w, h, pix = readxpm(path)
        sizes[w] = (h, windows(pix, GAPS[w]))
    if sorted(sizes) != [16, 32] or any(sizes[w][0] != w for w in sizes):
        sys.exit("mkico: needs a 32x32 and a 16x16 pixmap")
    imgs = [(w, bpp, image(w, w, sizes[w][1], bpp))
            for w, bpp in ((32, 4), (16, 4), (16, 8), (32, 8))]
    head = struct.pack("<HHH", 0, 1, len(imgs))
    off = 6 + 16 * len(imgs)
    dirs = body = b""
    for w, bpp, data in imgs:
        dirs += struct.pack("<BBBBHHII", w, w, 16 if bpp == 4 else 0, 0, 0, 0, len(data), off)
        off += len(data)
        body += data
    with open(out, "wb") as f:
        f.write(head + dirs + body)


if __name__ == "__main__":
    main()
