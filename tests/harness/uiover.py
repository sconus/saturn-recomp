# uiover.py UI.png WINDOW.png COLOUR...: every dot of the UI picture (--ui-shot)
# in one of these colours is that colour, 3x3, in the window (--win-shot at 3x):
# the menu is drawn over the filter, not under it (plans/19-polish.md).
# Prints what is wrong, or nothing.
import struct
import sys
import zlib


def read(f):
    d = open(f, "rb").read()
    w, h = struct.unpack(">II", d[16:24])
    i, raw = 8, b""
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8])
        if t == b"IDAT":
            raw += d[i + 8:i + 8 + n]
        i += 12 + n
    raw, st, prev, rows = zlib.decompress(raw), 1 + 3 * w, bytearray(3 * w), []
    for r in range(h):
        ft, l = raw[r * st], bytearray(raw[r * st + 1:(r + 1) * st])
        for k in range(3 * w):
            a, b, c = l[k - 3] if k > 2 else 0, prev[k], prev[k - 3] if k > 2 else 0
            if ft == 1: l[k] = (l[k] + a) & 255
            elif ft == 2: l[k] = (l[k] + b) & 255
            elif ft == 3: l[k] = (l[k] + (a + b) // 2) & 255
            elif ft == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                l[k] = (l[k] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(l))
        prev = l
    return w, h, rows


uw, uh, ui = read(sys.argv[1])
ww, wh, win = read(sys.argv[2])
if (ww, wh) != (uw * 3, uh * 3):
    sys.exit("the window is %dx%d, not 3 times %dx%d" % (ww, wh, uw, uh))
for c in sys.argv[3:]:
    want, seen = bytes.fromhex(c), 0
    for y in range(uh):
        for x in range(uw):
            if ui[y][3 * x:3 * x + 3] != want:
                continue
            seen += 1
            for r in win[3 * y:3 * y + 3]:
                if r[9 * x:9 * x + 9] != want * 3:
                    sys.exit("%s at %d,%d is %s in the window" % (c, x, y, r[9 * x:9 * x + 9].hex().upper()))
    if seen < 20:
        sys.exit("only %d dots are %s" % (seen, c))
