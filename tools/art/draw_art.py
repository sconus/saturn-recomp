#!/usr/bin/env python3
"""Makes the launcher's pixel art (plans/13-gui.md) in launcher/art/.

    python3 tools/art/draw_art.py [OUT_DIR]

The room is Serge's own picture, tools/art/source/room.jpg, brought down
to 480x270. The TV's screen is cut out (the launcher draws it) and the
mock-up cases on the shelf are taken off (the launcher draws a case for
each built game). The picture here has had the marks on its console and
pads painted out and its mock-up cases taken off (2026-12-23). The cases, lights and font drawn here are original,
with no logos or names. Only needed to change the art: the PNG files it
writes are kept in the repository. Needs Python 3 with Pillow and numpy.

Files (logical size 480x270, the launcher scales them by a whole number):
  room.png        the whole room, TV screen black (see SCREEN), shelf empty
  glass.png       drawn over the TV picture: the screen's rounded edges
  case.png        a jewel case without its cover (cover window see CASE)
  case_glare.png  the glare on a case's front
  case_empty.png  an empty place on the shelf (not drawn at the moment)
  case_hi.png     the outline round the picked case
  console_led.png the console's power light, on
  pad_led.png     a pad's light, on (a controller is connected)
"""
import math
import os
import sys

import numpy as np
from PIL import Image

W, H = 480, 270
# layout shared with launcher/layout.h (kept in step by launcher_unit)
SCREEN = (188, 29, 94, 67)          # x, y, w, h of the TV picture
CASE_W, CASE_H = 22, 35
SHELF_X = (19, 46, 74, 102, 129, 157, 185, 213,   # left half
           246, 274, 302, 330, 358, 386, 414, 442)  # right half
SHELF_ROW_Y = (173, 220)
CASE = (5, 1, 16, 33)               # cover window inside case.png
CONSOLE_LED = (226, 144)            # 2x1, the console's power light
PAD_LED = ((175, 152), (304, 152))  # 2x1, on each pad's start button
SOURCE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'source', 'room.jpg')


def rgb(h):
    h = h.lstrip('#')
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), 255)


