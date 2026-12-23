# Rotation screen tests (RBG0, RBG1). python3 -I gen_rot.py NAME > ../NAME.s
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vgen import *
which = sys.argv[1]
t = T()
R, G, B, W, K = "F80000", "00F800", "0000F8", "F8F8F8", "000000"
COL = [R, G, B, W]

def w32(v):  return [(v >> 16) & 0xFFFF, v & 0xFFFF]
def fix(v):  return w32(int(round(v * 65536)) & 0xFFFFFFFF)   # any field with 16 fraction bits or fewer
def i16(v):  return [int(v) & 0xFFFF]

def table(xst=0, yst=0, zst=0, dxst=0, dyst=1, dx=1, dy=0, m=(1, 0, 0, 0, 1, 0), p=(0, 0, 0), c=(0, 0, 0),
          mx=0, my=0, kx=1, ky=1, kast=0, dkast=0, dkax=0):
    ws = fix(xst) + fix(yst) + fix(zst) + fix(dxst) + fix(dyst) + fix(dx) + fix(dy)
    for v in m: ws += fix(v)
    ws += i16(p[0]) + i16(p[1]) + i16(p[2]) + [0] + i16(c[0]) + i16(c[1]) + i16(c[2]) + [0]
    ws += fix(mx) + fix(my) + fix(kx) + fix(ky) + fix(kast) + fix(dkast) + fix(dkax)
    assert len(ws) == 0x30
    return ws

def common(extra_regs, ta, tb=None):
    t.raw(open(S + "/solid.txt").read())
    m = [1 + (cx % 2) + 2 * (cy % 2) for cy in range(64) for cx in range(64)]
    t.words(0x25E04000, m, "map page (1-word names) at 0x4000: cell (cx, cy) colour (cx mod 2) + 2 (cy mod 2)")
    t.words(0x25F00000, [0x0000, 0x001F, 0x03E0, 0x7C00, 0x7FFF], "colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white")
    t.words(0x25E30000, ta, "rotation parameter table A at 0x30000")
    if tb: t.words(0x25E30080, tb, "rotation parameter table B at 0x30080")
    t.raw("""        .long   0x25F80038, 1           ; PNCR: RBG0 1-word names
        .word   0x8000
        .align  4
        .long   0x25F80050, 16          ; maps: every plane of parameters A and B on page 2
        .word   0x0202, 0x0202, 0x0202, 0x0202, 0x0202, 0x0202, 0x0202, 0x0202
        .word   0x0202, 0x0202, 0x0202, 0x0202, 0x0202, 0x0202, 0x0202, 0x0202
        .long   0x25F800BC, 2           ; RPTA: rotation parameter tables at 0x30000
        .word   0x0001, 0x8000
        .long   0x25F800FC, 1           ; PRIR: RBG0 priority 2
        .word   0x0002
        .align  4""" + extra_regs + """
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4""")

