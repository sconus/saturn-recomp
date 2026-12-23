# Writes the VDP1 picture tests (tests/vdp1/*.s). Run make.sh.
#
# Each test is a table of 16-bit writes (colour RAM, VDP2 registers, VDP1
# command tables and textures, VDP1 registers, PTMR last), done by the
# loader below; the master then waits for N V-blank IN edges (TVSTAT)
# and sleeps with interrupts masked, and the harness renders the screen.
# With PTMR = 1 in a one-cycle field the drawing goes into framebuffer 0
# and is shown from the first field change: two edges.
#
# The PIXEL lines are worked out by hand from the VDP1 and VDP2 manuals
# and the drawing rules of plans/07-vdp1.md, never from the renderer.
import sys

VRAM1 = 0x25C00000
VDP1R = 0x25D00000
VRAM2 = 0x25E00000
CRAM = 0x25F00000
VDP2R = 0x25F80000

LOADER = """;
; Loader: a table of entries written with 16-bit writes
;   .long DEST, COUNT  then COUNT words, padded to 4 bytes   (copy)
;   .long DEST+1, COUNT, VALUE                              (fill)
;   .long 0                                                  (end)
; then the master waits for NWAIT V-blank IN edges and sleeps with
; interrupts masked.
        .base   0x06004000
start:  mova    table,r0
        mov     r0,r1
next:   mov.l   @r1+,r2
        tst     r2,r2
        bt      done
        mov.l   @r1+,r3
        mov     r2,r0
        tst     #1,r0
        bf      fill
copy:   mov.w   @r1+,r0
        mov.w   r0,@r2
        dt      r3
        bf/s    copy
        add     #2,r2
        add     #3,r1
        mov     #-4,r0
        and     r0,r1
        bra     next
        nop
fill:   add     #-1,r2
        mov.l   @r1+,r0
fl:     mov.w   r0,@r2
        dt      r3
        bf/s    fl
        add     #2,r2
        bra     next
        nop"""

WAIT = """done:   mov.l   nwait,r2
        mov.l   p_tvstat,r1
w0:     mov.w   @r1,r0
        tst     #8,r0           ; VBLANK
        bf      w0
w1:     mov.w   @r1,r0
        tst     #8,r0
        bt      w1
        dt      r2
        bf      w0
        sleep
        .align  4
p_tvstat: .long 0x25F80004
nwait:  .long   %d"""


class T:
    def __init__(s, name, desc):
        s.name, s.desc = name, desc
        s.notes, s.pixels, s.expects, s.entries = [], [], [], []
        s.rows = []
        s.nwait = 2
        s.done = None

    def note(s, text, pixels=()):
        s.notes.append((text, list(pixels)))

    def copy(s, dest, ws, comment):
        s.rows.append("        .long   0x%08X, %d          ; %s" % (dest, len(ws), comment))
        for i in range(0, len(ws), 8):
            s.rows.append("        .word   " + ", ".join("0x%04X" % (w & 0xFFFF) for w in ws[i:i + 8]))
        s.rows.append("        .align  4")

    def fill(s, dest, n, v, comment):
        s.rows.append("        .long   0x%08X, %d, 0x%04X     ; %s" % (dest | 1, n, v & 0xFFFF, comment))

    def reg2(s, off, v, comment):
        s.copy(VDP2R + off, [v], comment)

    def cram(s, entry, v, comment):
        s.copy(CRAM + 2 * entry, [v], comment)

    def text(s):
        out = ["; TEST " + s.desc, "; VDP2"]
        for e in s.entries: out.append("; ENTRY " + e)
        for e in s.expects: out.append("; EXPECT " + e)
        for text, px in s.notes:
            out.append("; " + text)
            px = ["%d,%d=%s" % t for t in px]
            for i in range(0, len(px), 6): out.append("; PIXEL " + " ".join(px[i:i + 6]))
        out.append(LOADER)
        if s.done: out.append(s.done)
        else: out.append(WAIT % s.nwait)
        out.append("        .align  4")
        out.append("table:")
        out.extend(s.rows)
        out.append("        .long   0")
        return "\n".join(out) + "\n"


def ctrl(comm, jp=0, zp=0, dir=0, end=False):
    return (0x8000 if end else 0) | (jp << 12) | (zp << 8) | (dir << 4) | comm

def pmod(mon=0, hss=0, clip=0, cmod=0, mesh=0, ecd=0, spd=0, cm=0, cc=0):
    return (mon << 15) | (hss << 12) | (clip << 10) | (cmod << 9) | (mesh << 8) | (ecd << 7) | (spd << 6) | (cm << 3) | cc

def table(c, link=0, pm=0, colr=0, srca=0, size=0, pts=((0, 0),) * 4, grda=0):
    w = [c, link, pm, colr, srca, size]
    pts = list(pts) + [(0, 0)] * (4 - len(pts))
    for x, y in pts: w += [x & 0xFFFF, y & 0xFFFF]
    w += [grda, 0]
    return w