class Canvas:
    def __init__(self, w, h, fill=(0, 0, 0, 0)):
        self.w, self.h = w, h
        self.a = np.zeros((h, w, 4), np.uint8)
        self.a[:, :] = fill

    def px(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            if len(c) == 4 and c[3] < 255:
                o = self.a[y, x].astype(float)
                t = c[3] / 255.0
                self.a[y, x, :3] = (o[:3] * (1 - t) + np.array(c[:3]) * t).astype(np.uint8)
                self.a[y, x, 3] = max(self.a[y, x, 3], c[3])
            else:
                self.a[y, x] = c if len(c) == 4 else (*c, 255)

    def rect(self, x, y, w, h, c):
        x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + w, self.w), min(y + h, self.h)
        if x1 <= x0 or y1 <= y0:
            return
        if c[3] == 255:
            self.a[y0:y1, x0:x1] = c
        else:
            for yy in range(y0, y1):
                for xx in range(x0, x1):
                    self.px(xx, yy, c)

    def hline(self, x, y, w, c):
        self.rect(x, y, w, 1, c)

    def vline(self, x, y, h, c):
        self.rect(x, y, 1, h, c)

    def frame(self, x, y, w, h, c):
        self.hline(x, y, w, c)
        self.hline(x, y + h - 1, w, c)
        self.vline(x, y, h, c)
        self.vline(x + w - 1, y, h, c)

    def ellipse(self, cx, cy, rx, ry, c, outline=None):
        for yy in range(int(cy - ry) - 1, int(cy + ry) + 2):
            for xx in range(int(cx - rx) - 1, int(cx + rx) + 2):
                d = ((xx + 0.5 - cx) / rx) ** 2 + ((yy + 0.5 - cy) / ry) ** 2
                if d <= 1.0:
                    edge = False
                    if outline is not None:
                        for ox, oy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                            d2 = ((xx + ox + 0.5 - cx) / rx) ** 2 + ((yy + oy + 0.5 - cy) / ry) ** 2
                            if d2 > 1.0:
                                edge = True
                    self.px(xx, yy, outline if edge else c)

    def rrect(self, x, y, w, h, r, c, outline=None):
        """rounded rectangle, radius r"""
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                if self._in_rr(xx, yy, x, y, w, h, r):
                    edge = outline is not None and not all(
                        self._in_rr(xx + ox, yy + oy, x, y, w, h, r)
                        for ox, oy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
                    self.px(xx, yy, outline if edge else c)

    @staticmethod
    def _in_rr(xx, yy, x, y, w, h, r):
        if xx < x or yy < y or xx >= x + w or yy >= y + h:
            return False
        cx = min(max(xx + 0.5, x + r), x + w - r)
        cy = min(max(yy + 0.5, y + r), y + h - r)
        return (xx + 0.5 - cx) ** 2 + (yy + 0.5 - cy) ** 2 <= r * r

    def poly(self, pts, c):
        ys = [p[1] for p in pts]
        for yy in range(int(min(ys)), int(max(ys)) + 1):
            xs = []
            n = len(pts)
            for i in range(n):
                (x0, y0), (x1, y1) = pts[i], pts[(i + 1) % n]
                if (y0 <= yy + 0.5 < y1) or (y1 <= yy + 0.5 < y0):
                    xs.append(x0 + (yy + 0.5 - y0) * (x1 - x0) / (y1 - y0))
            xs.sort()
            for i in range(0, len(xs) - 1, 2):
                for xx in range(int(round(xs[i])), int(round(xs[i + 1]))):
                    self.px(xx, yy, c)

    def line(self, x0, y0, x1, y1, c):
        n = int(max(abs(x1 - x0), abs(y1 - y0))) + 1
        for i in range(n + 1):
            t = i / max(n, 1)
            self.px(int(round(x0 + (x1 - x0) * t)), int(round(y0 + (y1 - y0) * t)), c)

    def glow(self, cx, cy, r, c, strength, ymax=10**9):
        """add light: brighten towards colour c, falling off over radius r (dithered steps)"""
        bayer = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
        for yy in range(max(0, int(cy - r)), min(self.h, int(cy + r) + 1, ymax)):
            for xx in range(max(0, int(cx - r)), min(self.w, int(cx + r) + 1)):
                d = math.hypot(xx - cx, (yy - cy) * 1.15) / r
                if d >= 1:
                    continue
                t = (1 - d) ** 1.6 * strength
                # posterize to steps of 1/6 with ordered dithering: a pixel-art light pool
                q = t * 6 + (bayer[yy % 4][xx % 4] / 16.0 - 0.5)
                t = max(0, round(q)) / 6.0
                if t <= 0:
                    continue
                o = self.a[yy, xx, :3].astype(float)
                n = o + (np.array(c[:3]) - o) * min(t, 0.9) * 0.55 + np.array(c[:3]) * t * 0.12
                self.a[yy, xx, :3] = np.clip(n, 0, 255).astype(np.uint8)

    def blit(self, other, x, y):
        for yy in range(other.h):
            for xx in range(other.w):
                c = other.a[yy, xx]
                if c[3]:
                    self.px(x + xx, y + yy, tuple(int(v) for v in c))

    def save(self, path):
        Image.fromarray(self.a, 'RGBA').save(path)


# ---------------------------------------------------------------- the room

def shelf_slots():
    return [(SHELF_X[c], y) for y in SHELF_ROW_Y for c in range(16)]


def is_screen(p):
    return int(p[2]) > 150 and int(p[2]) - int(p[0]) > 60


def room_and_glass():
    im = Image.open(SOURCE).convert('RGB')
    w, h = im.size
    cw = h * 16 // 9                       # crop the sides to 16:9
    x0 = (w - cw) // 2
    im = im.crop((x0, 0, x0 + cw, h)).resize((W, H), Image.BOX)
    a = np.asarray(im).copy()
    room = np.dstack([a, np.full((H, W), 255, np.uint8)])

    # the TV: per row, the screen runs from its first to its last blue dot;
    # outside that run the glass is the TV's own edge (opaque)
    sx, sy, sw, sh = SCREEN
    gl = np.zeros((sh, sw, 4), np.uint8)
    for y in range(sh):
        xs = [x for x in range(sw) if is_screen(a[sy + y, sx + x])]
        lo, hi = (min(xs), max(xs)) if xs else (sw, -1)
        for x in range(sw):
            if not lo <= x <= hi:
                gl[y, x, :3] = a[sy + y, sx + x]
                gl[y, x, 3] = 255
    room[sy:sy + sh, sx:sx + sw, :3] = 0

    # the shelf: each case place is filled, row by row, with the colour of
    # the gaps between the cases at that height (keeps the cubby's shading)
    for half in (0, 1):
        xs = SHELF_X[half * 8:half * 8 + 8]
        for y0 in SHELF_ROW_Y:
            for y in range(y0 - 1, y0 + CASE_H + 1):
                gap = [a[y, x + CASE_W + 3] for x in xs[:-1]]
                c = np.median(np.array(gap), axis=0).astype(np.uint8)
                for x in xs:
                    room[y, x - 2:x + CASE_W + 2, :3] = c

    # the lights, off: the console's power light and each pad's start button
    x, y = CONSOLE_LED
    room[y, x:x + 2, :3] = (0x3A, 0x20, 0x20)
    return room, gl


def save(a, path):
    Image.fromarray(a, 'RGBA').save(path)


# ---------------------------------------------------------------- the cases
CASE_EDGE = rgb('#120c1a')
SPINE = [rgb('#b8b0a4'), rgb('#ddd6c8'), rgb('#f0eadc')]


def case_base():
    """A tall jewel case seen from the front: a light spine band on the
    left (lines of grey "print", a small blue square, no names), a clear
    front over the cover (cover window CASE)."""
    c = Canvas(CASE_W, CASE_H)
    c.rect(0, 0, CASE_W, CASE_H, rgb('#1c1828'))
    c.frame(0, 0, CASE_W, CASE_H, CASE_EDGE)
    c.rect(1, 1, 4, CASE_H - 2, SPINE[1])
    c.vline(1, 1, CASE_H - 2, SPINE[0])
    c.vline(4, 1, CASE_H - 2, SPINE[2])
    c.rect(1, 1, 4, 3, rgb('#2a5cc8'))              # a small blue square
    c.px(2, 2, rgb('#8ab0ff'))
    for yy in range(6, CASE_H - 4):                 # grey print down the spine
        if yy % 6 != 5:
            c.px(2, yy, rgb('#8a8478'))
            if yy % 3:
                c.px(3, yy, rgb('#a8a296'))
    x, y, w, h = CASE
    c.a[y:y + h, x:x + w] = 0
    return c


def case_glare():
    """glare over the cover (the launcher draws case, cover, then this)"""
    c = Canvas(CASE_W, CASE_H)
    x, y, w, h = CASE
    for i in range(0, w + h):
        for t in range(2):
            xx, yy = x + i - t, y + h - 1 - i
            if x <= xx < x + w and y <= yy < y + h and i % 14 < 3:
                c.px(xx, yy, (255, 255, 255, 40))
    c.vline(x + w - 1, y, h, (255, 255, 255, 30))
    return c


def case_empty():
    c = Canvas(CASE_W, CASE_H)
    c.rect(0, 0, CASE_W, CASE_H, rgb('#1e1210'))
    c.frame(0, 0, CASE_W, CASE_H, rgb('#120a08'))
    return c


def case_hi():
    c = Canvas(CASE_W + 4, CASE_H + 4)
    c.frame(0, 0, CASE_W + 4, CASE_H + 4, rgb('#fff2a0'))
    c.frame(1, 1, CASE_W + 2, CASE_H + 2, rgb('#e0a030'))
    return c


def led(w, h, col):
    c = Canvas(w + 4, h + 4)
    c.rect(0, 0, w + 4, h + 4, (*col[:3], 50))
    c.rect(1, 1, w + 2, h + 2, (*col[:3], 110))
    c.rect(2, 2, w, h, col)
    return c


# 5x7 font, an original design, characters ' ' to '~'. runtime/frontend/font.c
# is made from this table (see tools/art/mkfont.py).
FONT = {
    ' ': [], '!': ['..#..'] * 5 + ['.....', '..#..'],
    '"': ['.#.#.', '.#.#.'], '#': ['.#.#.', '#####', '.#.#.', '.#.#.', '#####', '.#.#.'],
    '%': ['##..#', '##.#.', '..#..', '.#.##', '#..##'],
    "'": ['..#..', '..#..'], '(': ['...#.', '..#..', '.#...', '.#...', '.#...', '..#..', '...#.'],
    ')': ['.#...', '..#..', '...#.', '...#.', '...#.', '..#..', '.#...'],
    '*': ['.....', '#.#.#', '.###.', '#####', '.###.', '#.#.#'],
    '+': ['.....', '..#..', '..#..', '#####', '..#..', '..#..'],
    ',': ['.....'] * 5 + ['..#..', '.#...'], '-': ['.....'] * 3 + ['#####'],
    '.': ['.....'] * 6 + ['..#..'], '/': ['....#', '...#.', '...#.', '..#..', '.#...', '.#...', '#....'],
    '0': ['.###.', '#...#', '#..##', '#.#.#', '##..#', '#...#', '.###.'],
    '1': ['..#..', '.##..', '..#..', '..#..', '..#..', '..#..', '.###.'],
    '2': ['.###.', '#...#', '....#', '..##.', '.#...', '#....', '#####'],
    '3': ['####.', '....#', '....#', '.###.', '....#', '....#', '####.'],
    '4': ['...#.', '..##.', '.#.#.', '#..#.', '#####', '...#.', '...#.'],
    '5': ['#####', '#....', '####.', '....#', '....#', '#...#', '.###.'],
    '6': ['.###.', '#....', '#....', '####.', '#...#', '#...#', '.###.'],
    '7': ['#####', '....#', '...#.', '..#..', '.#...', '.#...', '.#...'],
    '8': ['.###.', '#...#', '#...#', '.###.', '#...#', '#...#', '.###.'],
    '9': ['.###.', '#...#', '#...#', '.####', '....#', '....#', '.###.'],
    ':': ['.....', '..#..', '.....', '.....', '.....', '..#..'],
    ';': ['.....', '..#..', '.....', '.....', '.....', '..#..', '.#...'],
    '<': ['...#.', '..#..', '.#...', '#....', '.#...', '..#..', '...#.'],
    '=': ['.....', '.....', '#####', '.....', '#####'],
    '>': ['.#...', '..#..', '...#.', '....#', '...#.', '..#..', '.#...'],
    '?': ['.###.', '#...#', '....#', '..##.', '..#..', '.....', '..#..'],
    '@': ['.###.', '#...#', '#.###', '#.#.#', '#.###', '#....', '.###.'],
    'A': ['.###.', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
    'B': ['####.', '#...#', '#...#', '####.', '#...#', '#...#', '####.'],
    'C': ['.###.', '#...#', '#....', '#....', '#....', '#...#', '.###.'],
    'D': ['###..', '#..#.', '#...#', '#...#', '#...#', '#..#.', '###..'],
    'E': ['#####', '#....', '#....', '####.', '#....', '#....', '#####'],
    'F': ['#####', '#....', '#....', '####.', '#....', '#....', '#....'],
    'G': ['.###.', '#...#', '#....', '#.###', '#...#', '#...#', '.####'],
    'H': ['#...#', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
    'I': ['.###.', '..#..', '..#..', '..#..', '..#..', '..#..', '.###.'],
    'J': ['..###', '...#.', '...#.', '...#.', '...#.', '#..#.', '.##..'],
    'K': ['#...#', '#..#.', '#.#..', '##...', '#.#..', '#..#.', '#...#'],
    'L': ['#....', '#....', '#....', '#....', '#....', '#....', '#####'],
    'M': ['#...#', '##.##', '#.#.#', '#.#.#', '#...#', '#...#', '#...#'],
    'N': ['#...#', '#...#', '##..#', '#.#.#', '#..##', '#...#', '#...#'],
    'O': ['.###.', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.'],
    'P': ['####.', '#...#', '#...#', '####.', '#....', '#....', '#....'],
    'Q': ['.###.', '#...#', '#...#', '#...#', '#.#.#', '#..#.', '.##.#'],
    'R': ['####.', '#...#', '#...#', '####.', '#.#..', '#..#.', '#...#'],
    'S': ['.####', '#....', '#....', '.###.', '....#', '....#', '####.'],
    'T': ['#####', '..#..', '..#..', '..#..', '..#..', '..#..', '..#..'],
    'U': ['#...#', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.'],
    'V': ['#...#', '#...#', '#...#', '#...#', '#...#', '.#.#.', '..#..'],
    'W': ['#...#', '#...#', '#...#', '#.#.#', '#.#.#', '#.#.#', '.#.#.'],
    'X': ['#...#', '#...#', '.#.#.', '..#..', '.#.#.', '#...#', '#...#'],
    'Y': ['#...#', '#...#', '.#.#.', '..#..', '..#..', '..#..', '..#..'],
    'Z': ['#####', '....#', '...#.', '..#..', '.#...', '#....', '#####'],
    '[': ['.###.', '.#...', '.#...', '.#...', '.#...', '.#...', '.###.'],
    '\\': ['#....', '.#...', '.#...', '..#..', '...#.', '...#.', '....#'],
    ']': ['.###.', '...#.', '...#.', '...#.', '...#.', '...#.', '.###.'],
    '^': ['..#..', '.#.#.', '#...#'], '_': ['.....'] * 6 + ['#####'],
    '`': ['.#...', '..#..'],
    '{': ['...#.', '..#..', '..#..', '.#...', '..#..', '..#..', '...#.'],
    '|': ['..#..'] * 7,
    '}': ['.#...', '..#..', '..#..', '...#.', '..#..', '..#..', '.#...'],
    '~': ['.....', '.....', '.#...', '#.#.#', '...#.'],
    '&': ['.##..', '#..#.', '#.#..', '.#...', '#.#.#', '#..#.', '.##.#'],
    '$': ['..#..', '.####', '#.#..', '.###.', '..#.#', '####.', '..#..'],
}
# arrows and symbols in the control characters' places of the sheet:
# 0x7F = a solid block (cursor); lower case is drawn as upper case
EXTRA = {
    127: ['#####'] * 7,
}


def font_sheet():
    c = Canvas(16 * 6, 6 * 8)
    for code in range(32, 128):
        ch = chr(code)
        rows = EXTRA.get(code) or FONT.get(ch.upper() if 'a' <= ch <= 'z' else ch, None)
        if rows is None:
            raise SystemExit('font: no glyph for %r' % ch)
        gx, gy = (code - 32) % 16 * 6, (code - 32) // 16 * 8
        for y, row in enumerate(rows):
            for x, b in enumerate(row):
                if b == '#':
                    c.px(gx + x, gy + y, (255, 255, 255, 255))
    return c


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'launcher', 'art')
    os.makedirs(out, exist_ok=True)
    room, gl = room_and_glass()
    save(room, os.path.join(out, 'room.png'))
    save(gl, os.path.join(out, 'glass.png'))
    case_base().save(os.path.join(out, 'case.png'))
    case_glare().save(os.path.join(out, 'case_glare.png'))
    case_empty().save(os.path.join(out, 'case_empty.png'))
    case_hi().save(os.path.join(out, 'case_hi.png'))
    led(3, 2, rgb('#60ff70')).save(os.path.join(out, 'console_led.png'))
    led(2, 1, rgb('#60c8ff')).save(os.path.join(out, 'pad_led.png'))


if __name__ == '__main__':
    main()