def col(x, y): return COL[(x // 8) % 2 + 2 * ((y // 8) % 2)]

if which == "rot_rotate":
    # matrix (A B / D E) = (0 -1 / 1 0): X = Mx - y, Y = x + My
    def at(x, y): return col(300 - y, x)
    pts = [(0, 0), (0, 4), (0, 5), (8, 0), (7, 0), (100, 100), (100, 101), (319, 223), (319, 0)]
    t.head("""; TEST RBG0 turned a quarter turn: rotation matrix (A B / D E) = (0 -1 / 1 0), Mx = 300,
; so screen dot (x, y) shows map dot (300 - y, x). Map: cell (cx, cy) shows colour
; (cx mod 2) + 2 (cy mod 2): red, green, blue, white.
; VDP2""", [(x, y, at(x, y)) for x, y in pts])
    common("""
        .long   0x25F80020, 1           ; BGON: RBG0
        .word   0x0010
        .align  4""", table(m=(0, -1, 0, 1, 0, 0), mx=300))
elif which == "rot_coef_lines":
    # coefficient table, 2 words a line, mode 0 (kx and ky): 1.0 above line 112, 2.0 from it,
    # top bit set (transparent) on lines 200-209
    def k(v): return 2 if v >= 112 else 1
    def at(x, y):
        if 200 <= y <= 209: return K
        return col(k(y) * x, k(y) * y)
    pts = [(8, 0), (0, 8), (7, 111), (4, 112), (3, 112), (0, 115), (0, 116), (0, 200), (319, 209), (0, 210), (319, 223)]
    t.head("""; TEST RBG0 with a coefficient table read once a line (2-word data, mode 0: the data is kx
; and ky): 1.0 on lines 0-111, 2.0 from line 112 (map dot (2x, 2y)), and the top bit set on
; lines 200-209, which makes those lines transparent (black back screen).
; Map: cell (cx, cy) shows colour (cx mod 2) + 2 (cy mod 2): red, green, blue, white.
; VDP2""", [(x, y, at(x, y)) for x, y in pts])
    co = []
    for v in range(224):
        val = int(k(v) * 65536)
        if 200 <= v <= 209: val |= 0x80000000
        co += w32(val)
    t.words(0x25E40000, co, "coefficient table at 0x40000: one 2-word entry a line")
    common("""
        .long   0x25F80020, 1           ; BGON: RBG0
        .word   0x0010
        .align  4
        .long   0x25F800B4, 2           ; KTCTL: parameter A uses a coefficient table, 2 words, mode 0
        .word   0x0001, 0x0001          ; KTAOF: parameter A offset 1 (x 0x40000)
        .align  4""", table(kast=0, dkast=1, dkax=0))
elif which == "rot_over_window":
    def at(x, y):
        if x < 160:                      # parameter B: X = x - 16, Y = y, screen-over character outside
            X = x - 16
            return W if X < 0 else col(X, y)
        X, Y = x - 40, y - 20            # parameter A: transparent outside the map
        return K if (X < 0 or Y < 0) else col(X, Y)
    pts = [(0, 0), (15, 100), (16, 0), (24, 0), (16, 8), (159, 223), (160, 0), (160, 19), (160, 20), (168, 20), (160, 28), (319, 223)]
    t.head("""; TEST RBG0 switching rotation parameters by window (RPMD 3) and two screen-over modes.
; The rotation parameter window is W0 (x 0-159): parameter B there, A elsewhere.
; Parameter B: Mx = -16, so x < 16 is left of the map: screen-over mode 1 shows the
; screen-over pattern name there (character 4, white).
; Parameter A: Mx = -40, My = -20: screen-over mode 2, transparent outside the map.
; Map: cell (cx, cy) shows colour (cx mod 2) + 2 (cy mod 2): red, green, blue, white.
; VDP2""", [(x, y, at(x, y)) for x, y in pts])
    common("""
        .long   0x25F80020, 1           ; BGON: RBG0
        .word   0x0010
        .align  4
        .long   0x25F8003A, 1           ; PLSZ: parameter A screen over 2, parameter B screen over 1
        .word   0x4800
        .align  4
        .long   0x25F800B0, 1           ; RPMD: 3, switch by the rotation parameter window
        .word   0x0003
        .align  4
        .long   0x25F800B8, 2           ; OVPNRA (unused), OVPNRB: character 4
        .word   0x0000, 0x0004
        .long   0x25F800C0, 4           ; W0: x 0-159 (x2), y 0-223
        .word   0, 0, 318, 223
        .long   0x25F800D6, 1           ; WCTLD: rotation parameter window = inside W0
        .word   0x0002
        .align  4""", table(mx=-40, my=-20), table(mx=-16))
elif which == "rot_rbg1":
    def at(x, y):
        if x < 80: return col(x, y)                 # RBG0, priority 2, cells cx < 10 only
        return col(x // 2, y // 2)                  # RBG1: parameter B, kx = ky = 0.5
    pts = [(0, 0), (79, 0), (8, 0), (80, 0), (95, 0), (96, 0), (80, 15), (80, 16), (319, 223)]
    t.head("""; TEST RBG0 and RBG1 together. RBG0 (parameter A, priority 2) has cells only in its first 10
; columns, so x 0-79 shows RBG0; the rest shows RBG1 (priority 1, NBG0's registers, parameter B)
; at twice the size (kx = ky = 0.5: map dot (x/2, y/2)). NBG1 is turned on too, but with RBG1
; shown no normal screen can be.
; Map: cell (cx, cy) shows colour (cx mod 2) + 2 (cy mod 2): red, green, blue, white.
; VDP2""", [(x, y, at(x, y)) for x, y in pts])
    t.raw(open(S + "/solid.txt").read())
    m0 = [(1 + (cx % 2) + 2 * (cy % 2)) if cx < 10 else 0 for cy in range(64) for cx in range(64)]
    t.words(0x25E08000, m0, "RBG0's page at 0x8000: cells only in columns 0-9")
    t.fill(0x25E0A000, 4096, 0x0004, "NBG1's page at 0xA000: white everywhere (must not show)")
    common("""
        .long   0x25F80020, 1           ; BGON: RBG0, RBG1, NBG1
        .word   0x0032
        .align  4
        .long   0x25F80030, 2           ; PNCN0 (for RBG1), PNCN1: 1-word names
        .word   0x8000, 0x8000
        .long   0x25F80044, 2           ; NBG1 map: page 5
        .word   0x0505, 0x0505
        .long   0x25F80050, 8           ; parameter A planes: page 4 (RBG0's own)
        .word   0x0404, 0x0404, 0x0404, 0x0404, 0x0404, 0x0404, 0x0404, 0x0404
        .long   0x25F800F8, 1           ; PRINA: NBG0/RBG1 1, NBG1 3
        .word   0x0301
        .align  4""", table(), table(kx=0.5, ky=0.5))
elif which == "rot_coef_switch":
    def at(x, y):
        if 100 <= x <= 199: return col(x + 1000, y)   # parameter B: Mx = 1000
        return col(x, y)
    pts = [(0, 0), (99, 0), (100, 0), (103, 0), (104, 0), (199, 8), (200, 8), (319, 223)]
    t.head("""; TEST RBG0 switching rotation parameters by coefficient data (RPMD 2): parameter A reads a
; 1-word coefficient a dot (mode 1, kx = 1.0); its top bit is set for x 100-199, where
; parameter B (Mx = 1000) is shown instead.
; Map: cell (cx, cy) shows colour (cx mod 2) + 2 (cy mod 2): red, green, blue, white.
; VDP2""", [(x, y, at(x, y)) for x, y in pts])
    co = [(0x8000 if 100 <= x <= 199 else 0) | 0x0400 for x in range(320)]
    t.words(0x25E20000, co, "coefficient table at 0x20000: one 1-word entry a dot (1.0, top bit for x 100-199)")
    common("""
        .long   0x25F80020, 1           ; BGON: RBG0
        .word   0x0010
        .align  4
        .long   0x25F800B0, 1           ; RPMD: 2, switch by parameter A's coefficient data
        .word   0x0002
        .align  4
        .long   0x25F800B4, 2           ; KTCTL: A uses a coefficient table, 1 word, mode 1 (kx)
        .word   0x0007, 0x0001          ; KTAOF: A offset 1 (x 0x20000)
        .align  4""", table(kast=0, dkast=0, dkax=1), table(mx=1000))
elif which == "rot_bitmap":
    def bm(X, Y): return COL[(Y // 64) % 4]
    def at(x, y):
        if x < 160:                      # parameter B: X = x - 32, Y = y + 400, 512 x 512 area
            X, Y = x - 32, y + 400
            return K if (X < 0 or Y >= 512) else bm(X, Y)
        return bm((x + 300) % 512, (y + 400) % 512)    # parameter A: X = x + 300, Y = y + 400, repeat
    pts = [(0, 0), (31, 0), (32, 0), (32, 47), (32, 48), (159, 111), (32, 112), (159, 223),
           (160, 0), (160, 111), (160, 112), (319, 175), (319, 176), (319, 223)]
    t.head("""; TEST RBG0 as a 512x512 bitmap of 16 colours at VRAM 0x40000 (map offset 2): bitmap line Y
; shows colour 1 + (Y/64) mod 4: red, green, blue, white.
; The rotation parameter window is W0 (x 0-159): parameter B there, A elsewhere.
; Parameter B: Mx = -32, My = 400, screen-over mode 3: only the 512x512 area shows, so
; x < 32 and lines from 112 (Y >= 512) are transparent (black back screen).
; Parameter A: Mx = 300, My = 400, screen-over mode 0: the bitmap repeats, so line 112
; shows bitmap line 0 again.
; VDP2""", [(x, y, at(x, y)) for x, y in pts])
    for band in range(8):
        c = 1 + band % 4
        t.fill(0x25E40000 + band * 64 * 256, 64 * 128, c * 0x1111, "bitmap lines %d-%d: colour %d" % (band * 64, band * 64 + 63, c))
    common("""
        .long   0x25F80020, 1           ; BGON: RBG0
        .word   0x0010
        .align  4
        .long   0x25F8002A, 1           ; CHCTLB: RBG0 16 colours, bitmap 512x512
        .word   0x0600
        .align  4
        .long   0x25F8003A, 1           ; PLSZ: parameter A screen over 0, parameter B screen over 3
        .word   0xC000
        .align  4
        .long   0x25F8003E, 1           ; MPOFR: parameters A and B map offset 2 (bitmap at 0x40000)
        .word   0x0022
        .align  4
        .long   0x25F800B0, 1           ; RPMD: 3, switch by the rotation parameter window
        .word   0x0003
        .align  4
        .long   0x25F800C0, 4           ; W0: x 0-159 (x2), y 0-223
        .word   0, 0, 318, 223
        .long   0x25F800D6, 1           ; WCTLD: rotation parameter window = inside W0
        .word   0x0002
        .align  4""", table(mx=300, my=400), table(mx=-32, my=400))
else:
    raise SystemExit("unknown test " + which)
t.end()