def sysclip(x, y): return table(ctrl(9), pts=((0, 0), (0, 0), (x, y)))
def userclip(x1, y1, x2, y2): return table(ctrl(8), pts=((x1, y1), (0, 0), (x2, y2)))
def local(x, y): return table(ctrl(10), pts=((x, y),))
def END(): return table(ctrl(0, end=True))
def rect(x0, y0, x1, y1): return ((x0, y0), (x1, y0), (x1, y1), (x0, y1))
def polygon(colr, pts, pm=0, jp=0, link=0, grda=0): return table(ctrl(4, jp=jp), link=link, pm=pm, colr=colr, pts=pts, grda=grda)
def size(w, h): return ((w // 8) << 8) | h
def rgb(r, g, b): return (b << 10) | (g << 5) | r          # 5-bit channels
def px(r, g, b): return "%02X%02X%02X" % (r << 3, g << 3, b << 3)
def red(k): return "%02X0000" % (k << 3)

def nibbles(dots):   # 4-bit dots -> words
    b = []
    for i in range(0, len(dots), 2): b.append((dots[i] << 4) | dots[i + 1])
    return bytes_to_words(b)

def bytes_to_words(b):
    return [(b[i] << 8) | b[i + 1] for i in range(0, len(b), 2)]


def common(t, spctl=0x0020, tvmd=0x8000, clip=(319, 223)):
    """VDP2 shows the sprite layer at priority 6 from every register."""
    t.reg2(0x0E0, spctl, "SPCTL")
    t.copy(VDP2R + 0x0F0, [0x0606] * 4, "PRISA-PRISD: every sprite register at priority 6")
    t.reg2(0x000, tvmd, "TVMD: display on")
    return sysclip(*clip)

def vdp1_go(t, cmds, tvmr=0, fbcr=0, ptmr=1, ew=None):
    t.copy(VRAM1, cmds, "command tables from VDP1 VRAM 0")
    t.copy(VDP1R, [tvmr, fbcr], "TVMR, FBCR")
    if ew: t.copy(VDP1R + 6, list(ew), "EWDR, EWLR, EWRR")
    t.copy(VDP1R + 4, [ptmr], "PTMR: start drawing")

def nbg0(t, pri=4):
    """NBG0: 16-colour cells, every dot of character 1 = colour RAM 1 (blue), rows 0-31 only."""
    t.fill(VRAM2 + 0x20, 16, 0x1111, "character 1: every dot 1")
    t.fill(VRAM2 + 0x4000, 256, 0x0001, "NBG0 page at 0x4000: cell rows 0-3")
    t.cram(1, rgb(0, 0, 31), "colour RAM 1: blue")
    t.reg2(0x020, 0x0001, "BGON: NBG0")
    t.reg2(0x030, 0x8000, "PNCN0: 1-word names")
    t.copy(VDP2R + 0x040, [0x0202, 0x0202], "NBG0 map: page 2")
    t.copy(VDP2R + 0x078, [1, 0, 1, 0], "NBG0 increments 1.0")
    t.reg2(0x0F8, pri, "PRINA: NBG0 priority")

def back_white(t):
    t.copy(VRAM2 + 0x10000, [0x7FFF], "back screen colour: white")
    t.copy(VDP2R + 0x0AC, [0x0000, 0x8000], "BKTA: 0x10000")

TESTS = {}
def test(f): TESTS[f.__name__] = f; return f


@test
def colour_modes():
    t = T("colour_modes", "VDP1 colour modes 0-5 (16-colour bank, lookup table, 64/128/256-colour banks with the bank bits masked, RGB) on the sprite layer, type 0 mixed")
    cmds = common(t)
    tex = {0x1000: nibbles([0, 3, 3, 3, 3, 3, 3, 3] * 8),
           0x1100: nibbles([5] * 32 + [6] * 32),
           0x1200: bytes_to_words([0xC7] * 64),
           0x1240: bytes_to_words([0x85] * 64),
           0x1280: bytes_to_words([0x9A] * 64),
           0x1300: [0x8000 | rgb(16, 16, 16)] * 64}
    lut = [0] * 16; lut[5] = 0x0050; lut[6] = 0x8000 | rgb(0, 0, 31)
    sprites = [(0, 0x0040, 0x1000), (16, 0x0300, 0x1100), (32, 0x0180, 0x1200),
               (48, 0x0200, 0x1240), (64, 0x0300, 0x1280), (80, 0, 0x1300)]
    for cm, (x, colr, src) in enumerate(sprites):
        cmds += table(ctrl(0), pm=pmod(cm=cm), colr=colr, srca=src // 8, size=size(8, 8), pts=((x, 0),))
    cmds += END()
    for a, w in sorted(tex.items()): t.copy(VRAM1 + a, w, "texture at 0x%X" % a)
    t.copy(VRAM1 + 0x1800, lut, "lookup table at COLR 0x300 x 8")
    for e, c, n in [(0x43, rgb(31, 0, 0), "red"), (0x50, rgb(0, 31, 0), "green"), (0x187, rgb(31, 31, 0), "yellow"),
                    (0x205, rgb(0, 31, 31), "cyan"), (0x39A, rgb(31, 0, 31), "magenta")]:
        t.cram(e, c, "colour RAM 0x%X: %s" % (e, n))
    vdp1_go(t, cmds)
    t.note("mode 0 at x 0: bank 0x40 + dot 3 = 0x43 red; column 0 is dot 0, transparent",
           [(0, 0, "000000"), (0, 7, "000000"), (1, 0, "F80000"), (7, 7, "F80000"), (8, 0, "000000")])
    t.note("mode 1 at x 16: lookup table entry 5 = palette 0x50 green (rows 0-3), entry 6 = RGB blue (rows 4-7)",
           [(16, 0, "00F800"), (23, 3, "00F800"), (16, 4, "0000F8"), (23, 7, "0000F8")])
    t.note("64 colours: 0x180 | (0xC7 & 0x3F) = 0x187 yellow; 128: 0x200 | (0x85 & 0x7F) = 0x205 cyan; 256: 0x300 | 0x9A magenta",
           [(32, 0, "F8F800"), (39, 7, "F8F800"), (48, 0, "00F8F8"), (55, 7, "00F8F8"), (64, 0, "F800F8"), (71, 7, "F800F8")])
    t.note("RGB at x 80: 0xC210 is grey 16, 16, 16",
           [(80, 0, "808080"), (87, 7, "808080"), (88, 0, "000000"), (40, 8, "000000")])
    return t


@test
def flips_ends():
    t = T("flips_ends", "VDP1 texture reading: horizontal and vertical flip, transparent dot 0 and SPD, end codes (the second one ends the line, counted once per texture dot when scaled up), ECD")
    cmds = common(t)
    rowA = nibbles([1, 2, 3, 4, 5, 6, 7, 8])
    rowC = nibbles([1, 0, 3, 0, 5, 0, 7, 0])
    rowE = nibbles([1, 15, 2, 3, 15, 4, 5, 6])
    rowG = nibbles([1] * 8 + [2] * 8)
    pad = [0, 0]      # each texture starts on 8 bytes
    t.copy(VRAM1 + 0x1000, rowA + pad + rowC + pad + rowE + pad + rowG, "textures: A 0x1000, C 0x1008, E 0x1010, G 0x1018 (8 x 2)")
    def spr(x, y, src, h=1, dir=0, pm=0):
        return table(ctrl(0, dir=dir), pm=pm, colr=0x0010, srca=src // 8, size=size(8, h), pts=((x, y),))
    cmds += spr(0, 0, 0x1000)
    cmds += spr(0, 2, 0x1000, dir=1)
    cmds += spr(0, 4, 0x1008)
    cmds += spr(0, 6, 0x1008, pm=pmod(spd=1))
    cmds += spr(0, 8, 0x1010)
    cmds += spr(0, 10, 0x1010, pm=pmod(ecd=1))
    cmds += spr(0, 12, 0x1018, h=2, dir=2)
    cmds += table(ctrl(1), colr=0x0010, srca=0x1010 // 8, size=size(8, 1), pts=((0, 16), (0, 0), (15, 16)))
    cmds += END()
    t.cram(0x10, rgb(31, 31, 31), "colour RAM 0x10: white")
    t.copy(CRAM + 2 * 0x11, [k for k in range(1, 16)], "colour RAM 0x11-0x1F: red = k")
    vdp1_go(t, cmds)
    t.note("A: dots 1-8; B: the same flipped horizontally",
           [(0, 0, red(1)), (7, 0, red(8)), (0, 2, red(8)), (7, 2, red(1)), (8, 0, "000000")])
    t.note("C: 1 0 3 0 5 0 7 0, dot 0 transparent; D: with SPD dot 0 is drawn (0x10 white)",
           [(0, 4, red(1)), (1, 4, "000000"), (2, 4, red(3)), (7, 4, "000000"), (1, 6, "F8F8F8"), (2, 6, red(3))])
    t.note("E: 1 F 2 3 F 4 5 6, the first end code is skipped, the second ends the line; F: ECD draws F",
           [(0, 8, red(1)), (1, 8, "000000"), (2, 8, red(2)), (3, 8, red(3)), (4, 8, "000000"), (7, 8, "000000"),
            (1, 10, red(15)), (4, 10, red(15)), (7, 10, red(6))])
    t.note("G: rows 1 and 2 flipped vertically",
           [(0, 12, red(2)), (7, 12, red(2)), (0, 13, red(1))])
    t.note("E scaled to 16 dots: each texture dot twice; the doubled F counts once, the next F ends the line",
           [(0, 16, red(1)), (1, 16, red(1)), (2, 16, "000000"), (3, 16, "000000"), (4, 16, red(2)), (7, 16, red(3)), (8, 16, "000000")])
    return t


@test
def scaled():
    t = T("scaled", "VDP1 scaled sprites: two corners (enlarged, and mirrored when C is left of A), zoom points centre, lower right and upper left")
    cmds = common(t)
    t.copy(VRAM1 + 0x1000, nibbles([1, 2, 3, 4, 5, 6, 7, 8] * 8), "texture 8 x 8: column u has dot u + 1")
    t.copy(CRAM + 2 * 0x11, [k for k in range(1, 16)], "colour RAM 0x11-0x1F: red = k")
    def sc(zp, a, b, c=(0, 0)):
        return table(ctrl(1, zp=zp), colr=0x0010, srca=0x200, size=size(8, 8), pts=(a, b, c))
    cmds += sc(0, (0, 0), (0, 0), (15, 15))
    cmds += sc(0xA, (50, 50), (10, 6))
    cmds += sc(0, (100, 0), (0, 0), (93, 7))
    cmds += sc(0xF, (150, 40), (7, 3))
    cmds += sc(0x5, (200, 10), (3, 1))
    cmds += sc(0xA, (250, 50), (7, 3))
    cmds += END()
    vdp1_go(t, cmds)
    t.note("two corners (0,0)-(15,15): 16 dots read u = j * 8 / 16",
           [(0, 0, red(1)), (1, 0, red(1)), (2, 0, red(2)), (14, 15, red(8)), (15, 15, red(8)), (16, 0, "000000"), (0, 16, "000000")])
    t.note("zoom point centre (50,50), width 10, height 6: x 45-55, y 47-53; u = j * 8 / 11",
           [(44, 50, "000000"), (45, 50, red(1)), (46, 50, red(1)), (47, 50, red(2)), (48, 50, red(3)), (49, 50, red(3)),
            (50, 50, red(4)), (53, 50, red(6)), (54, 50, red(7)), (55, 50, red(8)), (56, 50, "000000"),
            (45, 47, red(1)), (45, 46, "000000"), (45, 53, red(1)), (45, 54, "000000")])
    t.note("two corners (100,0)-(93,7): drawn from x 100 down to 93, mirrored",
           [(100, 0, red(1)), (93, 0, red(8)), (99, 3, red(2)), (101, 0, "000000"), (92, 0, "000000")])
    t.note("zoom point lower right (150,40), width 7, height 3: x 143-150, y 37-40",
           [(143, 37, red(1)), (150, 40, red(8)), (142, 40, "000000"), (150, 36, "000000"), (151, 40, "000000")])
    t.note("zoom point upper left (200,10), width 3, height 1: x 200-203 read u = 0, 2, 4, 6",
           [(200, 10, red(1)), (201, 10, red(3)), (203, 11, red(7)), (204, 10, "000000"), (200, 12, "000000")])
    t.note("zoom point centre (250,50), odd width 7 and height 3: x 247-254 (the extra dot right), y 49-52 (below)",
           [(246, 50, "000000"), (247, 50, red(1)), (254, 50, red(8)), (255, 50, "000000"), (247, 48, "000000"),
            (247, 49, red(1)), (247, 52, red(1)), (247, 53, "000000")])
    return t


@test
def distorted():
    t = T("distorted", "VDP1 distorted sprites (a quarter turn, a triangle with C = D) and a diamond polygon whose diagonal lines get the extra dots that close the holes")
    cmds = common(t)
    t.copy(VRAM1 + 0x1000, nibbles([1, 2, 3, 4, 5, 6, 7, 8] * 4 + [8, 9, 10, 11, 12, 13, 14, 15] * 4),
           "texture 8 x 8: rows 0-3 dot u + 1, rows 4-7 dot u + 8")
    t.copy(CRAM + 2 * 0x11, [k for k in range(1, 16)], "colour RAM 0x11-0x1F: red = k")
    pm = pmod(ecd=1)
    cmds += table(ctrl(2), pm=pm, colr=0x10, srca=0x200, size=size(8, 8), pts=((7, 0), (7, 7), (0, 7), (0, 0)))
    cmds += table(ctrl(2), pm=pm, colr=0x10, srca=0x200, size=size(8, 8), pts=((20, 0), (27, 0), (20, 7), (20, 7)))
    cmds += polygon(0x8000 | rgb(0, 31, 0), ((70, 0), (77, 7), (70, 14), (63, 7)))
    cmds += END()
    vdp1_go(t, cmds)
    t.note("quarter turn A(7,0) B(7,7) C(0,7) D(0,0): dot (x, y) shows texture row 7 - x, column y",
           [(7, 0, red(1)), (7, 7, red(8)), (0, 0, red(8)), (0, 7, red(15)), (3, 5, red(13)), (4, 5, red(6))])
    t.note("triangle A(20,0) B(27,0) C = D (20,7): line i runs x 20 to 27 - i reading u = j * 8 / (8 - i), row i",
           [(27, 0, red(8)), (20, 4, red(8)), (21, 4, red(10)), (23, 4, red(14)), (24, 4, "000000"), (20, 7, red(8)), (21, 7, "000000")])
    t.note("diamond (70,0) (77,7) (70,14) (63,7): (70,1), (70,7) and (71,0) come only from the extra dots",
           [(70, 0, "00F800"), (70, 1, "00F800"), (71, 0, "00F800"), (69, 0, "000000"), (70, 7, "00F800"), (77, 7, "00F800"),
            (77, 6, "00F800"), (78, 7, "000000"), (63, 7, "00F800"), (62, 7, "000000"), (70, 14, "00F800"), (70, 15, "000000"),
            (64, 6, "00F800")])
    return t


@test
def lines():
    t = T("lines", "VDP1 lines (rounding halves away from zero in both directions), a polyline, a Gouraud line and a mesh polygon")
    cmds = common(t)
    W = 0x8000 | rgb(31, 31, 31)
    cmds += table(ctrl(6), colr=W, pts=((0, 0), (10, 4)))
    cmds += table(ctrl(6), colr=W, pts=((0, 10), (4, 12)))
    cmds += table(ctrl(6), colr=W, pts=((20, 12), (16, 10)))
    cmds += table(ctrl(5), colr=0x8000 | rgb(31, 0, 0), pts=((30, 0), (40, 0), (40, 10), (30, 10)))
    cmds += polygon(0x8000 | rgb(0, 31, 0), rect(50, 0, 57, 7), pm=pmod(mesh=1))
    cmds += table(ctrl(6), pm=pmod(cc=4), colr=0x8000 | rgb(16, 0, 0), pts=((0, 20), (8, 20)), grda=0x300)
    cmds += END()
    t.copy(VRAM1 + 0x1800, [rgb(16, 16, 16), rgb(24, 16, 16)], "Gouraud table at 0x1800: red 16 to 24")
    vdp1_go(t, cmds)
    w = "F8F8F8"
    t.note("line (0,0)-(10,4): y = round(4j / 10), one dot per step",
           [(0, 0, w), (2, 1, w), (2, 0, "000000"), (5, 2, w), (8, 3, w), (8, 4, "000000"), (9, 4, w), (10, 4, w), (11, 4, "000000")])
    t.note("line (0,10)-(4,12): y 10.5 and 11.5 round up; line (20,12)-(16,10): 11.5 and 10.5 round down",
           [(1, 11, w), (1, 10, "000000"), (3, 12, w), (3, 11, "000000"),
            (19, 11, w), (19, 12, "000000"), (17, 10, w), (17, 11, "000000"), (16, 10, w)])
    t.note("polyline (30,0) (40,0) (40,10) (30,10): the outline only",
           [(35, 0, "F80000"), (40, 5, "F80000"), (35, 10, "F80000"), (30, 5, "F80000"), (35, 5, "000000")])
    t.note("mesh: only dots with x + y even",
           [(50, 0, "00F800"), (51, 0, "000000"), (51, 1, "00F800"), (57, 7, "00F800"), (56, 7, "000000")])
    t.note("Gouraud line: red 16 + (16 + j) - 16",
           [(0, 20, "800000"), (3, 20, "980000"), (8, 20, "C00000"), (9, 20, "000000")])
    return t


@test
def gouraud():
    t = T("gouraud", "VDP1 Gouraud shading of polygons: across, down, and the clamp of each channel at 0 and 31")
    cmds = common(t)
    G = 0x8000 | rgb(16, 16, 16)
    cmds += polygon(G, rect(0, 0, 15, 15), pm=pmod(cc=4), grda=0x300)
    cmds += polygon(G, rect(20, 0, 27, 7), pm=pmod(cc=4), grda=0x301)
    cmds += polygon(0x8000 | rgb(31, 0, 20), rect(40, 0, 43, 3), pm=pmod(cc=4), grda=0x302)
    cmds += END()
    lo, hi = rgb(0, 16, 16), rgb(31, 16, 16)
    t.copy(VRAM1 + 0x1800, [lo, hi, hi, lo, lo, lo, hi, hi] + [rgb(31, 0, 20)] * 4, "Gouraud tables at 0x1800, 0x1808, 0x1810")
    vdp1_go(t, cmds)
    t.note("across: red = round(31 j / 15), green and blue 16 + 16 - 16",
           [(0, 0, "008080"), (7, 5, "708080"), (8, 9, "888080"), (15, 0, "F88080"), (15, 15, "F88080")])
    t.note("down: red = round(31 i / 7)",
           [(27, 0, "008080"), (20, 3, "688080"), (27, 4, "908080"), (20, 7, "F88080")])
    t.note("clamp: red 31 + 31 - 16 stays 31, green 0 + 0 - 16 stays 0, blue 20 + 20 - 16 = 24",
           [(40, 0, "F800C0"), (43, 3, "F800C0"), (44, 3, "000000")])
    return t


@test
def colorcalc():
    t = T("colorcalc", "VDP1 colour calculation: shadow, half luminance, half transparency (over RGB dots only), MSB on, Gouraud with half luminance and with half transparency")
    cmds = common(t)
    W, R = 0x8000 | rgb(31, 31, 31), 0x8000 | rgb(31, 0, 0)
    cmds += polygon(W, rect(0, 0, 23, 7))
    cmds += polygon(R, rect(0, 0, 7, 7), pm=pmod(cc=1))
    cmds += polygon(R, rect(8, 0, 15, 7), pm=pmod(cc=2))
    cmds += polygon(R, rect(16, 0, 23, 7), pm=pmod(cc=3))
    cmds += polygon(0x0005, rect(24, 0, 47, 7))
    cmds += polygon(R, rect(24, 0, 31, 7), pm=pmod(cc=3))
    cmds += polygon(R, rect(32, 0, 39, 7), pm=pmod(cc=1))
    cmds += polygon(R, rect(40, 0, 47, 7), pm=pmod(mon=1))
    cmds += polygon(0x8000 | rgb(20, 20, 20), rect(48, 0, 55, 7), pm=pmod(cc=6), grda=0x300)
    cmds += polygon(W, rect(56, 0, 63, 7))
    cmds += polygon(R, rect(56, 0, 63, 7), pm=pmod(cc=7), grda=0x301)
    cmds += polygon(R, rect(64, 0, 71, 7), pm=pmod(cc=1))
    cmds += END()
    t.copy(VRAM1 + 0x1800, [rgb(20, 20, 20)] * 4 + [rgb(16, 16, 16)] * 4, "Gouraud tables: 20s, then 16s (no change)")
    t.cram(5, rgb(0, 0, 31), "colour RAM 5: blue")
    vdp1_go(t, cmds)
    t.note("over white: shadow halves the framebuffer; half luminance halves red; half transparency averages red and white",
           [(0, 0, "787878"), (7, 7, "787878"), (8, 0, "780000"), (15, 7, "780000"), (16, 0, "F87878"), (23, 7, "F87878")])
    t.note("over palette dot 5 (blue): half transparency replaces, shadow leaves it, MSB on makes it RGB 0x8005",
           [(24, 0, "F80000"), (32, 0, "0000F8"), (39, 7, "0000F8"), (40, 0, "280000"), (47, 7, "280000")])
    t.note("Gouraud 20 + 20 - 16 = 24 then halved; Gouraud 16 (no change) with half transparency over white; shadow over nothing",
           [(48, 0, "606060"), (55, 7, "606060"), (56, 0, "F87878"), (63, 7, "F87878"), (64, 0, "000000")])
    return t


@test
def clipping():
    t = T("clipping", "VDP1 user clipping inside and outside (edges inclusive), local coordinates, and the system clipping corner")
    cmds = common(t)
    cmds += userclip(10, 10, 19, 19)
    cmds += polygon(0x8000 | rgb(0, 31, 0), rect(5, 5, 24, 24), pm=pmod(clip=1))
    cmds += userclip(35, 10, 44, 19)
    cmds += polygon(0x8000 | rgb(0, 0, 31), rect(30, 5, 49, 24), pm=pmod(clip=1, cmod=1))
    cmds += local(100, 100)
    cmds += polygon(0x8000 | rgb(31, 31, 0), rect(0, 0, 3, 3))
    cmds += local(0, 0)
    cmds += sysclip(99, 59)
    cmds += polygon(0x8000 | rgb(31, 0, 0), rect(90, 50, 109, 69))
    cmds += END()
    vdp1_go(t, cmds)
    t.note("inside (10,10)-(19,19)",
           [(10, 10, "00F800"), (19, 19, "00F800"), (9, 10, "000000"), (10, 9, "000000"), (20, 19, "000000"), (5, 5, "000000")])
    t.note("outside (35,10)-(44,19)",
           [(30, 5, "0000F8"), (34, 10, "0000F8"), (35, 10, "000000"), (44, 19, "000000"), (45, 19, "0000F8"), (40, 20, "0000F8")])
    t.note("local coordinates (100,100) move (0,0)-(3,3)",
           [(100, 100, "F8F800"), (103, 103, "F8F800"), (104, 103, "000000"), (0, 0, "000000")])
    t.note("system clipping (99,59)",
           [(90, 50, "F80000"), (99, 59, "F80000"), (100, 59, "000000"), (99, 60, "000000")])
    return t


@test
def fb_modes():
    t = T("fb_modes", "VDP1 plot trigger 2 in one-cycle mode: every field change erases the shown framebuffer (EWDR over EWLR..EWRR, X in units of 8) and swaps, then the list is drawn again")
    t.nwait = 3
    cmds = common(t)
    cmds += polygon(0x8000 | rgb(0, 31, 0), rect(30, 10, 49, 29))
    cmds += END()
    vdp1_go(t, cmds, ptmr=2, ew=(0x8000 | rgb(31, 0, 0), 0x0000, (5 << 9) | 19))
    t.note("after two changes the shown buffer was erased red over (0,0)-(39,19), then drawn",
           [(0, 0, "F80000"), (39, 0, "F80000"), (40, 0, "000000"), (0, 19, "F80000"), (0, 20, "000000"), (29, 10, "F80000"),
            (30, 10, "00F800"), (39, 19, "00F800"), (49, 29, "00F800"), (50, 29, "000000"), (45, 5, "000000")])
    return t


@test
def hires8():
    t = T("hires8", "VDP1 at 8 bits a dot, 1024 x 256 (TVM 1) shown on a 640-dot screen as sprite type 8: low 8 bits written, colour calculation ignored, priority bit")
    cmds = common(t, spctl=0x0008, tvmd=0x8002, clip=(1023, 255))
    t.copy(VRAM1 + 0x1000, bytes_to_words(([0x05] * 8 + [0x85] * 8) * 8), "texture 16 x 8, 256 colours: 0x05 then 0x85")
    t.copy(VRAM1 + 0x1080, nibbles([3] * 64), "texture 8 x 8, 16 colours: dot 3")
    cmds += table(ctrl(0), pm=pmod(cm=4), colr=0x0000, srca=0x200, size=size(16, 8), pts=((600, 0),))
    cmds += polygon(0x0006, rect(0, 10, 7, 17))
    cmds += polygon(0x0006, rect(20, 10, 27, 17), pm=pmod(cc=2))
    cmds += table(ctrl(0), pm=pmod(cm=0), colr=0x0040, srca=0x210, size=size(8, 8), pts=((630, 20),))
    cmds += END()
    t.copy(VDP2R + 0x0F0, [0x0006], "PRISA: S0 priority 6, S1 0 (not shown)")
    t.cram(5, rgb(31, 0, 0), "colour RAM 5: red")
    t.cram(6, rgb(0, 31, 0), "colour RAM 6: green")
    t.cram(0x43, rgb(0, 0, 31), "colour RAM 0x43: blue")
    vdp1_go(t, cmds, tvmr=1)
    t.note("at x 600: 0x05 (priority bit 0: red), 0x85 (priority bit 1: S1 is 0, not shown)",
           [(600, 0, "F80000"), (607, 7, "F80000"), (608, 0, "000000"), (615, 7, "000000"), (599, 0, "000000")])
    t.note("polygons 0x0006 (half luminance ignored at 8 bits) and a 16-colour sprite: bank 0x40 + 3",
           [(0, 10, "00F800"), (7, 17, "00F800"), (20, 10, "00F800"), (27, 17, "00F800"),
            (630, 20, "0000F8"), (637, 27, "0000F8"), (638, 27, "000000"), (639, 223, "000000")])
    return t


@test
def sprite_mix():
    t = T("sprite_mix", "VDP2 sprite layer type 3 against NBG0 (priority 4): colour RAM offset, priority registers, a tie the sprite wins, priority 0, colour calculation on the colour RAM MSB with ratio register 1 over NBG0 and the back screen, colour offset")
    cmds = common(t, spctl=0x3003)
    nbg0(t)
    t.copy(VDP2R + 0x0F0, [0x0306, 0x0004], "PRISA: S0 6, S1 3; PRISB: S2 4, S3 0")
    t.reg2(0x100, 0x1000, "CCRSA: S1 ratio 16")
    t.reg2(0x0EC, 0x0040, "CCCTL: SPCCEN")
    t.copy(VDP2R + 0x110, [0x0040, 0x0000, 0, 16, 0], "CLOFEN: sprite; CLOFSL: offset A; A = +0, +16, +0")
    t.reg2(0x0E6, 0x0010, "CRAOFB: sprite colour RAM offset 0x100")
    t.cram(0x110, rgb(31, 0, 0), "colour RAM 0x110: red")
    t.cram(0x111, 0x8000 | rgb(31, 0, 0), "colour RAM 0x111: red with the MSB")
    cmds += polygon(0x0010, rect(0, 0, 7, 7))
    cmds += polygon(0x2010, rect(8, 0, 15, 7))
    cmds += polygon(0x4010, rect(16, 0, 23, 7))
    cmds += polygon(0x6010, rect(24, 0, 31, 7))
    cmds += polygon(0x0811, rect(32, 0, 39, 7))
    cmds += polygon(0x0811, rect(40, 40, 47, 47))
    cmds += END()
    vdp1_go(t, cmds)
    t.note("PR 0 (6): red + offset; PR 1 (3): NBG0 blue; PR 2 (4): tie, the sprite; PR 3 (0): not shown",
           [(0, 0, "F81000"), (7, 7, "F81000"), (8, 0, "0000F8"), (16, 0, "F81000"), (24, 0, "0000F8"), (48, 0, "0000F8")])
    t.note("CC 1 (ratio 16), colour RAM MSB 1: red 248 x 15 / 32 = 116, blue 248 x 17 / 32 = 131, then the offset; over the back screen (black)",
           [(32, 0, "741083"), (39, 7, "741083"), (40, 40, "741000"), (48, 40, "000000")])
    return t


@test
def sprite_shadow():
    t = T("sprite_shadow", "VDP2 shadows from sprite type 3: normal shadow over NBG0 and the back screen, sprite shadow (MSB, also made by MSB on), transparent shadow with TPSDSL, a normal shadow below NBG0 does nothing")
    cmds = common(t, spctl=0x0003)
    nbg0(t)
    back_white(t)
    t.copy(VDP2R + 0x0F0, [0x0306], "PRISA: S0 6, S1 3")
    t.reg2(0x0E2, 0x0121, "SDCTL: TPSDSL, BKSDEN, N0SDEN")
    t.cram(0x10, rgb(31, 0, 0), "colour RAM 0x10: red")
    cmds += polygon(0x07FE, rect(0, 0, 7, 7))
    cmds += polygon(0x8010, rect(8, 0, 15, 7))
    cmds += polygon(0x8000, rect(16, 0, 23, 7))
    cmds += polygon(0x0000, rect(24, 0, 31, 7), pm=pmod(mon=1))
    cmds += polygon(0x0010, rect(32, 0, 39, 7))
    cmds += polygon(0x0000, rect(32, 0, 39, 7), pm=pmod(mon=1))
    cmds += polygon(0x27FE, rect(40, 0, 47, 7))
    cmds += polygon(0x07FE, rect(0, 40, 7, 47))
    cmds += polygon(0x0010, rect(8, 40, 15, 47))
    cmds += END()
    vdp1_go(t, cmds)
    t.note("normal shadow 0x07FE halves NBG0; 0x8010 is a sprite shadow (red halved); 0x8000 and MSB on over nothing are transparent shadows",
           [(0, 0, "00007C"), (7, 7, "00007C"), (8, 0, "7C0000"), (16, 0, "00007C"), (24, 0, "00007C"), (31, 7, "00007C")])
    t.note("MSB on over red: sprite shadow; 0x27FE (priority 3) is below NBG0: nothing",
           [(32, 0, "7C0000"), (40, 0, "0000F8"), (48, 0, "0000F8")])
    t.note("normal shadow over the back screen (white); a plain sprite",
           [(0, 40, "7C7C7C"), (8, 40, "F80000"), (48, 40, "F8F8F8")])
    return t


@test
def sprite_window():
    t = T("sprite_window", "VDP2 sprite window (SPWINEN, type 3): MSB dots are inside it and hide NBG0, a window-only dot is transparent, no MSB shadow; window 0 hides part of the sprite layer (WCTLC)")
    cmds = common(t, spctl=0x0013)
    nbg0(t)
    back_white(t)
    t.copy(VDP2R + 0x0F0, [0x0306], "PRISA: S0 6, S1 3")
    t.reg2(0x0D0, 0x0020, "WCTLA: NBG0 hidden inside the sprite window")
    t.reg2(0x0D4, 0x0200, "WCTLC: the sprite layer hidden inside window 0")
    t.copy(VDP2R + 0x0C0, [96, 0, 110, 223], "window 0: x 48-55 (hi-res units), all lines")
    t.cram(0x10, rgb(31, 0, 0), "colour RAM 0x10: red")
    cmds += polygon(0x8000, rect(0, 0, 7, 7))
    cmds += polygon(0x8010, rect(8, 0, 15, 7))
    cmds += polygon(0x0010, rect(16, 0, 23, 7))
    cmds += polygon(0x2010, rect(24, 0, 31, 7))
    cmds += polygon(0xA010, rect(32, 0, 39, 7))
    cmds += polygon(0x0010, rect(48, 0, 63, 7))
    cmds += END()
    vdp1_go(t, cmds)
    t.note("0x8000: window only, NBG0 hidden, the back screen shows; 0x8010: window and red, not halved; 0x0010 red",
           [(0, 0, "F8F8F8"), (7, 7, "F8F8F8"), (8, 0, "F80000"), (16, 0, "F80000")])
    t.note("0x2010 (priority 3) below NBG0; 0xA010: window hides NBG0, the sprite shows",
           [(24, 0, "0000F8"), (32, 0, "F80000"), (39, 7, "F80000"), (40, 0, "0000F8")])
    t.note("window 0 hides the sprite layer at x 48-55",
           [(48, 0, "0000F8"), (55, 7, "0000F8"), (56, 0, "F80000"), (63, 7, "F80000"), (64, 0, "0000F8")])
    return t


@test
def jumps_irq():
    t = T("jumps_irq", "VDP1 jump modes (assign, call, return, skip assign) and the sprite draw end: the SCU interrupt (level 2, vector 0x4D), EDSR during and after the drawing and after the change, LOPR, COPR, MODR")
    t.entries.append("h_end")
    t.expects.append("r10=1 r8=0 r3=2 r5=1 r6=0x30 r7=0x30 r9=0x1000")
    cmds = sysclip(319, 223)                                                       # 0x000
    cmds += polygon(0x8000 | rgb(31, 0, 0), rect(0, 0, 3, 3), jp=1, link=0x100 // 8)  # 0x020
    cmds += polygon(0x8000 | rgb(31, 31, 31), rect(10, 0, 13, 3))                  # 0x040 never
    cmds += END()                                                                  # 0x060
    t.copy(VRAM1, cmds, "command tables 0x000-0x07F: sysclip; red, assign 0x100; white (skipped over); end")
    c2 = polygon(0x8000 | rgb(0, 31, 0), rect(4, 0, 7, 3), jp=2, link=0x200 // 8)     # 0x100
    c2 += polygon(0x8000 | rgb(0, 0, 31), rect(12, 0, 15, 3), jp=5, link=0x180 // 8)  # 0x120
    c2 += END()                                                                    # 0x140
    t.copy(VRAM1 + 0x100, c2, "0x100: green, call 0x200; 0x120: blue, skip and assign 0x180; 0x140 end")
    t.copy(VRAM1 + 0x180, END(), "0x180: end")
    t.copy(VRAM1 + 0x200, polygon(0x8000 | rgb(31, 31, 0), rect(8, 0, 11, 3), jp=3), "0x200: yellow, return")
    t.reg2(0x0E0, 0x0020, "SPCTL")
    t.copy(VDP2R + 0x0F0, [0x0606] * 4, "PRISA-PRISD")
    t.reg2(0x000, 0x8000, "TVMD: display on")
    t.copy(VDP1R, [0, 0], "TVMR, FBCR")
    t.done = """done:   mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_scu,r12
        mov.l   v_ims,r0
        mov.l   r0,@r12         ; IMS: the sprite draw end only
        mov     #0,r10
        mov     #-1,r3
        mov.l   p_vdp1,r11
        mov     #0x10,r0
        ldc     r0,sr           ; level 2 and above
        mov     #1,r0
        mov.w   r0,@(4,r11)     ; PTMR = 1: draw now
        mov.w   @(0x10,r11),r0  ; EDSR at once: still drawing
        mov     r0,r8
        mov     #2,r2
        mov.l   p_tvstat,r1
w0:     mov.w   @r1,r0
        tst     #8,r0
        bf      w0
w1:     mov.w   @r1,r0
        tst     #8,r0
        bt      w1
        dt      r2
        bf      w0
        mov.w   @(0x10,r11),r0  ; EDSR after the change: BEF
        mov     r0,r5
        mov.w   @(0x12,r11),r0  ; LOPR
        mov     r0,r6
        mov.w   @(0x14,r11),r0  ; COPR
        mov     r0,r7
        mov.w   @(0x16,r11),r0  ; MODR
        mov     r0,r9
        mov.l   v_none,r0
        mov.l   r0,@r12         ; IMS: all masked
        mov     #-16,r0
        ldc     r0,sr
        sleep

; sprite draw end: count it, read EDSR, clear the IST bit
h_end:  mov.l   r0,@-r15
        add     #1,r10
        mov.w   @(0x10,r11),r0
        mov     r0,r3
        mov.l   v_ist,r0
        mov.l   r0,@(4,r12)
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_icr:  .long   0xFFFFFEE0
p_scu:  .long   0x25FE00A0
v_ims:  .long   0x9FFF
v_none: .long   0xBFFF
v_ist:  .long   0xFFFFDFFF
p_vdp1: .long   0x25D00000
p_tvstat: .long 0x25F80004
vectors:
        .space  0x4D*4
        .long   h_end
        .space  0x32*4"""
    t.note("red, green (called), yellow (the called table), then the skipped blue and the end at 0x180; white is never reached",
           [(0, 0, "F80000"), (3, 3, "F80000"), (4, 0, "00F800"), (8, 0, "F8F800"), (11, 3, "F8F800"), (12, 0, "000000"), (13, 3, "000000")])
    return t


if __name__ == "__main__":
    names = sys.argv[1:] or sorted(TESTS)
    for n in names:
        t = TESTS[n]()
        sys.stdout.write(t.text()) if len(sys.argv) == 2 else open("../%s.s" % n, "w").write(t.text())
